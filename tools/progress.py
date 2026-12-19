#!/usr/bin/env python3
"""Measure reconstruction progress and render badge/bar/checklist.

A function is classified from the project's own files (never hand-edited):
  tested        address in tests/difftest.py AND claimed by a src file, or claimed by a
                src/*.S file (byte-for-byte match, tests/match_asm.sh)
  reconstructed address in a src/*.c comment (0xFFFxxxxx)
  named         listed in decomp/names.tsv
  unidentified  only in decomp/funcs_rebased.txt
Separately, "byte-matched" counts reconstructed functions whose ADS 1.2 build equals the ROM:
the C functions recorded as matching in docs/progress/match.json (written by tools/match_c.py --write,
which needs ADS) plus the assembly files (byte-identical, tests/match_asm.sh).

usage: progress.py [--ref GITREF] [--out DIR] [--checklist FILE]
       (default: working tree, output docs/progress)
Written for this project; the idea (generated badges + history from git)
follows what other decompilation projects do.
"""
import argparse, csv, io, json, re, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STAGES = ("tested", "reconstructed", "named", "unidentified")

class WorkTree:
    def __init__(self, root): self.root = Path(root)
    def text(self, path):
        p = self.root / path
        return p.read_text(errors="replace") if p.is_file() else ""
    def list(self, prefix, suffix):
        return sorted(str(p.relative_to(self.root)) for p in (self.root / prefix).glob("*" + suffix))

class GitRef:
    def __init__(self, ref, root=ROOT): self.ref, self.root = ref, root
    def _git(self, *a):
        return subprocess.run(["git", "-C", str(self.root), *a], capture_output=True, text=True)
    def text(self, path):
        r = self._git("show", "%s:%s" % (self.ref, path)); return r.stdout if r.returncode == 0 else ""
    def list(self, prefix, suffix):
        r = self._git("ls-tree", "--name-only", self.ref, prefix + "/")
        return sorted(l for l in r.stdout.splitlines() if l.endswith(suffix))

DEF = re.compile(r"^[A-Za-z_][^;{}()\n:]*?\b(\w+)\s*\([^;{}/]*\)\s*\{", re.M)
ASM_LABEL = re.compile(r"^([A-Za-z_]\w*):", re.M)
_DEFAULT_NAMES = None

def _load_default_names():
    global _DEFAULT_NAMES
    if _DEFAULT_NAMES is None:
        p = ROOT / "decomp/names.tsv"
        if p.is_file():
            with open(p) as f:
                _DEFAULT_NAMES = {r["name"]: int(r["addr"], 16)
                                  for r in csv.DictReader(f, delimiter="\t")}
        else:
            _DEFAULT_NAMES = {}
    return _DEFAULT_NAMES

def addrs(text, by_name=None):
    """Addresses a source file claims to reconstruct: function names present in
    decomp/names.tsv, legacy `was <name> (0xFFFxxxxx)` tags, or an `Original IDA
    functions covered: 0x...` line (assembly)."""
    if by_name is None:
        by_name = _load_default_names()
    found = {int(m, 16) for m in re.findall(r"\bwas\s+\w+\s+\(0x(FFF[0-9A-Fa-f]{5})\)", text, re.I)}
    if by_name:
        found |= {by_name[m.group(1)] for m in DEF.finditer(text) if m.group(1) in by_name}
        found |= {by_name[m.group(1)] for m in ASM_LABEL.finditer(text) if m.group(1) in by_name}
    for line in re.findall(r"covered:[^\n]*", text):
        found |= {int(m, 16) for m in re.findall(r"0x(FFF[0-9A-Fa-f]{5})", line, re.I)}
    return found

