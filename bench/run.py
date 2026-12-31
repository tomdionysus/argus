#!/usr/bin/env python3
#
# Argus - The Code Map
#
# Copyright (C) 2026 Tom Cully <mail@tomcully.com>
# Licensed under the GNU GPLv3 - see <https://www.gnu.org/licenses/gpl-3.0.html>
#
# The benchmark (I1): every case of bench/cases.json asked of an argus binary and by the
# grep-and-Read route, in trees pinned by commit, with the argus processes on the machine
# watched before, during and after. Trees and the cache live under build/bench/; the projects'
# repositories are only read (git archive). Usage:
#
#   bench/run.py [--binary build/release/argus] [--out bench/results/<version>.md] [--only <id>]

import argparse
import json
import shutil
import os
import re
import subprocess
import sys
import threading
import time

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.dirname(HERE)
DEVROOT = os.path.dirname(REPO)
WORK = os.path.join(REPO, "build", "bench")
CONTEXT = 15  # lines either side of a true hit that the route reads


def argus_processes():
    out = subprocess.run(["pgrep", "-x", "argus"], capture_output=True, text=True).stdout
    return len(out.split())


class Watch:
    """The argus processes on the machine, sampled every 50 ms while the benchmark runs."""

    def __init__(self):
        self.before = argus_processes()
        self.peak = self.before
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, daemon=True)
        self._thread.start()

    def _run(self):
        while not self._stop.wait(0.05):
            self.peak = max(self.peak, argus_processes())

    def end(self):
        self._stop.set()
        self._thread.join()
        time.sleep(0.5)  # a child that outlives its answer would still be here
        self.after = argus_processes()


def tree(spec):
    project, rev = spec
    path = os.path.join(WORK, "trees", f"{project}-{rev}")
    if not os.path.isdir(path):
        os.makedirs(path)
        archive = subprocess.run(["git", "-C", os.path.join(DEVROOT, project), "archive", rev], capture_output=True, check=True).stdout
        subprocess.run(["tar", "-x", "-C", path], input=archive, check=True)
        subprocess.run(["git", "-C", path, "init", "-q"], check=True)
    return path


def env():
    e = dict(os.environ)
    e["XDG_CACHE_HOME"] = os.path.join(WORK, "cache")
    return e


# path:line hits, by section: definite (before any other section), base, name.
HEADERS = {"through a base": "base", "matched by name only": "name", "by name only": "name"}


def hits(text):
    found = {"definite": set(), "base": set(), "name": set()}
    lines = text.splitlines()
    # "no calls to X; N matched by name only" lists only the name-only uses, under no header.
    section = "name" if lines and lines[0].startswith("no ") and "by name only" in lines[0] else "definite"
    path = None
    for line in lines:
        lowered = line.strip().rstrip(":").lower()
        for key, name in HEADERS.items():
            if lowered.startswith(key):
                section = name
        if line and not line.startswith(" ") and " " not in line.strip() and ("/" in line or "." in line):
            path = line.strip().rstrip(":")
            continue
        m = re.match(r"^\s+(\d+)\s", line)
        if m and path:
            found[section].add(f"{path}:{m.group(1)}")
        for m in re.finditer(r"([\w./-]+\.\w+):(\d+)", line):
            found[section].add(f"{m.group(1)}:{m.group(2)}")
    return found


def judge(case, text):
    found = hits(text)
    every = found["definite"] | found["base"] | found["name"]
    missing = [h for h in case.get("definite", []) if h not in found["definite"]]
    absent = [h for h in case.get("definite", []) + case.get("anywhere", []) if h not in every]
    wrong = [h for h in case.get("never", []) if h in found["definite"]]
    lines = text.splitlines()
    for pattern, head in case.get("text", []):
        scope = "\n".join(lines[: head + 1]) if head else text
        if not re.search(pattern, scope):
            absent.append(f"/{pattern}/" + (f" in {head} lines" if head else ""))
    if wrong:
        return "wrong", "definite but not true: " + ", ".join(wrong)
    if absent:
        return "miss", "absent: " + ", ".join(absent)
    if missing:
        return "partial", "not definite: " + ", ".join(missing)
    return "right", ""


