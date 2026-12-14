#!/usr/bin/env python3
"""Build the progress history from git: one point per UTC day.

For every day on the first-parent history of REF (default HEAD) the last
commit of that day is measured with tools/progress.py (files are read with
`git show`, nothing is checked out).  Nothing is stored in the repo except
the generated outputs; an optional --cache file only avoids re-measuring.

Writes to --out (default docs/progress): history.json, history.svg,
history.md and badge-week.svg.
usage: progress_history.py [--ref HEAD] [--out DIR] [--cache FILE] [--worktree]
"""
import argparse, datetime as dt, json, subprocess, sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import progress as P

STYLE = P.STYLE

def git(*a):
    return subprocess.run(["git", "-C", str(P.ROOT), *a], capture_output=True, text=True, check=True).stdout

def daily_commits(ref):
    days = {}
    for l in git("log", "--first-parent", "--format=%H %ct", "--end-of-options", ref, "--").splitlines():
        sha, ts = l.split()
        day = dt.datetime.fromtimestamp(int(ts), dt.timezone.utc).date().isoformat()
        days.setdefault(day, sha)          # log is newest first: keeps the last commit of the day
    return sorted(days.items())

def load_cache(path):
    try: return json.loads(Path(path).read_text())
    except (OSError, ValueError): return {}

def collect(ref, cache_path=None, worktree=False):
    cache = load_cache(cache_path) if cache_path else {}
    points = []
    for day, sha in daily_commits(ref):
        if sha not in cache:
            cache[sha] = P.measure(P.GitRef(sha))["counts"]
        points.append({"day": day, "sha": sha[:10], **cache[sha]})
    if cache_path: Path(cache_path).write_text(json.dumps(cache))
    if worktree:
        today = dt.datetime.now(dt.timezone.utc).date().isoformat()
        wt = {"day": today, "sha": "worktree", **P.measure(P.WorkTree(P.ROOT))["counts"]}
        if points and points[-1]["day"] == today: points[-1] = wt
        else: points.append(wt)
    return points

def done(p): return p["tested"] + p["reconstructed"]
def known(p): return done(p) + p["named"]

def week_gain(points):
    if not points: return 0, 7
    last = dt.date.fromisoformat(points[-1]["day"]); base = None
    for p in points:
        if dt.date.fromisoformat(p["day"]) <= last - dt.timedelta(days=7): base = p
    if base is None: base = points[0]
    days = max((last - dt.date.fromisoformat(base["day"])).days, 1) if base is not points[-1] else 7
    return done(points[-1]) - done(base), days

def nice_max(v):
    for step in (5, 10, 20, 50, 100, 200, 500, 1000):
        if v <= step: return step
    return ((v // 1000) + 1) * 1000

def chart(points):
    W, H, L, R, T, B = 640, 300, 52, 170, 40, 44
    top = max([p["total"] for p in points] + [1])     # the axis ends at the number of functions
    days = [dt.date.fromisoformat(p["day"]) for p in points]
    d0, d1 = days[0], days[-1]; span = max((d1 - d0).days, 1)
    X = lambda d: L + (W - L - R) * ((d - d0).days / span if len(points) > 1 else 0.5)
    Y = lambda v: T + (H - T - B) * (1 - v / top)
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" role="img" aria-label="Progress history">' % (W, H),
           STYLE, '<rect class="bg" width="%d" height="%d" rx="8"/>' % (W, H),
           '<text x="20" y="26" font-size="15" font-weight="600">Functions over time</text>']
    for i in range(5):
        v = top * i / 4
        out.append('<line class="g" x1="%d" x2="%d" y1="%.1f" y2="%.1f"/>' % (L, W - R, Y(v), Y(v)))
        out.append('<text class="m" font-size="11" x="%d" y="%.1f" text-anchor="end">%d%%</text>' % (L - 6, Y(v) + 4, 25 * i))
    ticks = range(len(points)) if len(points) <= 8 else sorted({0, len(points) // 2, len(points) - 1})
    for i in ticks:
        out.append('<text class="m" font-size="11" x="%.1f" y="%d" text-anchor="middle">%s</text>' % (X(days[i]), H - 22, points[i]["day"]))
    series = [("identified", known, "3"), ("reconstructed", done, "2"), ("tested", lambda p: p["tested"], "1"),
              ("byte-matched", lambda p: p.get("matched", 0), "0")]
    # a series equal to the one before it at every point adds nothing: merge their labels
    merged = []
    for s in series:
        if merged and all(s[1](p) == merged[-1][1](p) for p in points):
            merged[-1] = (merged[-1][0] + " = " + s[0], merged[-1][1], merged[-1][2])
        else:
            merged.append(s)
    series = merged
    for name, f, col in series:
        pts = " ".join("%.1f,%.1f" % (X(d), Y(f(p))) for d, p in zip(days, points))
        if len(points) > 1: out.append('<polyline class="l s%s" points="%s"/>' % (col, pts))
        for d, p in zip(days, points):
            out.append('<circle class="f%s sep" cx="%.1f" cy="%.1f" r="4.5"><title>%s %s: %d</title></circle>'
                       % (col, X(d), Y(f(p)), p["day"], name, f(p)))
    # direct labels at the end, nudged apart
    ends = sorted(((Y(f(points[-1])), n, f(points[-1])) for n, f, _ in series))
    last_y = -99
    for y, n, v in ends:
        y = max(y, last_y + 14); last_y = y
        out.append('<text font-size="12" x="%.1f" y="%.1f">%s <tspan class="m">%d</tspan></text>' % (W - R + 10, y + 4, n, v))
    out.append("</svg>"); return "\n".join(out)

def table_md(points):
    rows = ["# Progress history", "", "One point per UTC day (last commit of the day). Generated by `tools/progress_history.py`.", "",
            "| Date | Commit | Tested | Written, untested | Named | Unidentified | Reconstructed % |", "|---|---|---|---|---|---|---|"]
    for p in reversed(points):
        pct = 100.0 * done(p) / p["total"] if p["total"] else 0
        rows.append("| %s | `%s` | %d | %d | %d | %d | %.1f%% |" % (p["day"], p["sha"], p["tested"], p["reconstructed"], p["named"], p["unidentified"], pct))
    return "\n".join(rows) + "\n"

def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--ref", default="HEAD"); ap.add_argument("--out", type=Path, default=P.ROOT / "docs" / "progress")
    ap.add_argument("--cache", type=Path); ap.add_argument("--worktree", action="store_true", help="append today's uncommitted state")
    a = ap.parse_args(argv)
    points = collect(a.ref, a.cache, a.worktree)
    if not points: sys.exit("no history")
    a.out.mkdir(parents=True, exist_ok=True)
    (a.out / "history.json").write_text(json.dumps(points, indent=1) + "\n")
    (a.out / "history.svg").write_text(chart(points))
    (a.out / "history.md").write_text(table_md(points))
    gain, days = week_gain(points)
    (a.out / "badge-week.svg").write_text(P.badge_svg("last %d days" % days if days != 7 else "last 7 days", "%+d functions" % gain))
    print("%d points, %s .. %s, gain %+d in %d days" % (len(points), points[0]["day"], points[-1]["day"], gain, days))

if __name__ == "__main__":
    main()