def measure(src):
    funcs, sizes = {}, {}
    for l in src.text("decomp/funcs_rebased.txt").splitlines():
        p = l.split()
        if len(p) >= 2:
            funcs[int(p[0], 16)] = "Thumb" if p[1] == "1" else "ARM"
            sizes[int(p[0], 16)] = int(p[2]) if len(p) > 2 else 0
    named = {}
    tsv = src.text("decomp/names.tsv")
    if tsv:
        for r in csv.DictReader(io.StringIO(tsv), delimiter="\t"):
            named[int(r["addr"], 16)] = (r["name"], r["evidence"])
    by_name = {name: addr for addr, (name, _) in named.items()}
    recon = set()
    for f in src.list("src", ".c") + src.list("src", ".S"): recon |= addrs(src.text(f), by_name)
    tests = src.text("tests/difftest.py")
    tested = {0xFFF00000 + int(m, 16) for m in re.findall(r"ROM_BASE \+ 0x([0-9A-Fa-f]+)", tests)}
    for f in src.list("src", ".S"):                  # assembly is checked byte-for-byte
        tested |= addrs(src.text(f), by_name)         # by tests/match_asm.sh
    status = {}
    for a in funcs:
        status[a] = ("tested" if a in tested and a in recon else
                     "reconstructed" if a in recon else
                     "named" if a in named else "unidentified")
    counts = {k: sum(1 for v in status.values() if v == k) for k in STAGES}
    counts["total"] = len(funcs)
    counts["bytes"] = {k: sum(sizes[a] for a in funcs if status[a] == k) for k in STAGES}
    counts["bytes"]["total"] = sum(sizes.values())
    matched, scores = set(), {}
    mj = src.text("docs/progress/match.json")
    if mj:
        for a, r in json.loads(mj).get("functions", {}).items():
            scores[int(a, 16)] = r.get("score", 0.0)
            if r.get("status") in ("match", "library"):
                matched.add(int(a, 16))
    for f in src.list("src", ".S"):
        matched |= addrs(src.text(f), by_name)
    matched = {a for a in matched if status.get(a) in ("tested", "reconstructed")}
    counts["matched"] = len(matched)
    counts["bytes"]["matched"] = sum(sizes[a] for a in matched)
    return {"counts": counts, "status": status, "matched": matched, "scores": scores, "funcs": funcs, "sizes": sizes, "named": named,
            "outside_list": sorted((set(named) | recon) - set(funcs))}

def byte_percent(c):
    b = c.get("bytes") or {}
    return 100.0 * (b.get("tested", 0) + b.get("reconstructed", 0)) / b["total"] if b.get("total") else 0.0

def match_percent(c):
    return 100.0 * c.get("matched", 0) / c["total"] if c["total"] else 0.0

def match_byte_percent(c):
    b = c.get("bytes") or {}
    return 100.0 * b.get("matched", 0) / b["total"] if b.get("total") else 0.0

def percent(c):
    return 100.0 * (c["tested"] + c["reconstructed"]) / c["total"] if c["total"] else 0.0

# ---------------------------------------------------------------- rendering
# Ordinal blue ramp validated with the dataviz validator (light 250/450/650,
# dark 600/400/250), plus a neutral for "not done".  Byte-matched is an accent
# on top of it: orange (categorical slot 2), CVD dE >= 25 against the tested blue
# in both modes; on white it is under 3:1, so the legend and tooltips name it.
# f0 byte-matched, f1 tested, f2 written, f3 named, f4 unidentified.
STYLE = """<style>
.bg{fill:#fff}.sep{stroke:#fff;stroke-width:2}.sep1{stroke:#fff;stroke-width:1}text{font-family:system-ui,sans-serif;fill:#191919}.m{fill:#666}
.f0{fill:#f47230}.f1{fill:#0f4a96}.f2{fill:#257de0}.f3{fill:#84b9f3}.f4{fill:#d0d7de}
.s0{stroke:#f47230}.s1{stroke:#0f4a96}.s2{stroke:#257de0}.s3{stroke:#84b9f3}.g{stroke:#d0d7de;stroke-width:1}.l{fill:none;stroke-width:2}
@media (prefers-color-scheme:dark){.bg{fill:#191919}.sep{stroke:#191919}.sep1{stroke:#191919}text{fill:#efefef}.m{fill:#9c9c9c}
.f0{fill:#e76624}.f1{fill:#9dc8f7}.f2{fill:#338ced}.f3{fill:#1757ac}.f4{fill:#30363d}
.s0{stroke:#e76624}.s1{stroke:#9dc8f7}.s2{stroke:#338ced}.s3{stroke:#1757ac}.g{stroke:#30363d}}
</style>"""

