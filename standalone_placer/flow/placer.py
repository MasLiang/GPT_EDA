"""Build the frozen solvers, verify archived coordinates, or replay matched CPU budgets."""
import argparse
import csv
import fcntl
from hashlib import sha256
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

import numpy as np

from checker import BUILD, Checker
from report import CASES, PAIRS, PLAN, ROOT, archive, load_run, require, show

SOURCES = ROOT / "solvers"


def digest(path):
    return sha256(path.read_bytes()).hexdigest()


def build(targets):
    BUILD.mkdir(exist_ok=True)
    flags = ["g++", "-std=c++17", "-O3"]
    subprocess.run([*flags, "-shared", "-fPIC", str(ROOT / "flow/fast_verify.cpp"),
                    "-o", str(BUILD / "fast_verify.so")], check=True)
    binaries = {}
    for name in targets:
        folder = SOURCES / name
        meta = PLAN["solvers"][name]
        for src, expected in meta["sources"].items():
            require(digest(folder / src) == expected, f"Frozen source mismatch: {name}/{src}")
        output = BUILD / name
        omp = [] if name == "baseline" else ["-fopenmp"]
        subprocess.run([*flags, "-march=native", "-DNDEBUG", *omp, str(folder / "placement.cpp"),
                        "-o", str(output)], check=True)
        binaries[name] = digest(output)
        match = binaries[name] == meta["original_binary_sha256"]
        print(f"{name} {binaries[name]}  original binary match={match}", flush=True)
    return binaries


def inputs(name):
    case = CASES[name]
    path = ROOT / "data" / f"{name}.npz"
    require(digest(path) == case["input_sha256"], f"Bad input: {name}")
    checker = Checker(path)
    require(checker.movable.sum() == case["movable"], f"Wrong cell count: {name}")
    return path, checker


def verify():
    records = archive()
    count = 0
    build([])
    for name, case in CASES.items():
        _, checker = inputs(name)
        path = ROOT / "results/placements" / f"{name}.npz"
        require(digest(path) == case["placements_sha256"], f"Bad archive: {name}")
        with np.load(path, allow_pickle=False) as placements:
            require(set(placements.files) == {*PLAN["tracks"], "openroad"}, f"Missing tracks: {name}")
            for role in placements.files:
                hpwl = checker.score(placements[role])
                row = records[name, role]
                require(hpwl == float(row["hpwl_um"]), f"HPWL mismatch: {name}/{role} {hpwl}")
                count += 1
        print(f"{name}: 5 legal, HPWL matches NPZ, ODB and DEF receipts", flush=True)
    print(f"Verified {count} final placements.")
    show(records, CASES, PAIRS)


def affinity(spec):
    allowed = sorted(os.sched_getaffinity(0))
    cores = {}
    for cpu in allowed:
        root = Path(f"/sys/devices/system/cpu/cpu{cpu}/topology")
        cores[cpu] = tuple((root / k).read_text().strip() for k in ("physical_package_id", "core_id"))
    if spec:
        cpus = [int(c) for c in spec.split(",")]
    else:
        first_thread = {}
        for cpu, core in cores.items():
            first_thread.setdefault(core, cpu)
        cpus = list(first_thread.values())[:8]
        original = PLAN["cpu_ids"]
        if set(original) <= cores.keys() and len({cores[c] for c in original}) == 8:
            cpus = original
    require(len(cpus) == 8 and set(cpus) <= cores.keys() and len({cores[c] for c in cpus}) == 8,
            "Select eight distinct available physical cores with --cpus")
    return cpus


def solve(folder, problem, checker, role, cpus):
    spec = PLAN["tracks"][role]
    name, budget = spec["solver"], spec["wall"]
    folder.mkdir(parents=True)
    answer = folder / "answer.npy"
    env = dict(os.environ, OMP_NUM_THREADS="8", OPENBLAS_NUM_THREADS="8", MKL_NUM_THREADS="8",
               OMP_DYNAMIC="FALSE", OMP_THREAD_LIMIT="8")
    cmd = ["taskset", "--cpu-list", ",".join(map(str, cpus)), sys.executable,
           str(SOURCES / name / "solver.py"), str(BUILD / name), str(problem),
           str(answer), str(budget), str(PLAN["seed"])]
    with (folder / "solve.log").open("w") as log:
        start = time.monotonic()
        proc = subprocess.Popen(cmd, stdout=log, stderr=subprocess.STDOUT, env=env,
                                start_new_session=True, cwd=folder)
        try:
            status = "OK" if proc.wait(timeout=budget) == 0 else "ERROR"
        except (subprocess.TimeoutExpired, KeyboardInterrupt) as exc:
            try:
                os.killpg(proc.pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
            proc.wait()
            if isinstance(exc, KeyboardInterrupt):
                raise
            status = "TIMEOUT"
        elapsed = time.monotonic() - start
        hpwl = None
        if status == "OK":
            try:
                hpwl = checker.score(np.load(answer, allow_pickle=False))
                status = "VALID"
            except (ValueError, OSError, EOFError) as exc:
                print(exc, file=log)
                status = "INVALID"
    return dict(role=role, budget_s=budget, seconds=elapsed, status=status, hpwl_um=hpwl)


def replay(args):
    cases = [args.case] if args.case else list(CASES)
    lanes = [args.track] if args.track else list(PAIRS)
    cpus = affinity(args.cpus)
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    print(f"Replaying on CPUs {cpus}, results in {out}", flush=True)
    binaries = build([*lanes, "baseline"])
    info = dict(cases=cases, tracks=lanes, cpu_ids=cpus, binary_sha256=binaries, seed=PLAN["seed"],
                python=sys.version, numpy=np.__version__, compiler=subprocess.check_output(
                    ["g++", "-dumpfullversion"], text=True).strip())
    (out / "run.json").write_text(json.dumps(info, indent=2) + "\n")
    success = True
    with (out / "scores.csv").open("w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=["design", "role", "budget_s", "seconds", "status", "hpwl_um"])
        writer.writeheader()
        for name in cases:
            problem, checker = inputs(name)
            for track in lanes:
                for role in (track, PAIRS[track]):
                    row = solve(out / name / role, problem, checker, role, cpus)
                    writer.writerow(dict(design=name, **row))
                    f.flush()
                    print(name, role, row["status"], row["hpwl_um"], flush=True)
                    success &= row["status"] == "VALID"
    data = archive()
    show(data, *load_run(out, data))
    if not success:
        raise SystemExit("Some runs failed. See scores.csv and per-run solve.log files.")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="action", required=True)
    sub.add_parser("build", help="rebuild all executables outside the measured budget")
    sub.add_parser("verify", help="check all frozen final placements without solving again")
    run = sub.add_parser("replay", help="rebuild and run matched pairs sequentially")
    subset = run.add_mutually_exclusive_group(required=True)
    subset.add_argument("--case", choices=CASES)
    subset.add_argument("--all", action="store_true")
    run.add_argument("--track", choices=PAIRS, help="default: both budgets")
    run.add_argument("--cpus", help="comma-separated list of eight CPUs, one per physical core")
    run.add_argument("--out", type=Path, required=True, help="new output directory")
    args = parser.parse_args()
    BUILD.mkdir(exist_ok=True)
    with (BUILD / "lock").open("a") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if args.action == "verify":
            verify()
        elif args.action == "build":
            build(PLAN["solvers"])
        else:
            replay(args)


if __name__ == "__main__":
    main()
