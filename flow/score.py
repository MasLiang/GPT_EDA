"""Frozen per-design guards and validation ranking for the seven-design panel."""
import json
from pathlib import Path
from statistics import mean

HERE = Path(__file__).resolve().parent
C = json.loads((HERE / 'contract.json').read_text())
EPS = C['timing_tolerance_ns']
ANCHORS = ('Config3', 'PureSTA-2.5', 'Config3-TD')
TRAIN = ('T05', 'T06', 'T10', 'T12')
VALIDATION = ('V05', 'V06', 'V07')
SIDES = ('setup', 'hold')
COSTS = ('new_buffers', 'net_buffers', 'added_buffer_area_um2', 'net_buffer_area_um2', 'delta_area_um2')


def timing_pair(value, other, primary):
    period = primary['period_ns']
    result = {}
    for side in SIDES:
        wns = side+'_wns_ps'
        tns = side+'_tns_ns'
        den = period + abs(primary[tns])
        result[side] = dict(delta_wns_ps=value[wns]-other[wns], delta_wns_cycles=(value[wns]-other[wns])/(1000*period),
                            delta_tns_ns=value[tns]-other[tns], delta_scaled_tns=(value[tns]-other[tns])/den,
                            tns_denominator_ns=den, candidate_scaled_tns=value[tns]/den)
    result['delta_repair'] = {k:value[k]-other[k] for k in COSTS}
    result.update(delta_vias=value['vias']-other['vias'],delta_wirelength_um=value['wl_um']-other['wl_um'],
                  delta_gp_s=value['gp_wall_s']-other['gp_wall_s'])
    return result


def gp_limit(primary_gp_wall_s):
    return max(C['minimum_frozen_gp_cap_s'], C['formal_gp_time_multiple']*primary_gp_wall_s)


def case_score(alias, value, refs, threads):
    primary = refs['Config3']
    pairs = {'Config3': timing_pair(value, primary, primary)}
    result = pairs['Config3']
    caps = dict(gp_wall_s=gp_limit(primary['gp_wall_s']),
                setup_wns_regression_ps=1000*primary['period_ns']*C['setup_wns_regression_fraction_of_period'],
                setup_tns_regression_ns=result['setup']['tns_denominator_ns']*C['setup_tns_regression_fraction_of_primary_denominator'],
                vias=primary['vias']*(1+C['worst_allowed_via_growth_fraction']),
                added_buffer_area_um2=(primary['added_buffer_area_um2']*(1+C['worst_allowed_new_buffer_area_growth_fraction'])
                                       if primary['added_buffer_area_um2']>0 else 1.0))
    issues = []
    if not value['connected'] or value['drc'] != 0:
        issues.append('route_not_clean')
    for side in SIDES:
        if primary[side+'_tns_ns'] >= -EPS and primary[side+'_wns_ps'] >= -1000*EPS:
            if value[side+'_tns_ns'] < -EPS or value[side+'_wns_ps'] < -1000*EPS:
                issues.append(side+'_lost_closure')
    for side in SIDES:
        for metric, unit in [('wns','ps'),('tns','ns')]:
            allowance = caps['setup_'+metric+'_regression_'+unit] if side=='setup' else 0
            if result[side]['delta_'+metric+'_'+unit] < -allowance-(1000*EPS if metric=='wns' else EPS):
                issues.append(side+'_'+metric+'_regression')
    # The two-core exploration time includes contention with three other slots.
    if threads==8 and value['gp_wall_s'] > caps['gp_wall_s']:
        issues.append('formal_gp_cap')
    for key in ('vias','added_buffer_area_um2'):
        if value[key] > caps[key]+EPS:
            issues.append(key+'_cap')
    substantial_hold = (result['hold']['delta_wns_cycles'] < -0.01-EPS/primary['period_ns']
                        or result['hold']['delta_tns_ns'] < -0.02*result['hold']['tns_denominator_ns']-EPS)
    urgent = any(i.startswith('setup_') or i in ('route_not_clean','hold_lost_closure') for i in issues)
    return dict(alias=alias,status='COMPLETE',eligible=not issues,issues=issues,stop_heavy=urgent or substantial_hold,
                pairs=pairs,metrics=value,limits=caps,threads=threads,resource_class='formal_8p' if threads==8 else 'exploratory_2p')


def grade(values, primary):
    periods = [primary[a]['period_ns'] for a in values]
    rows = list(values.values())
    worst = [min(r['setup_wns_ps'],r['hold_wns_ps'])/1000/p for r,p in zip(rows,periods)]
    both = sum(all(r[s+'_tns_ns']>=-EPS and r[s+'_wns_ps']>=-1000*EPS for s in SIDES) for r in rows)
    margins = [r['setup_ws_ns']/p for r,p in zip(rows,periods)]
    side_wns = {s:min(r[s+'_wns_ps']/1000/p for r,p in zip(rows,periods)) for s in SIDES}
    side_tns = {s:mean(values[a][s+'_tns_ns']/(primary[a]['period_ns']+abs(primary[a][s+'_tns_ns'])) for a in values)
                for s in SIDES}
    rank = (both,min(worst),mean(worst),mean(side_tns.values()),min(margins),mean(margins))
    return dict(rank=[round(x,9) for x in rank],worst_wns_cycles=side_wns,mean_scaled_tns=side_tns)


def panel_from_cases(cases, references, *, role, suite):
    keys = {'train':TRAIN,'validation':VALIDATION,'submission':TRAIN+VALIDATION}[suite]
    if role not in ('writer','controller') or (role=='writer' and suite!='train'):
        raise ValueError('Unauthorized panel')
    if set(cases)!=set(keys):
        raise ValueError('Wrong case set')
    issues = [a+'.'+i for a in keys for i in cases[a].get('issues',())]
    for a in keys:
        if not cases[a].get('pairs'):
            issues.append(a+'.incomplete')
    valid = [r for r in cases.values() if r.get('pairs')]
    if len({v['binary_sha256'] for v in valid})>1 or len({v['threads'] for v in valid})>1:
        issues.append('mixed_binary_or_resource_class')
    if role=='controller' and any(v['threads']!=8 for v in valid):
        issues.append('eight_core_submission_required')
    scores = {}
    if suite in ('validation','submission') and all(cases[a].get('pairs') for a in VALIDATION):
        refs = {a:references(a) for a in VALIDATION}
        primary = {a:refs[a]['Config3'] for a in VALIDATION}
        for name in ANCHORS:
            scores[name]=grade({a:refs[a][name] for a in VALIDATION},primary)
        cand = scores['candidate']=grade({a:cases[a]['metrics'] for a in VALIDATION},primary)
        for name in ANCHORS:
            if cand['rank'] <= scores[name]['rank']:
                issues.append('validation.no_strict_timing_win.'+name)
        for family in ('worst_wns_cycles','mean_scaled_tns'):
            for side in SIDES:
                if round(cand[family][side],9)<round(scores['Config3'][family][side],9):
                    issues.append('validation.regressed.'+family+'.'+side)
    return dict(eligible=not issues,can_promote=not issues and role=='controller' and suite=='submission',
                issues=issues,suite=suite,cases=cases,grade=scores)