def esc(s): return s.replace("&", "&amp;").replace("<", "&lt;")

def squarify(items, x, y, w, h):
    """items: [(key, value>0)] -> [(key, x, y, w, h)] (squarified treemap)."""
    items = sorted(items, key=lambda kv: -kv[1]); total = float(sum(v for _, v in items))
    if not items or total <= 0 or w <= 0 or h <= 0: return []
    k = w * h / total; todo = [(key, v * k) for key, v in items]; out = []
    def worst(row, side):
        t = sum(a for _, a in row)
        return max(max(side * side * a / (t * t), t * t / (side * side * a)) for _, a in row)
    while todo:
        side = min(w, h); row = [todo.pop(0)]
        while todo and worst(row + [todo[0]], side) <= worst(row, side): row.append(todo.pop(0))
        t = sum(a for _, a in row)
        if w >= h:
            cw = t / h; yy = y
            for key, a in row: out.append((key, x, yy, cw, a / cw)); yy += a / cw
            x += cw; w -= cw
        else:
            ch = t / w; xx = x
            for key, a in row: out.append((key, xx, y, a / ch, ch)); xx += a / ch
            y += ch; h -= ch
    return out

CLASS = {"matched": "f0", "tested": "f1", "reconstructed": "f2", "named": "f3", "unidentified": "f4"}
# Displayed names.  The stages are exclusive: a tested function is not counted again
# under "reconstructed", which only holds C that is written but not tested yet.
LABEL = {"matched": "byte-matched", "tested": "tested", "reconstructed": "written, untested", "named": "named",
         "unidentified": "unidentified"}
# The treemap shows a byte-matched function (tested or not) in its own colour.
SHOWN = ("matched",) + STAGES

def shown(m, a):
    return "matched" if a in m.get("matched", ()) else m["status"][a]