def judged(case, text):
    verdict, why = judge(case, text)
    if verdict != "right" and "more not shown" in text:
        why += " (cut by the budget)"
    return verdict, why


def run_route(case, where):
    began = time.monotonic()
    size = 0
    for command in case.get("route", []):
        size += len(subprocess.run(command, shell=True, cwd=where, capture_output=True).stdout)
    for hit in case.get("definite", []) + case.get("anywhere", []):
        path, line = hit.rsplit(":", 1)
        first = max(1, int(line) - CONTEXT)
        size += len(subprocess.run(["sed", "-n", f"{first},{int(line) + CONTEXT}p", path], cwd=where, capture_output=True).stdout)
    return time.monotonic() - began, size


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--binary", default=os.path.join(REPO, "build", "release", "argus"))
    parser.add_argument("--out")
    parser.add_argument("--only")
    args = parser.parse_args()
    binary = os.path.abspath(args.binary)
    version = subprocess.run([binary, "--version"], capture_output=True, text=True).stdout.strip()
    spec = json.load(open(os.path.join(HERE, "cases.json")))
    cases = [c for c in spec["cases"] if not args.only or c["id"] == args.only]

    # Every run indexes cold: a store left by an earlier build of the same structure version
    # would hold that build's walk.
    shutil.rmtree(os.path.join(WORK, "cache"), ignore_errors=True)
    watch = Watch()
    rows = []
    indexed = {}
    for case in cases:
        where = tree(spec["trees"][case["tree"]])
        if case["tree"] not in indexed:
            began = time.monotonic()
            subprocess.run([binary, "index"], cwd=where, env=env(), capture_output=True)
            indexed[case["tree"]] = time.monotonic() - began
        began = time.monotonic()
        done = subprocess.run([binary] + case["argus"], cwd=where, env=env(), capture_output=True, text=True, timeout=120)
        took = time.monotonic() - began
        text = done.stdout + done.stderr
        verdict, why = judged(case, text)
        route_time, route_bytes = run_route(case, where)
        rows.append((case["id"], verdict, took, len(text.encode()), route_time, route_bytes, why))
        print(f"{case['id']:<16} {verdict:<8} {took * 1000:6.0f} ms {len(text.encode()):6d} B   route {route_time * 1000:5.0f} ms {route_bytes:7d} B  {why}", flush=True)
    watch.end()

    tally = {v: sum(1 for r in rows if r[1] == v) for v in ("right", "partial", "miss", "wrong")}
    argus_bytes = sum(r[3] for r in rows)
    route_bytes = sum(r[5] for r in rows)
    report = [f"# Benchmark: {version}", "",
              f"{len(rows)} lookups: {tally['right']} right, {tally['partial']} partial, {tally['miss']} missed, {tally['wrong']} wrong.",
              f"Bytes: argus {argus_bytes}, grep and Read {route_bytes} (about {argus_bytes // 4} and {route_bytes // 4} tokens).",
              f"argus processes: {watch.before} before, {watch.peak} at most, {watch.after} after.",
              "Cold index, by tree: " + ", ".join(f"{t} {s:.1f} s" for t, s in indexed.items()) + ".", "",
              "| Lookup | Verdict | argus ms | argus B | route ms | route B | Note |", "|---|---|---|---|---|---|---|"]
    for r in rows:
        report.append(f"| {r[0]} | {r[1]} | {r[2] * 1000:.0f} | {r[3]} | {r[4] * 1000:.0f} | {r[5]} | {r[6]} |")
    text = "\n".join(report) + "\n"
    print()
    print("\n".join(report[:6]))
    if args.out:
        os.makedirs(os.path.dirname(os.path.abspath(args.out)), exist_ok=True)
        with open(args.out, "w") as f:
            f.write(text)
    return 0 if watch.after <= watch.before else 1


if __name__ == "__main__":
    sys.exit(main())
