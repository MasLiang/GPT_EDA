"""Native Linux replay of both arms from frozen pre-GP OpenDB inputs."""
import argparse
import fcntl
import gzip
import os
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.request
from pathlib import Path

from measure import ARMS, CASES, DATA, FLOW, MANIFEST, extract, live_coverage, require, sha, store

BIN = FLOW.parent / 'eda/bin'


def libraries(local):
    target = DATA / 'liberty'
    target.mkdir(exist_ok=True)
    base = ('https://raw.githubusercontent.com/The-OpenROAD-Project/OpenROAD-flow-scripts/'
            + MANIFEST['orfs'] + '/flow/platforms/nangate45/lib/')
    for name, expected in MANIFEST['libraries'].items():
        path = target / name
        if path.is_file() and sha(path) == expected:
            continue
        if local:
            content = (local / name).read_bytes()
        else:
            print('Downloading', name, flush=True)
            with urllib.request.urlopen(base + name, timeout=120) as r:
                content = r.read()
        with tempfile.NamedTemporaryFile(dir=target, delete=False) as f:
            f.write(content)
        tmp = Path(f.name)
        try:
            require(sha(tmp) == expected, 'Unexpected Liberty checksum: ' + name)
            tmp.replace(path)
        finally:
            tmp.unlink(missing_ok=True)


def run_case(alias, arm, out, stock, candidate, cpus):
    cfg = CASES[alias]
    folder = out / arm / alias
    folder.mkdir(parents=True)
    case = DATA / alias
    with gzip.open(case / 'input.odb.gz', 'rb') as src, (folder / 'start.odb').open('wb') as dst:
        shutil.copyfileobj(src, dst)
    require(sha(folder / 'start.odb') == cfg['input_sha256'], 'Input ODB checksum mismatch')
    env = dict(os.environ, **cfg['env'], ARM=arm, OMP_NUM_THREADS='8', LC_ALL='C')
    binary = candidate if arm == 'R12' else stock
    times = {}
    for stage, tool, odb in [('gp', binary, 'start.odb'), ('dp', stock, 'gp/out.odb'),
                              ('postroute', stock, 'dp/out.odb')]:
        work = folder / stage
        work.mkdir()
        (work / ('design.odb' if stage == 'postroute' else 'input.odb')).symlink_to(folder / odb)
        for src in (case / 'design.sdc', case / 'routing.tcl', DATA / 'rcx.rules', DATA / 'setrc.tcl'):
            (work / src.name).symlink_to(src)
        (work / 'liberty').mkdir()
        for i, lib in enumerate(cfg['libraries']):
            (work / 'liberty' / f'{i:04d}.lib').symlink_to(DATA / 'liberty' / lib)
        cmd = ['stdbuf', '-oL', '-eL', str(tool), '-no_init', '-no_settings', '-no_splash',
               '-exit', '-threads', '8', '-metrics', 'metrics.json', str(FLOW / 'tcl' / (stage + '.tcl'))]
        print(alias, arm, stage, flush=True)
        with (folder / (stage + '.log')).open('wb') as log:
            start = time.monotonic()
            subprocess.run(cmd, cwd=work, env=env, stdout=log, stderr=subprocess.STDOUT,
                           timeout=1200, check=True)
            times[stage] = time.monotonic() - start
    for label in ('after_cts', 'after_hold'):
        (folder / (label + '.tsv')).symlink_to('postroute/inventory_' + label + '.tsv')
    metrics = extract(folder, times['gp'])
    receipt = dict(coverage=live_coverage(folder), threads=8, cpus=cpus, binary_sha256=sha(binary), downstream_sha256=sha(stock),
                   input_sha256=cfg['input_sha256'], gp_sha256=sha(folder / 'gp/out.odb'),
                   dp_sha256=sha(folder / 'dp/out.odb'), seconds=times, metrics=metrics)
    store(folder / 'receipt.json', receipt)


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    mode = ap.add_mutually_exclusive_group(required=True)
    mode.add_argument('--case', choices=CASES)
    mode.add_argument('--all', action='store_true')
    mode.add_argument('--fetch-only', action='store_true')
    ap.add_argument('--lib-dir', type=Path, help='local ORFS flow/platforms/nangate45/lib mirror')
    ap.add_argument('--stock', type=Path, default=BIN / 'stock')
    ap.add_argument('--candidate', type=Path, default=BIN / 'r12')
    ap.add_argument('--cpus', help='eight comma-separated, distinct Linux CPU IDs')
    ap.add_argument('--out', type=Path, default=FLOW.parent / 'runs' / time.strftime('%Y%m%d-%H%M%S'))
    args = ap.parse_args()
    from report import verify_files
    verify_files()
    libraries(args.lib_dir)
    if args.fetch_only:
        return
    allowed = os.sched_getaffinity(0)
    original = list(range(0, 16, 2))
    cpus = ([int(v) for v in args.cpus.split(',')] if args.cpus else
            original if set(original) <= allowed else sorted(allowed)[:8])
    require(len(cpus) == len(set(cpus)) == 8 and set(cpus) <= allowed, 'Need eight available CPUs')
    stock, candidate = args.stock.resolve(strict=True), args.candidate.resolve(strict=True)
    require(sha(stock) != sha(candidate), 'Both binaries are the same')
    out = args.out.resolve()
    require(FLOW not in out.parents and out != FLOW, 'Use a separate output directory')
    with (FLOW.parent / '.replay.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        os.sched_setaffinity(0, cpus)
        print('Output', out, 'CPUs', cpus, flush=True)
        out.mkdir(parents=True)
        for alias in (CASES if args.all else [args.case]):
            for arm in ARMS:
                run_case(alias, arm, out, stock, candidate, cpus)
        subprocess.run([sys.executable, str(FLOW / 'report.py'), '--run', str(out)], check=True)


if __name__ == '__main__':
    main()