def progress_svg(m):
    c, st, sizes, funcs, named = m["counts"], m["status"], m["sizes"], m["funcs"], m["named"]
    W, pad = 820, 20
    bands = {}
    for a in funcs: bands.setdefault((a - 0xFFF00000) // 0x1000, []).append(a)
    tm_y, tm_h = 74, 330
    out = []
    groups = squarify([(b, sum(max(sizes[a], 1) for a in fs)) for b, fs in bands.items()], pad, tm_y, W - 2 * pad, tm_h)
    for b, gx, gy, gw, gh in groups:
        fs = bands[b]; done = sum(1 for a in fs if st[a] in ("tested", "reconstructed"))
        lab = "FFF0%X000  %d/%d" % (b, done, len(fs))
        out.append('<g><title>0xFFF0%X000: %d of %d functions reconstructed</title>' % (b, done, len(fs)))
        top = 13 if gw > 70 and gh > 30 else 0
        for a, x, y, w, h in squarify([(a, max(sizes[a], 1)) for a in fs], gx + 1, gy + 1 + top, gw - 2, gh - 2 - top):
            nm = named.get(a, ("sub_%08X" % a, ""))[0]
            out.append('<rect class="%s sep1" x="%.1f" y="%.1f" width="%.1f" height="%.1f"><title>%s %s, %d bytes, %s%s</title></rect>'
                       % (CLASS[shown(m, a)], x, y, w, h, "%08X" % a, nm, sizes[a], LABEL[st[a]],
                          ", byte-matched (ADS 1.2)" if a in m.get("matched", ()) else ""))
        if top: out.append('<text class="m" font-size="10" x="%.1f" y="%.1f">%s</text>' % (gx + 4, gy + 11, lab))
        out.append('</g>')
    ty = tm_y + tm_h + 26
    head = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" role="img" aria-label="Reconstruction progress: %.1f%% of functions, %.1f%% of code bytes">'
            % (W, ty + 22 + 12 * 17, percent(c), byte_percent(c)), STYLE,
            '<rect class="bg" width="%d" height="%d" rx="8"/>' % (W, ty + 22 + 12 * 17),
            '<text x="%d" y="26" font-size="15" font-weight="600">BROM: %d/%d functions byte-matched (%.1f%%), %.1f%% of code bytes</text>'
            % (pad, c["matched"], c["total"], match_percent(c), match_byte_percent(c)),
            '<text class="m" font-size="11" x="%d" y="46">%d/%d reconstructed, %d tested. Tiles: 4 KB bands of the ROM; cells: functions sized by code bytes; byte-matched = identical with ADS 1.2.</text>'
            % (pad, c["tested"] + c["reconstructed"], c["total"], c["tested"])]
    lx = pad
    for name in SHOWN:
        n = sum(1 for a in funcs if shown(m, a) == name)
        if not n: continue
        head.append('<rect class="%s" x="%d" y="55" width="11" height="11" rx="2"/><text font-size="12" x="%d" y="65">%s <tspan class="m">%d</tspan></text>'
                    % (CLASS[name], lx, lx + 16, LABEL[name] if name != "tested" else "tested, not matched", n)); lx += 158
    un = sorted((a for a in funcs if st[a] == "unidentified"), key=lambda a: -sizes[a])[:12]
    if un:
        title, rows, cls = "Largest functions still unidentified (bytes)", un, "f4"
    else:                                             # everything identified: the open work is byte-matching
        title, cls = "Largest functions not yet byte-matched (bytes, ADS match score)", "f1"
        rows = sorted((a for a in funcs if a not in m.get("matched", ())), key=lambda a: -sizes[a])[:12]
    body = out + ['<text x="%d" y="%d" font-size="13" font-weight="600">%s</text>' % (pad, ty, title)]
    mx = max([sizes[a] for a in rows] + [1]); y = ty + 18
    for a in rows:
        bw = 420.0 * sizes[a] / mx
        nm = named.get(a, ("sub_%08X" % a, ""))[0]
        sc = "" if un else ", %.0f%%" % (100 * m.get("scores", {}).get(a, 0.0))
        body.append('<text class="m" font-size="11" x="%d" y="%d">%08X</text><text font-size="11" x="%d" y="%d">%s</text><rect class="%s" x="%d" y="%d" width="%.1f" height="9" rx="2"/><text font-size="11" x="%.1f" y="%d">%d%s</text>'
                    % (pad, y + 9, a, pad + 66, y + 9, esc(nm[:26]), cls, pad + 230, y, bw, pad + 236 + bw, y + 9, sizes[a], sc)); y += 17
    return "\n".join(head + body + ["</svg>"])

def pct_color(p):
    return "#4c1" if p >= 90 else "#97ca00" if p >= 60 else "#dfb317" if p >= 30 else "#fe7d37"

