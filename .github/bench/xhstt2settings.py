#!/usr/bin/env python3

import argparse
import json
import os
import re
import sys
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict

LETTERS = list("АБВГДЕЖЗИКЛМНОПРСТУФХЦЧШЩЭЮЯ")
PER_NUMBER = len(LETTERS)

ROOM_RE = re.compile(r'room|sala\b|salle|raum|space|venue', re.I)
CLASS_RE = re.compile(r'class|student|group|grade|form\b|cohort|turma|klas|grupo', re.I)


def strip_ns(root):
    for el in root.iter():
        if isinstance(el.tag, str) and '}' in el.tag:
            el.tag = el.tag.split('}', 1)[1]


def ref(el):
    return None if el is None else el.get('Reference')


def text(el, tag, default=None):
    c = el.find(tag)
    return default if c is None or c.text is None else c.text.strip()


def truthy(s):
    return str(s).strip().lower() in ('true', '1')


def dump_event_xml(ev_el, indent=0):
    s = ET.tostring(ev_el, encoding='unicode')
    return '\n'.join(' ' * indent + line for line in s.splitlines())


def convert(inst, args):
    iid = inst.get('Id') or 'instance'
    msgs = []

    def warn(m):
        msgs.append(m)
        print(f'[{iid}] WARNING: {m}')

    times_el = inst.find('Times')
    if times_el is None:
        raise SystemExit(f'[{iid}] no <Times>')
    day_ids = [d.get('Id') for d in times_el.findall('./TimeGroups/Day')]
    raw = [(t.get('Id'), ref(t.find('Day'))) for t in times_el.findall('Time')]
    if not day_ids:
        for _, d in raw:
            if d and d not in day_ids:
                day_ids.append(d)
    if not day_ids or any(d not in day_ids for _, d in raw):
        raise SystemExit(f'[{iid}] cannot determine day of every Time (need <Day Reference>)')

    didx = {d: i for i, d in enumerate(day_ids)}
    grid = [[] for _ in day_ids]
    slot_of = {}
    tgroups = defaultdict(set)
    for t in times_el.findall('Time'):
        tid = t.get('Id')
        d = ref(t.find('Day'))
        i = didx[d]
        slot_of[tid] = (i, len(grid[i]))
        grid[i].append(tid)
        tgroups[d].add(tid)
        for g in t.findall('./TimeGroups/TimeGroup'):
            tgroups[g.get('Reference')].add(tid)

    D = len(day_ids)
    L = max(len(g) for g in grid)
    missing = [(d, l) for d in range(D) for l in range(len(grid[d]), L)]
    if missing:
        warn(f'days have different lengths, {len(missing)} slots are padded and blocked')

    def times_of(c):
        out = set()
        box = c.find('Times')
        if box is not None:
            out |= {t.get('Reference') for t in box.findall('Time')}
        box = c.find('TimeGroups')
        if box is not None:
            for g in box:
                out |= tgroups.get(g.get('Reference'), set())
        return out

    rtype_name = {rt.get('Id'): (text(rt, 'Name') or rt.get('Id'))
                  for rt in inst.findall('./Resources/ResourceTypes/ResourceType')}
    res = {}
    rgroups = defaultdict(set)
    for r in inst.findall('./Resources/Resource'):
        rid = r.get('Id')
        res[rid] = {'type': ref(r.find('ResourceType')), 'name': text(r, 'Name', rid)}
        for g in r.findall('./ResourceGroups/ResourceGroup'):
            rgroups[g.get('Reference')].add(rid)

    def kind_t(t):
        if t is None:
            return 'teacher'
        if t in args.class_type:
            return 'class'
        if t in args.room_type:
            return 'room'
        if t in args.teacher_type:
            return 'teacher'
        s = f'{t} {rtype_name.get(t, "")}'
        if ROOM_RE.search(s):
            return 'room'
        if CLASS_RE.search(s):
            return 'class'
        return 'teacher'

    def event_resources(e):
        out = []
        box = e.find('./Resources')
        if box is None:
            return out
        direct = []
        for r in box.findall('Resource'):
            rr = r.get('Reference')
            t = ref(r.find('ResourceType')) or (res[rr]['type'] if rr in res else None)
            direct.append({'ref': rr, 'role': text(r, 'Role'), 'type': t, 'group': None})
        direct_roles = {d['role'] for d in direct if d['ref'] and d['role']}
        for rg in box.findall('ResourceGroup'):
            gr = rg.get('Reference')
            role = text(rg, 'Role')
            if role in direct_roles:
                continue
            members = sorted(rgroups.get(gr, set()))
            if not members:
                warn(f'event {e.get("Id")}: ResourceGroup {gr!r} has no members; role={role!r}')
                continue
            pick = members[0]
            if len(members) > 1:
                warn(f'event {e.get("Id")}: ResourceGroup {gr!r} has {len(members)} members; '
                     f'picking {pick!r} (role={role!r})')
            t = ref(rg.find('ResourceType')) or (res[pick]['type'] if pick in res else None)
            direct.append({'ref': pick, 'role': role, 'type': t,
                           'group': gr, 'group_size': len(members)})
        return direct

    egroups = defaultdict(set)
    events = []
    raw_by_id = {}
    for e in inst.findall('./Events/Event'):
        eid = e.get('Id')
        raw_by_id[eid] = e
        for g in e.findall('./EventGroups/EventGroup'):
            egroups[g.get('Reference')].add(eid)
        rs = event_resources(e)
        tref = ref(e.find('Time'))
        events.append({'id': eid, 'dur': int(text(e, 'Duration', '1')),
                       'time': tref if tref in slot_of else None,
                       'course': ref(e.find('Course')), 'res': rs})

    cons = inst.find('Constraints')
    cons_list = list(cons) if cons is not None else []

    def applies_res(c):
        out = set()
        a = c.find('AppliesTo')
        if a is not None:
            out |= {r.get('Reference') for r in a.findall('./Resources/Resource')}
            for g in a.findall('./ResourceGroups/ResourceGroup'):
                out |= rgroups.get(g.get('Reference'), set())
        return out

    def applies_ev(c):
        out = set()
        a = c.find('AppliesTo')
        if a is not None:
            out |= {r.get('Reference') for r in a.findall('./Events/Event')}
            for g in a.findall('./EventGroups/EventGroup'):
                out |= egroups.get(g.get('Reference'), set())
        return out

    unavail = defaultdict(set)
    for c in cons_list:
        if c.tag != 'AvoidUnavailableTimesConstraint':
            continue
        if not (truthy(text(c, 'Required', 'false')) or args.soft_as_hard):
            continue
        ts = {slot_of[t] for t in times_of(c) if t in slot_of}
        for r in applies_res(c):
            unavail[r] |= ts

    prefer = {}
    for c in cons_list:
        if c.tag != 'PreferResourcesConstraint':
            continue
        cand = set()
        box = c.find('ResourceGroups')
        if box is not None:
            for g in box:
                cand |= rgroups.get(g.get('Reference'), set())
        box = c.find('Resources')
        if box is not None:
            cand |= {r.get('Reference') for r in box.findall('Resource')}
        role = text(c, 'Role')
        for eid in applies_ev(c):
            k = (eid, role)
            prefer[k] = cand if k not in prefer else prefer[k] & cand

    handled = {'AvoidUnavailableTimesConstraint', 'PreferResourcesConstraint',
               'AssignTimeConstraint', 'AvoidClashesConstraint', 'AssignResourceConstraint'}
    ignored = Counter(c.tag for c in cons_list if c.tag not in handled)
    if ignored:
        print(f'[{iid}] ignored constraint types: ' +
              ', '.join(f'{k}={v}' for k, v in sorted(ignored.items())))

    skipped = []
    skip_reasons = Counter()
    skip_examples = {}
    dumped_multi = 0
    dumped_no_cls = 0

    def record_skip(ev, reason, detail=''):
        entry = {'id': ev['id'], 'dur': ev['dur'], 'reason': reason, 'detail': detail}
        skipped.append(entry)
        skip_reasons[reason] += 1
        if reason not in skip_examples:
            skip_examples[reason] = (ev['id'], detail)
        return entry

    sup = []
    room_unassigned = 0
    for ev in events:
        if not ev['res']:
            record_skip(ev, 'no_resources', 'event has no <Resources>')
            continue
        cls = [r for r in ev['res'] if kind_t(r['type']) == 'class']
        cls_refs = {r['ref'] for r in cls if r['ref']}
        if not cls_refs:
            if args.no_class == 'skip':
                role_summary = Counter((r.get('role') or r.get('type') or '?') for r in ev['res'])
                record_skip(ev, 'no_class_resource', f'roles={dict(role_summary)}')
                if args.dump_samples and dumped_no_cls < args.dump_samples:
                    print(f'[{iid}] --- sample no_class event {ev["id"]} ---')
                    print(dump_event_xml(raw_by_id[ev['id']], indent=2))
                    dumped_no_cls += 1
                continue
            dummy = f'_event_{ev["id"]}'
            if dummy not in res:
                res[dummy] = {'type': '_DummyClass', 'name': dummy}
            cls_ref = dummy
        elif len(cls_refs) > 1:
            if args.multi_class == 'skip':
                record_skip(ev, 'multi_class_resource', f'classes={sorted(cls_refs)}')
                if args.dump_samples and dumped_multi < args.dump_samples:
                    print(f'[{iid}] --- sample multi_class event {ev["id"]} ---')
                    print(dump_event_xml(raw_by_id[ev['id']], indent=2))
                    dumped_multi += 1
                continue
            elif args.multi_class == 'first':
                cls_ref = sorted(cls_refs)[0]
                warn(f'event {ev["id"]}: multi-class {sorted(cls_refs)}, using {cls_ref!r} only (semantics lost)')
            else:
                raise SystemExit(f'[{iid}] --multi-class={args.multi_class} not implemented')
        else:
            cls_ref = next(iter(cls_refs))

        ev.update({'cls': cls_ref, 'teachers': [], 'rooms': [],
                   'unassigned': [], 'assigned': []})
        for r in ev['res']:
            k = kind_t(r['type'])
            if k == 'class':
                continue
            if r['ref'] is None:
                if k == 'teacher':
                    ev['unassigned'].append(r)
                else:
                    room_unassigned += 1
            elif k == 'teacher':
                if r['ref'] not in ev['teachers']:
                    ev['teachers'].append(r['ref'])
            else:
                ev['rooms'].append(r['ref'])
        sup.append(ev)
    if room_unassigned:
        warn(f'{room_unassigned} unassigned room roles are ignored (rooms are not assigned by the solver)')

    def capacity(t):
        return D * L - len(set(unavail.get(t, set())) | set(missing))

    load = defaultdict(int)
    for ev in sup:
        for t in ev['teachers']:
            load[t] += ev['dur']

    final = []
    for ev in sorted(sup, key=lambda e: -e['dur']):
        if not ev['unassigned']:
            final.append(ev)
            continue
        if args.no_assign:
            record_skip(ev, 'no_assign', f'unassigned roles={[r.get("role") for r in ev["unassigned"]]}')
            continue
        picked = []
        ok = True
        fail_detail = ''
        for r in ev['unassigned']:
            cands = [x for x, v in res.items() if v['type'] == r['type']]
            p = prefer.get((ev['id'], r['role']), prefer.get((ev['id'], None)))
            if p is not None:
                cands = [x for x in cands if x in p]
            cands = [x for x in cands
                     if x not in ev['teachers'] and x not in [q for q, _ in picked]]
            if not cands:
                ok = False
                fail_detail = f'role={r.get("role")!r} type={r.get("type")!r}'
                break
            best = min(cands, key=lambda x: (load[x] + ev['dur']) / max(1, capacity(x)))
            picked.append((best, r['role']))
            load[best] += ev['dur']
        if not ok:
            record_skip(ev, 'no_teacher_candidate', fail_detail)
            continue
        for best, role in picked:
            ev['teachers'].append(best)
            ev['assigned'].append({'resource': best, 'role': role})
        final.append(ev)

    sup = final

    class_refs = []
    for e in sup:
        if e['cls'] not in class_refs:
            class_refs.append(e['cls'])
    class_refs.sort(key=lambda c: list(res).index(c) if c in res else 0)
    cname = {c: f'{i // PER_NUMBER + 1} {LETTERS[i % PER_NUMBER]}'
             for i, c in enumerate(class_refs)}
    count = []
    n = len(class_refs)
    while n > 0:
        count.append(min(PER_NUMBER, n))
        n -= PER_NUMBER

    subj_key = {}
    subj_info = {}
    hours = defaultdict(lambda: defaultdict(int))
    class_events = defaultdict(lambda: defaultdict(list))
    teacher_subj = defaultdict(lambda: defaultdict(set))
    teacher_room = {}
    room_groups = {}
    constants = defaultdict(dict)

    for ev in sup:
        cn = cname[ev['cls']]
        rooms = sorted(set(ev['rooms']))
        if len(rooms) > 1:
            warn(f'event {ev["id"]}: several preassigned rooms, only {rooms[0]} is used')
            rooms = rooms[:1]
        teachers = sorted(set(ev['teachers']))
        key = (ev['course'] or '', tuple(teachers), tuple(rooms))
        sn = subj_key.setdefault(key, f'S{len(subj_key) + 1:04d}')
        subj_info[sn] = {'course': key[0], 'teachers': list(key[1]), 'rooms': list(key[2])}
        hours[cn][sn] += ev['dur']

        fixed = None
        if ev['time']:
            d, l = slot_of[ev['time']]
            if l + ev['dur'] > len(grid[d]):
                warn(f'event {ev["id"]}: fixed time + duration crosses the end of the day')
            else:
                fixed = [[d, l + k] for k in range(ev['dur'])]
                for dd, ll in fixed:
                    k = f'{dd}-{ll}'
                    if k in constants[cn]:
                        warn(f'class {cn}: two fixed events in slot {k}')
                    constants[cn][k] = sn
        class_events[cn][sn].append({'id': ev['id'], 'dur': ev['dur'], 'fixed': fixed})

        tl = teachers or [f'_dummy_{cn}']
        for t in tl:
            teacher_subj[t][sn].add(cn)
        if rooms:
            room_groups[f'R:{rooms[0]}'] = [rooms[0]]
            teacher_room[(tl[0], sn)] = f'R:{rooms[0]}'

    miss_list = [[d, l] for d, l in missing]
    teachers_json = {}
    for t, subs in teacher_subj.items():
        free = sorted(set(unavail.get(t, set())) | set(missing))
        entries = []
        for sn, cl in sorted(subs.items()):
            e = {'subject': sn, 'classes': sorted(cl)}
            if (t, sn) in teacher_room:
                e['classrooms'] = [teacher_room[(t, sn)]]
            entries.append(e)
        teachers_json[t] = {'free': [[list(x) for x in free]], 'subjects': entries}

    blocked = {}
    for c in class_refs:
        b = sorted(set(unavail.get(c, set())) | set(missing))
        if b:
            blocked[cname[c]] = [f'{d}-{l}' for d, l in b]

    subjects = [[sn, 1] for sn in sorted(subj_info)]
    crossing = {sn: {sn: True} for sn in subj_info}

    settings = {
        'working_days_per_week': D,
        'max_lesson_count_per_day': L,
        'number_of_shifts': 1,
        'shift_crossing': 0,
        'max_lesson_for_teacher': L,
        'subjects': subjects,
        'classes': {'count': count,
                    'lessons': {cname[c]: dict(hours[cname[c]]) for c in class_refs}},
        'classrooms': {'enable': 1 if room_groups else 0, 'rooms': room_groups},
        'teachers': teachers_json,
        'groups': {},
        'constants': constants,
        'blocked': blocked,
        'crossing': crossing,
    }

    ev_res = {}
    for ev in events:
        ids = [r['ref'] for r in ev['res'] if r['ref']]
        ids += [a['resource'] for a in ev.get('assigned', [])]
        ev_res[ev['id']] = ids

    mapping = {
        'instance': iid,
        'days': D,
        'lessons': L,
        'grid': grid,
        'classes': {cname[c]: c for c in class_refs},
        'subjects': subj_info,
        'class_events': class_events,
        'skipped': skipped,
        'assigned': {e['id']: e['assigned'] for e in sup if e.get('assigned')},
        'events': [{'id': e['id'], 'dur': e['dur']} for e in events],
        'event_resources': ev_res,
        'unavailable': {r: sorted([list(x) for x in v]) for r, v in unavail.items()},
        'warnings': msgs,
    }

    outdir = os.path.join(args.out, re.sub(r'[^\w.-]', '_', iid))
    os.makedirs(outdir, exist_ok=True)
    print(f'OUTDIR={outdir}')
    with open(os.path.join(outdir, 'settings.json'), 'w', encoding='utf-8') as f:
        json.dump(settings, f, ensure_ascii=False)
    with open(os.path.join(outdir, 'mapping.json'), 'w', encoding='utf-8') as f:
        json.dump(mapping, f, ensure_ascii=False)

    total = sum(e['dur'] for e in events)
    skipped_dur = sum(s['dur'] for s in skipped)
    skip_breakdown = ', '.join(f'{k}={v}' for k, v in sorted(skip_reasons.items()))
    summary = (f'[{iid}] days={D} lessons/day={L} classes={len(class_refs)} '
               f'teachers={len(teachers_json)} subjects={len(subjects)} '
               f'rooms={len(room_groups)} events={len(events)} '
               f'skipped_events={len(skipped)}')
    if skip_breakdown:
        summary += f'[{skip_breakdown}]'
    summary += f' (duration {skipped_dur}/{total}) -> {outdir}'
    print(summary)

    if not sup:
        status = 'unsupported' if (
            skip_reasons.get('multi_class_resource', 0) > 0
            or skip_reasons.get('no_class_resource', 0) > 0
        ) else 'degenerate'
        print(f'[{iid}] STATUS={status.upper()}: no events could be scheduled ({skip_breakdown})')
    elif skip_examples:
        print(f'[{iid}] skip details:')
        for reason, (eid, detail) in sorted(skip_examples.items()):
            print(f'[{iid}]   {reason}: e.g. event {eid} {detail}')


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('archive')
    ap.add_argument('--out', default='work')
    ap.add_argument('--instance', action='append',
                    help='Instance Id (repeatable); default: all instances')
    ap.add_argument('--no-assign', action='store_true',
                    help='do not assign teachers to unassigned teacher roles (such events are skipped)')
    ap.add_argument('--soft-as-hard', action='store_true',
                    help='treat non-required AvoidUnavailableTimes as hard too')
    ap.add_argument('--class-type', action='append', default=[],
                    help='ResourceType Id to treat as "class" (repeatable)')
    ap.add_argument('--room-type', action='append', default=[],
                    help='ResourceType Id to treat as "room" (repeatable)')
    ap.add_argument('--teacher-type', action='append', default=[],
                    help='ResourceType Id to treat as "teacher" (repeatable)')
    ap.add_argument('--multi-class', choices=['skip', 'first'], default='skip',
                    help='how to handle events with >1 class (default: skip)')
    ap.add_argument('--no-class', choices=['skip', 'dummy'], default='skip',
                    help='how to handle events with no class (default: skip)')
    ap.add_argument('--dump-samples', type=int, default=0, metavar='N',
                    help='dump raw XML of first N events per skip reason')
    args = ap.parse_args()

    root = ET.parse(args.archive).getroot()
    strip_ns(root)
    insts = root.findall('./Instances/Instance')
    if not insts:
        sys.exit('no instances found')
    for inst in insts:
        if args.instance and inst.get('Id') not in args.instance:
            continue
        convert(inst, args)


if __name__ == '__main__':
    main()