#!/usr/bin/env python3
"""Solver output.json + mapping.json -> XHSTT archive with a solution (for HSEval / online validator).

The original Instance is copied into the archive and a SolutionGroups element is added.
A quick internal check is also computed (clashes, unavailable-time violations, unplaced duration).
The last printed line is:  REPORT <clashes> <unavailable_violations> <unassigned_duration>
"""
import argparse
import datetime
import json
import xml.etree.ElementTree as ET
from collections import defaultdict


def strip_ns(root):
    for el in root.iter():
        if isinstance(el.tag, str) and '}' in el.tag:
            el.tag = el.tag.split('}', 1)[1]


def runs_of(slots):
    runs = []
    for s in sorted(slots):
        if runs and runs[-1][-1][0] == s[0] and runs[-1][-1][1] + 1 == s[1]:
            runs[-1].append(s)
        else:
            runs.append([s])
    return runs


def allocate(durs, slots):
    """durs: [(idx, dur)], slots: iterable of (day, lesson) -> {idx: [piece, ...]}, piece = list of consecutive slots."""
    free = set(slots)
    out = {}
    for idx, d in sorted(durs, key=lambda x: -x[1]):
        pieces, need = [], d
        while need > 0 and free:
            runs = runs_of(free)
            fit = [r for r in runs if len(r) >= need]
            if fit:
                take = min(fit, key=len)[:need]
            else:
                r = max(runs, key=len)
                take = r[:min(len(r), need)]
            pieces.append(take)
            need -= len(take)
            free -= set(take)
        out[idx] = pieces
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('archive')
    ap.add_argument('--mapping', required=True)
    ap.add_argument('--solution', required=True)
    ap.add_argument('--out', required=True)
    ap.add_argument('--contributor', default='tt-solver')
    ap.add_argument('--description', default='simulated annealing + kempe chains')
    args = ap.parse_args()

    mp = json.load(open(args.mapping, encoding='utf-8'))
    sol = json.load(open(args.solution, encoding='utf-8'))
    grid = mp['grid']

    used = defaultdict(lambda: defaultdict(list))
    for cn, days in sol.items():
        for d, lessons in enumerate(days):
            for l, cell in enumerate(lessons):
                if cell['subject'] != '#':
                    used[cn][cell['subject']].append((d, l))

    placed = {}  # event id -> [piece, ...]
    for cn, subs in mp['class_events'].items():
        for sn, evs in subs.items():
            avail = set(used[cn].get(sn, []))
            normal = []
            for ev in evs:
                fx = [tuple(x) for x in ev['fixed']] if ev.get('fixed') else None
                if fx and all(s in avail for s in fx):
                    avail -= set(fx)
                    placed[ev['id']] = [fx]
                else:
                    normal.append(ev)
            alloc = allocate([(i, e['dur']) for i, e in enumerate(normal)], avail)
            for i, e in enumerate(normal):
                placed[e['id']] = alloc[i]

    # --- internal check
    unav = {r: {tuple(x) for x in v} for r, v in mp['unavailable'].items()}
    busy = defaultdict(int)
    unassigned = 0
    for e in mp['events']:
        pieces = placed.get(e['id'], [])
        unassigned += e['dur'] - sum(len(p) for p in pieces)
        for p in pieces:
            for s in p:
                for r in mp['event_resources'].get(e['id'], []):
                    busy[(r, s)] += 1
    clashes = sum(c - 1 for c in busy.values() if c > 1)
    unav_viol = sum(1 for (r, s) in busy if s in unav.get(r, ()))

    # --- xml
    tree = ET.parse(args.archive)
    root = tree.getroot()
    strip_ns(root)
    inst = next(i for i in root.findall('./Instances/Instance') if i.get('Id') == mp['instance'])

    new = ET.Element('HighSchoolTimetableArchive', root.attrib)
    for ch in root:
        if ch.tag.lower() == 'metadata':
            new.append(ch)
    ET.SubElement(ET.SubElement(new, 'Instances'), 'Dummy')
    new.find('Instances').clear()
    new.find('Instances').append(inst)

    sgs = ET.SubElement(new, 'SolutionGroups')
    sg = ET.SubElement(sgs, 'SolutionGroup', {'Id': 'SG-' + args.contributor})
    md = ET.SubElement(sg, 'MetaData')
    ET.SubElement(md, 'Contributor').text = args.contributor
    ET.SubElement(md, 'Date').text = datetime.date.today().isoformat()
    ET.SubElement(md, 'Description').text = args.description
    ET.SubElement(md, 'Remarks').text = (f'internal check: clashes={clashes}, '
                                          f'unavailable={unav_viol}, unassigned_duration={unassigned}')
    s = ET.SubElement(sg, 'Solution', {'Reference': mp['instance']})
    ET.SubElement(s, 'Description').text = args.description
    evs_el = ET.SubElement(s, 'Events')

    for e in mp['events']:
        eid = e['id']
        pieces = placed.get(eid, [])
        rest = e['dur'] - sum(len(p) for p in pieces)
        subs = [(len(p), grid[p[0][0]][p[0][1]]) for p in sorted(pieces, key=lambda p: p[0])]
        if rest > 0:
            subs.append((rest, None))
        for dur, tid in subs:
            el = ET.SubElement(evs_el, 'Event', {'Reference': eid})
            ET.SubElement(el, 'Duration').text = str(dur)
            if tid:
                ET.SubElement(el, 'Time', {'Reference': tid})
            asg = mp['assigned'].get(eid)
            if asg:
                rs = ET.SubElement(el, 'Resources')
                for a in asg:
                    r = ET.SubElement(rs, 'Resource', {'Reference': a['resource']})
                    if a.get('role'):
                        ET.SubElement(r, 'Role').text = a['role']

    if hasattr(ET, 'indent'):
        ET.indent(new)
    ET.ElementTree(new).write(args.out, encoding='utf-8', xml_declaration=True)

    print(f'solution written: {args.out}')
    print(f'skipped (unsupported) events: {len(mp["skipped"])}')
    print(f'REPORT {clashes} {unav_viol} {unassigned}')


if __name__ == '__main__':
    main()
