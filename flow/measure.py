"""Extract the same physical metrics from archived and freshly generated signoff logs."""
import csv
import gzip
import hashlib
import json
import re
from pathlib import Path

FLOW = Path(__file__).resolve().parent
DATA = FLOW / 'data'
MANIFEST = json.loads((DATA / 'manifest.json').read_text())
CASES = MANIFEST['cases']
ARMS = ('Config3', 'R12')


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def require(ok, message):
    if not ok:
        raise ValueError(message)


def store(path, value):
    path.write_text(json.dumps(value, indent=2, allow_nan=False) + '\n')


def read_text(path):
    if path.exists():
        return path.read_text()
    with gzip.open(str(path) + '.gz', 'rt') as f:
        return f.read()


def extract(folder, wall):
    log = read_text(folder / 'postroute.log')
    params = dict(re.findall(r'^PR_VALUE (\S+) (\S+)', log, re.M))
    require('PR_STAGE END' in log and int(params['connected']) == 1, f'{folder}: incomplete routing')
    require(int(params['clock_count']) == int(params['propagated_clock_count']) == 1,
            f'{folder}: unexpected clock configuration')
    require(all(int(params[k + '_paths_found']) for k in ('setup', 'hold')), 'missing STA paths')
    metrics = dict(gp_wall_s=wall, period_ns=float(params['clock_period_ns']),
                   drc=int(params['final_drc']), connected=bool(int(params['connected'])),
                   setup_ws_ns=float(params['setup_ws_ns']),
                   vias=int(re.findall(r'Total number of vias = (\d+)', log)[-1]),
                   wl_um=int(re.findall(r'Total wire length = (\d+) um', log)[-1]))
    for side in ('setup', 'hold'):
        metrics[side + '_wns_ps'] = min(0., float(params[side + '_ws_ns'])) * 1000
        metrics[side + '_tns_ns'] = float(params[side + '_tns_ns'])

    def cells(label):
        rows = csv.DictReader(read_text(folder / (label + '.tsv')).splitlines(), delimiter='\t')
        return {r['instance']: (int(r['buffer']), int(r['area_dbu2'])) for r in rows}

    before, after = cells('after_cts'), cells('after_hold')
    scale = int(params['inventory_dbu_per_um']) ** 2
    added = [after[n][1] for n in after.keys() - before.keys() if after[n][0]]
    metrics['new_buffers'] = len(added)
    metrics['added_buffer_area_um2'] = sum(added) / scale

    def totals(inv):
        return (sum(buf for buf, _ in inv.values()),
                sum(area for buf, area in inv.values() if buf) / scale,
                sum(area for _, area in inv.values()) / scale)

    for key, x, y in zip(('net_buffers', 'net_buffer_area_um2', 'delta_area_um2'),
                         totals(after), totals(before)):
        metrics[key] = x - y
    return metrics


def check_coverage(cov):
    """A disconnected load or missing parasitic may hide negative slack."""
    for key in ('missing_input_delays', 'missing_output_delays', 'multiple_clock_pins',
                'unconstrained_endpoints', 'unclocked_pins', 'timing_loops',
                'invalid_generated_clocks', 'unannotated_routed_nets',
                'partially_unannotated_drivers', 'unresolved_unannotated_drivers',
                'loaded_unannotated_drivers'):
        require(cov[key] == 0, f'{key}: {cov[key]}')
    for key in ('cts_created_buffers', 'endpoint_count', 'spef_net_count', 'routed_net_count'):
        require(cov[key] > 0, 'Empty measurement: ' + key)


def live_coverage(folder):
    work = folder / 'postroute'
    log = (folder / 'postroute.log').read_text()
    params = dict(re.findall(r'^PR_VALUE (\S+) (\S+)', log, re.M))
    cov = {key: int(params[key]) for key in (
        'endpoint_count', 'missing_input_delays', 'missing_output_delays', 'multiple_clock_pins',
        'unconstrained_endpoints', 'unclocked_pins', 'timing_loops', 'invalid_generated_clocks')}
    cov['cts_created_buffers'] = sum(map(int, re.findall(
        r'\[INFO CTS-0018\]\s+Created (\d+) clock buffers', log)))
    cov.update(spef_coverage(work))
    ann = (work / 'annotation.rpt').read_text()
    m = re.search(r'Found (\d+) unannotated drivers\.\n(.*?)Found (\d+) partially unannotated', ann, re.S)
    require(m, 'Missing annotation report')
    names = [spelling(s.strip()) for s in m[2].splitlines() if s.strip()]
    require(len(names) == int(m[1]), 'Incomplete driver list')
    loads = {}
    for line in (work / 'driver_loads.tsv').read_text().splitlines():
        name, n = line.rsplit('\t', 1)
        loads[spelling(name)] = int(n)
    cov.update(partially_unannotated_drivers=int(m[3]),
               unresolved_unannotated_drivers=sum(n not in loads for n in names),
               loaded_unannotated_drivers=sum(loads.get(n, 0) > 1 for n in names))
    check_coverage(cov)
    return cov


def spelling(name):
    # OpenDB uses LEF escaping, OpenRCX quotes bus and hierarchy delimiters in SPEF.
    return name.replace("\\", "")


def spef_coverage(folder):
    names, described, ports = {}, set(), 0
    with (folder / "design.spef").open(errors="strict") as stream:
        for raw in stream:
            if raw.startswith("*D_NET "):
                value = raw.split()[1]
                described.add(spelling(names.get(value, value)))
            elif re.match(r"^\*\d+\s+\S+", raw):
                index, name = raw.rstrip().split(maxsplit=1)
                names[index] = name
            elif raw.startswith("*P "):
                ports += 1
    routed = {spelling(line) for line in (folder / "routed_nets.txt").read_text().splitlines()}
    return dict(spef_net_count=len(described), routed_net_count=len(routed),
                unannotated_routed_nets=len(routed-described), spef_ports=ports)
