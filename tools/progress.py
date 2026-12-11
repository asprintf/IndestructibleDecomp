#!/usr/bin/env python3
"""Measure reconstruction progress and render badge/bar/checklist.

A function is classified from the project's own files (never hand-edited):
  tested        address in tests/difftest.py   AND in a src/*.c comment
  reconstructed address in a src/*.c comment (0xFFFxxxxx)
  named         listed in decomp/names.tsv
  unidentified  only in decomp/funcs_rebased.txt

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

def addrs(text):
    return {int(m, 16) for m in re.findall(r"0x(FFF[0-9A-Fa-f]{5})", text, re.I)}

def measure(src):
    funcs = {}
    for l in src.text("decomp/funcs_rebased.txt").splitlines():
        p = l.split()
        if len(p) == 2: funcs[int(p[0], 16)] = "Thumb" if p[1] == "1" else "ARM"
    named = {}
    tsv = src.text("decomp/names.tsv")
    if tsv:
        for r in csv.DictReader(io.StringIO(tsv), delimiter="\t"):
            named[int(r["addr"], 16)] = (r["name"], r["evidence"])
    recon = set()
    for f in src.list("src", ".c"): recon |= addrs(src.text(f))
    tests = src.text("tests/difftest.py")
    tested = {0xFFF00000 + int(m, 16) for m in re.findall(r"ROM_BASE \+ 0x([0-9A-Fa-f]+)", tests)}
    status = {}
    for a in funcs:
        status[a] = ("tested" if a in tested and a in recon else
                     "reconstructed" if a in recon else
                     "named" if a in named else "unidentified")
    counts = {k: sum(1 for v in status.values() if v == k) for k in STAGES}
    counts["total"] = len(funcs)
    return {"counts": counts, "status": status, "funcs": funcs, "named": named,
            "outside_list": sorted((set(named) | recon) - set(funcs))}

def percent(c):
    return 100.0 * (c["tested"] + c["reconstructed"]) / c["total"] if c["total"] else 0.0

# ---------------------------------------------------------------- rendering
# Ordinal blue ramp validated with the dataviz validator (light 250/450/650,
# dark 600/400/250), plus a neutral for "not done".
STYLE = """<style>
.bg{fill:#fff}.sep{stroke:#fff;stroke-width:2}text{font-family:system-ui,sans-serif;fill:#191919}.m{fill:#666}
.f1{fill:#0f4a96}.f2{fill:#257de0}.f3{fill:#84b9f3}.f4{fill:#d0d7de}
.s1{stroke:#0f4a96}.s2{stroke:#257de0}.s3{stroke:#84b9f3}.g{stroke:#d0d7de;stroke-width:1}.l{fill:none;stroke-width:2}
@media (prefers-color-scheme:dark){.bg{fill:#191919}.sep{stroke:#191919}text{fill:#efefef}.m{fill:#9c9c9c}
.f1{fill:#9dc8f7}.f2{fill:#338ced}.f3{fill:#1757ac}.f4{fill:#30363d}.s1{stroke:#9dc8f7}.s2{stroke:#338ced}.s3{stroke:#1757ac}.g{stroke:#30363d}}
</style>"""

def esc(s): return s.replace("&", "&amp;").replace("<", "&lt;")

def bar_svg(c):
    W, x0, y0, h = 640, 20, 44, 28
    total = max(c["total"], 1); inner = W - 2 * x0
    parts = [("tested", "f1"), ("reconstructed", "f2"), ("named", "f3"), ("unidentified", "f4")]
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="150" role="img" '
           'aria-label="Reconstruction progress: %.1f%%">' % (W, percent(c)), STYLE,
           '<rect class="bg" width="%d" height="150" rx="8"/>' % W,
           '<text x="%d" y="26" font-size="15" font-weight="600">%d of %d functions reconstructed (%.1f%%)</text>'
           % (x0, c["tested"] + c["reconstructed"], c["total"], percent(c))]
    x = float(x0)
    for name, col in parts:
        w = inner * c[name] / total
        if w > 0:
            out.append('<rect class="%s sep" x="%.2f" y="%d" width="%.2f" height="%d"><title>%s: %d</title></rect>'
                       % (col, x, y0, w, h, name, c[name]))
        x += w
    lx = x0
    for name, col in parts:
        out.append('<rect class="%s" x="%d" y="100" width="12" height="12" rx="2"/>' % (col, lx))
        out.append('<text x="%d" y="111" font-size="12">%s <tspan class="m">%d</tspan></text>' % (lx + 18, name, c[name]))
        lx += 150
    out.append('<text x="%d" y="138" font-size="11" class="m">tested = differentially tested against the ROM; named = identified, C not written yet</text>' % x0)
    out.append("</svg>")
    return "\n".join(out)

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
           "- [x] reconstructed = C written, not yet tested",
           "- [ ] named = identified and named, C not written yet",
           "- unidentified = still an IDA `sub_` function (listed at the bottom)", "",
           "**Progress: %d / %d functions reconstructed (%d tested), %d named only, %d unidentified.**"
           % (c["tested"] + c["reconstructed"], c["total"], c["tested"], c["named"], c["unidentified"]), ""]
    def line(a, box):
        nm, ev = named.get(a, ("sub_%08X" % a, ""))
        return "- [%s] `%08X` %s (%s)%s" % (box, a, nm, funcs[a], " -- " + ev if ev else "")
    for title, key, box in (("Tested", "tested", "x"), ("Reconstructed, untested", "reconstructed", "x"),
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
    (a.out / "progress.json").write_text(json.dumps({"counts": c, "percent_reconstructed": round(percent(c), 2)}, indent=1) + "\n")
    (a.out / "progress.svg").write_text(bar_svg(c))
    (a.out / "badge.svg").write_text(badge_svg("reconstructed", "%d/%d (%.1f%%)" % (c["tested"] + c["reconstructed"], c["total"], percent(c))))
    if a.checklist: a.checklist.write_text(checklist_md(m))
    print("%d/%d reconstructed (%.1f%%), %d tested, %d named, %d unidentified"
          % (c["tested"] + c["reconstructed"], c["total"], percent(c), c["tested"], c["named"], c["unidentified"]))

if __name__ == "__main__":
    main()
