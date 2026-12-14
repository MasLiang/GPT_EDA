"""Recalculate the frozen or replayed paired results using only the standard library."""
import argparse
import csv
import json
import math
from pathlib import Path
from statistics import mean

ROOT = Path(__file__).resolve().parents[1]
PLAN = json.loads((ROOT / "data/manifest.json").read_text())
CASES = PLAN["cases"]
PAIRS = {"quality60": "base60", "fast15": "base15"}


def require(ok, message):
    if not ok:
        raise ValueError(message)


def archive():
    with (ROOT / "results/final.csv").open(newline="") as stream:
        rows = list(csv.DictReader(stream))
    table = {(r["design"], r["role"]): r for r in rows}
    expected = {(c, t) for c in CASES for t in [*PLAN["tracks"], "openroad"]}
    require(len(rows) == len(expected) and set(table) == expected, "Missing or duplicate archive row")
    for (name, role), r in table.items():
        case = CASES[name]
        if role == "openroad":
            budget = 60 if case["reference60"]["status"] == "PASS" else 600
            ref = case[f"reference{budget}"]
            require(ref["status"] == "PASS" and float(r["hpwl_um"]) == ref["hpwl_um"]
                    and float(r["seconds"]) == ref["wall_seconds"], f"Bad reference for {name}")
        else:
            budget = PLAN["tracks"][role]["wall"]
        require(int(r["budget_s"]) == budget and 0 < float(r["seconds"]) <= budget
                and int(r["movable"]) == case["movable"] and r["openroad_check"] == "PASS"
                and 0 < float(r["hpwl_um"]) == float(r["odb_hpwl_um"]) == float(r["def_hpwl_um"]),
                f"Inconsistent final receipt for {name}/{role}")
    return table


def show(table, cases, tracks):
    """Each design has one vote. Never pool the 60 s and 600 s OpenROAD panels."""
    for track in tracks:
        base = PAIRS[track]
        gaps = {"paired": [], "OR60": [], "OR600": []}
        legal = {track: 0, base: 0}
        print(f"\n{track} vs {base}  (HPWL in um, lower is better)")
        print("design                candidate       baseline      change    reference      vs OR")
        for name in cases:
            def value(role):
                row = table[name, role]
                if row.get("status", "VALID") != "VALID":
                    return None
                v = float(row["hpwl_um"])
                require(math.isfinite(v) and v > 0, f"Invalid HPWL for {name}/{role}")
                return v

            x, y = value(track), value(base)
            legal[track] += x is not None
            legal[base] += y is not None
            ref = "OR" + str(table[name, "openroad"]["budget_s"])

            def compare(a, b, group):
                if a is None or b is None:
                    return "n/a"
                delta = 100 * (a / b - 1)
                gaps[group].append(delta)
                return f"{delta:+.2f}%"

            def display(n):
                return f"{n:,.2f}" if n is not None else "n/a"

            print(f"{name:<17} {display(x):>14} {display(y):>14} {compare(x,y,'paired'):>11}"
                  f" {ref:>12} {compare(x,value('openroad'),ref):>10}")
        print("Legal:", ", ".join(f"{k} {v}/{len(cases)}" for k, v in legal.items()))
        for label, values in gaps.items():
            if values:
                print(f"{label}: {sum(x < 0 for x in values)}/{len(values)} wins,"
                      f" mean {mean(values):+.2f}%")
            elif label == "paired":
                print("No valid pair")


def load_run(folder, table):
    plan = json.loads((folder / "run.json").read_text())
    cases, tracks = plan["cases"], plan["tracks"]
    require(cases and tracks and set(cases) <= CASES.keys() and set(tracks) <= PAIRS.keys(),
            "Unrecognized run")
    expected = {(c, r) for c in cases for t in tracks for r in (t, PAIRS[t])}
    # A missing, failed or duplicate run must never inherit an archived candidate.
    for key in expected:
        del table[key]
    with (folder / "scores.csv").open(newline="") as stream:
        for r in csv.DictReader(stream):
            key = r["design"], r["role"]
            require(key in expected and int(r["budget_s"]) == PLAN["tracks"][key[1]]["wall"],
                    f"Unexpected replay row {key}")
            expected.remove(key)
            table[key] = r
    require(not expected, f"Replay incomplete: {len(expected)} missing rows")
    return cases, tracks


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--run", type=Path, help="use a completed local replay")
    args = parser.parse_args()
    data = archive()
    if args.run:
        names, lanes = load_run(args.run, data)
        print("Local replay with archived OpenROAD references")
        show(data, names, lanes)
    else:
        print("Frozen v3 results, 6 designs and 30 final receipts")
        show(data, CASES, PAIRS)