def badge_svg(label, value, color="#257de0"):
    lw, vw = 7 * len(label) + 12, 7 * len(value) + 12
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="20" role="img" aria-label="%s: %s">'
            '<rect width="%d" height="20" rx="3" fill="#555"/><rect x="%d" width="%d" height="20" rx="3" fill="%s"/>'
            '<g fill="#fff" font-family="Verdana,sans-serif" font-size="11" text-anchor="middle">'
            '<text x="%d" y="14">%s</text><text x="%d" y="14">%s</text></g></svg>'
            % (lw + vw, esc(label), esc(value), lw, lw, vw, color, lw // 2, esc(label), lw + vw // 2, esc(value)))

def checklist_md(m):
    c, st, named, funcs = m["counts"], m["status"], m["named"], m["funcs"]
    out = ["# Function checklist", "",
           "Generated by `tools/progress.py` -- do not edit by hand.", "",
           "- [x] tested = C written and differentially tested against the ROM",
           "- [x] written, untested = C written, not yet tested (tested functions are not counted here again)",
           "- [ ] named = identified and named, C not written yet",
           "- unidentified = still an IDA `sub_` function (listed at the bottom)",
           "- (ADS match) = the ADS 1.2 build of the function is byte-identical to the ROM (tools/match_c.py)", "",
           "**Progress: %d / %d functions reconstructed (%d tested), %d named only, %d unidentified; %d byte-match the ROM (ADS 1.2).**"
           % (c["tested"] + c["reconstructed"], c["total"], c["tested"], c["named"], c["unidentified"], c.get("matched", 0)), ""]
    def line(a, box):
        nm, ev = named.get(a, ("sub_%08X" % a, ""))
        return "- [%s] `%08X` %s (%s)%s%s" % (box, a, nm, funcs[a], " (ADS match)" if a in m.get("matched", ()) else "",
                                            " -- " + ev if ev else "")
    for title, key, box in (("Tested", "tested", "x"), ("Written, untested", "reconstructed", "x"),
                            ("Named, C not written", "named", " ")):
        items = sorted(a for a in funcs if st[a] == key)
        out += ["## %s (%d)" % (title, len(items)), ""] + [line(a, box) for a in items] + [""]
    un = sorted(a for a in funcs if st[a] == "unidentified")
    out += ["## Unidentified (%d)" % len(un), "", "<details><summary>show addresses</summary>", "",
            ", ".join("%08X%s" % (a, "t" if funcs[a] == "Thumb" else "a") for a in un), "", "</details>", ""]
    if m["outside_list"]:
        out += ["## Warning: not in function list", "", ", ".join("%08X" % a for a in m["outside_list"]), ""]
    return "\n".join(out)

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ref", help="measure this git ref instead of the working tree")
    ap.add_argument("--out", type=Path, default=ROOT / "docs" / "progress")
    ap.add_argument("--checklist", type=Path, help="also write the checklist markdown here")
    a = ap.parse_args(argv)
    m = measure(GitRef(a.ref) if a.ref else WorkTree(ROOT))
    a.out.mkdir(parents=True, exist_ok=True)
    c = m["counts"]
    (a.out / "progress.json").write_text(json.dumps({"counts": c, "percent_reconstructed": round(percent(c), 2), "percent_bytes": round(byte_percent(c), 2),
                                                     "percent_matched": round(100.0 * c["matched"] / c["total"], 2) if c["total"] else 0.0}, indent=1) + "\n")
    (a.out / "progress.svg").write_text(progress_svg(m))
    (a.out / "badge.svg").write_text(badge_svg("functions", "%d/%d (%.1f%%)" % (c["tested"] + c["reconstructed"], c["total"], percent(c)), pct_color(percent(c))))
    (a.out / "badge-bytes.svg").write_text(badge_svg("code bytes", "%.1f%%" % byte_percent(c), pct_color(byte_percent(c))))
    (a.out / "badge-match.svg").write_text(badge_svg("ADS byte match", "%d/%d" % (c["matched"], c["total"]),
                                                     pct_color(100.0 * c["matched"] / c["total"] if c["total"] else 0)))
    if a.checklist: a.checklist.write_text(checklist_md(m))
    print("%d/%d reconstructed (%.1f%%), %d tested, %d named, %d unidentified, %d byte-matched (ADS 1.2)"
          % (c["tested"] + c["reconstructed"], c["total"], percent(c), c["tested"], c["named"], c["unidentified"], c["matched"]))

if __name__ == "__main__":
    main()
