"""Recompute the paired deltas and frozen promotion decision. No EDA binary needed."""
import argparse
import csv
import gzip
import hashlib
import io
import json
import math
import re
from pathlib import Path

from measure import ARMS, CASES, DATA, FLOW, check_coverage, extract, require, sha, store, read_text
from score import TRAIN, VALIDATION, case_score, panel_from_cases

ARCHIVE = FLOW / 'evidence'
RESULTS = FLOW / 'results'
ROOT = FLOW.parent


def load(path):
    return json.loads(path.read_text())


def verify_files():
    for filename in (ROOT / 'SHA256SUMS', ROOT / 'eda/r12.sha256'):
        for line in filename.read_text().splitlines():
            digest, name = line.split('  ', 1)
            require(sha(filename.parent / name) == digest, 'Checksum mismatch: ' + name)
    for a, case in CASES.items():
        raw = gzip.decompress((DATA / a / 'input.odb.gz').read_bytes())
        require(hashlib.sha256(raw).hexdigest() == case['input_sha256'], 'Incorrect ODB: ' + a)


def check_callbacks(alias, log):
    with (RESULTS / 'callbacks.tsv').open() as f:
        rows = [r for r in csv.DictReader(f, delimiter='\t') if r['alias'] == alias]
    observed = re.findall(r'NR_POLICY (.*)', log)
    require(len(rows) == len(observed) == 2, 'Unexpected callback count: ' + alias)
    for line, row in zip(observed, rows):
        for k, v in re.findall(r'([a-z_]+)=(\d+)', line):
            require(row[k] == v, 'Callback mismatch: ' + alias + '/' + k)


def read_pair(root, alias, provenance, historical):
    pair = {}
    for arm in ARMS:
        path = root / arm / alias
        row = load(path / 'receipt.json')
        require(row['threads'] == 8 and row['input_sha256'] == CASES[alias]['input_sha256'],
                f'{path}: input or resource mismatch')
        if historical:
            require(row['binary_sha256'] == provenance[arm], f'{path}: binary mismatch')
        else:
            require(row['downstream_sha256'] == provenance['Config3'], 'Different downstream executable')
            require(row['binary_sha256'] == provenance[arm], 'Mixed GP executables')
        check_coverage(row['coverage'])
        if arm == 'R12':
            log = read_text(path / 'gp.log')
            require('CURRENT_PLACEMENT_STA' in log, 'Candidate missing fixed-netlist STA')
            if historical:
                check_callbacks(alias, log)
        m = row['metrics']
        parsed = extract(path, m['gp_wall_s'])
        require(parsed.keys() == m.keys() and m['gp_wall_s'] > 0, 'Invalid metrics')
        for k, v in parsed.items():
            require(math.isfinite(v) and abs(v - m[k]) < 1e-8, f'{path}: {k} disagrees with log')
        if not historical:
            ref = load(ARCHIVE / arm / alias / 'receipt.json')
            diff = [k for k in m if k != 'gp_wall_s' and abs(m[k] - ref['metrics'][k]) > 1e-7]
            hashes = [s for s in ('gp', 'dp') if row[s+'_sha256'] != ref[s+'_sha256']]
            print(alias, arm, 'vs archive | changed metrics', diff, '| changed ODB hashes', hashes)
        pair[arm] = m
    return pair


def tabulate(rows):
    output = io.StringIO()
    w = csv.DictWriter(output, fieldnames=list(rows[0]), delimiter='\t', lineterminator='\n')
    w.writeheader()
    w.writerows(rows)
    return output.getvalue()


def report(run=None):
    historical = run is None
    root = ARCHIVE if historical else run
    aliases = [a for a in CASES if any((root / tag / a).exists() for tag in ARMS)]
    require(aliases and (not historical or set(aliases) == set(TRAIN + VALIDATION)), 'Incomplete panel')
    controls = load(RESULTS / 'controls.json')
    hashes = (load(ROOT / 'eda/provenance.json')['binary_sha256'] if historical else
              {arm: load(root / arm / aliases[0] / 'receipt.json')['binary_sha256'] for arm in ARMS})
    require(hashes['Config3'] != hashes['R12'], 'Identical binaries')
    absolute, paired, cases, refs = [], [], {}, {}
    print('Case          Δsetup ps/ns        Δhold ps/ns        Δvia     ΔWL µm   guards')
    for a in aliases:
        pair = read_pair(root, a, hashes, historical)
        ref, value = pair['Config3'], pair['R12']
        refs[a] = {'Config3': ref, **controls.get(a, {})}
        name = CASES[a]['name']
        for arm, row in pair.items():
            absolute.append(dict(alias=a, design=name, arm=arm, **{k: row[k] for k in sorted(row)}))
        case = cases[a] = case_score(a, value, refs[a], 8)
        case['binary_sha256'] = hashes['R12']
        issues = ','.join(case['issues']) or 'PASS'
        keys = ('setup_wns_ps', 'setup_tns_ns', 'hold_wns_ps', 'hold_tns_ns', 'vias', 'wl_um',
                'new_buffers', 'net_buffers', 'added_buffer_area_um2', 'delta_area_um2', 'gp_wall_s')
        delta = {k: value[k] - ref[k] for k in keys}
        paired.append(dict(alias=a, design=name, **{'delta_'+k.removeprefix('delta_'):v for k,v in delta.items()},
                           delta_scaled_setup_tns=case['pairs']['Config3']['setup']['delta_scaled_tns'], guards=issues))
        su, st, hu, ht, vias, wl = list(delta.values())[:6]
        print(f'{name:<13} {su:+7.2f}/{st:+8.3f}   {hu:+6.2f}/{ht:+7.3f}  {vias:+8d} {wl:+9d}   {issues}')
    complete = set(aliases) == set(TRAIN + VALIDATION)
    output = {'absolute.tsv': tabulate(absolute), 'paired.tsv': tabulate(paired)}
    if complete:
        result = panel_from_cases(cases, refs.__getitem__, role='controller', suite='submission')
        for name in ('Config3', 'candidate'):
            s = result['grade'][name]
            print(name, 'worst WNS (cycles)', s['worst_wns_cycles'], 'mean scaled TNS', s['mean_scaled_tns'])
        status = 'PROMOTED' if result['can_promote'] else 'NOT_PROMOTED'
        print(status, result['issues'])
        if historical:
            decision = load(RESULTS / 'decision.json')
            for k in ('issues', 'grade'):
                require(result[k] == decision[k], 'Frozen decision mismatch: ' + k)
            require(status == decision['status'], 'Wrong verdict')
        else:
            store(root / 'panel.json', result)
    else:
        print('Partial replay. No panel verdict.')
    for fn, text in output.items():
        if historical:
            require((RESULTS / fn).read_text() == text, 'Published results differ: ' + fn)
        else:
            (root / fn).write_text(text)
    if historical:
        print('Verified all 14 receipts and the archived decision.')


if __name__ == '__main__':
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--run', type=Path, help='directory from replay.py')
    args = ap.parse_args()
    verify_files()
    report(args.run)
