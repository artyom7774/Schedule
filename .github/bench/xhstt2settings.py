#!/usr/bin/env python3
"""XHSTT (XML High School Timetabling) archive -> solver settings.json.

For every Instance in the archive writes  <out>/<InstanceId>/settings.json  and  mapping.json
(mapping.json is required by settings2xhstt.py to convert the solution back).

Mapping model:
  class-type resource         -> solver class ("1 А", "1 Б", ...)
  teacher-type resource       -> teacher
  room-type resource          -> classroom (a classroom group holding one room)
  Event (one Class resource)  -> subject hours; subject = (Course, set of teachers, set of rooms)
  Duration=d                  -> d hours (consecutive slots are merged when converting back)
  Event.Time (preassigned)    -> constants
  AvoidUnavailableTimes (Required) -> teacher.free (teacher) / blocked (class)
"""
import argparse
import json
import os
import re
import sys
import xml.etree.ElementTree as ET
from collections import Counter, defaultdict

LETTERS = list("АБВГДЕЖЗИКЛМНОПРСТУФХЦЧШЩЭЮЯ")  # 28, как в солвере (без "-")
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


def convert(inst, args):
    iid = inst.get('Id') or 'instance'
    msgs = []

    def warn(m):
        msgs.append(m)
        print(f'[{iid}] WARNING: {m}')

    # ------------------------------------------------------------------ times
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

    # -------------------------------------------------------------- resources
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

    # ----------------------------------------------------------------- events
    egroups = defaultdict(set)
    events = []
    for e in inst.findall('./Events/Event'):
        eid = e.get('Id')
        for g in e.findall('./EventGroups/EventGroup'):
            egroups[g.get('Reference')].add(eid)
        rs = []
        for r in e.findall('./Resources/Resource'):
            rr = r.get('Reference')
            t = ref(r.find('ResourceType')) or (res[rr]['type'] if rr in res else None)
            rs.append({'ref': rr, 'role': text(r, 'Role'), 'type': t})
        tref = ref(e.find('Time'))
        events.append({'id': eid, 'dur': int(text(e, 'Duration', '1')),
                       'time': tref if tref in slot_of else None,
                       'course': ref(e.find('Course')), 'res': rs})

    # ------------------------------------------------------------ constraints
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

    # ----------------------------------------- split events into supported / skipped
    skipped = []
    sup = []
    room_unassigned = 0
    for ev in events:
        cls = [r for r in ev['res'] if kind_t(r['type']) == 'class']
        if len(cls) != 1 or cls[0]['ref'] is None:
            skipped.append({'id': ev['id'], 'dur': ev['dur'],
                            'reason': 'needs exactly one preassigned class resource (joint/class-less events unsupported)'})
            continue
        ev.update({'cls': cls[0]['ref'], 'teachers': [], 'rooms': [], 'unassigned': [], 'assigned': []})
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

    # ---------------------------------------------- assign unassigned teachers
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
            skipped.append({'id': ev['id'], 'dur': ev['dur'], 'reason': 'unassigned teacher role (--no-assign)'})
            continue
        picked = []
        ok = True
        for r in ev['unassigned']:
            cands = [x for x, v in res.items() if v['type'] == r['type']]
            p = prefer.get((ev['id'], r['role']), prefer.get((ev['id'], None)))
            if p is not None:
                cands = [x for x in cands if x in p]
            cands = [x for x in cands if x not in ev['teachers'] and x not in [q for q, _ in picked]]
            if not cands:
                ok = False
                break
            best = min(cands, key=lambda x: (load[x] + ev['dur']) / max(1, capacity(x)))
            picked.append((best, r['role']))
            load[best] += ev['dur']
        if not ok:
            skipped.append({'id': ev['id'], 'dur': ev['dur'], 'reason': 'no candidate for unassigned teacher role'})
            continue
        for best, role in picked:
            ev['teachers'].append(best)
            ev['assigned'].append({'resource': best, 'role': role})
        final.append(ev)
    sup = [e for e in events if e in final]  # original order

    # ----------------------------------------------------------------- classes
    class_refs = []
    for e in sup:
        if e['cls'] not in class_refs:
            class_refs.append(e['cls'])
    class_refs.sort(key=lambda c: list(res).index(c) if c in res else 0)
    cname = {c: f'{i // PER_NUMBER + 1} {LETTERS[i % PER_NUMBER]}' for i, c in enumerate(class_refs)}
    count = []
    n = len(class_refs)
    while n > 0:
        count.append(min(PER_NUMBER, n))
        n -= PER_NUMBER

    # ---------------------------------------------------------------- subjects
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

    # ------------------------------------------------------- teachers / blocked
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
    with open(os.path.join(outdir, 'settings.json'), 'w', encoding='utf-8') as f:
        json.dump(settings, f, ensure_ascii=False)
    with open(os.path.join(outdir, 'mapping.json'), 'w', encoding='utf-8') as f:
        json.dump(mapping, f, ensure_ascii=False)

    total = sum(e['dur'] for e in events)
    skipped_dur = sum(s['dur'] for s in skipped)
    print(f'[{iid}] days={D} lessons/day={L} classes={len(class_refs)} teachers={len(teachers_json)} '
          f'subjects={len(subjects)} rooms={len(room_groups)} events={len(events)} '
          f'skipped_events={len(skipped)} (duration {skipped_dur}/{total}) -> {outdir}')


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('archive')
    ap.add_argument('--out', default='work')
    ap.add_argument('--instance', action='append', help='Instance Id (repeatable); default: all instances')
    ap.add_argument('--no-assign', action='store_true', help='do not assign teachers to unassigned teacher roles (such events are skipped)')
    ap.add_argument('--soft-as-hard', action='store_true', help='treat non-required AvoidUnavailableTimes as hard too')
    ap.add_argument('--class-type', action='append', default=[], help='ResourceType Id to treat as "class" (repeatable)')
    ap.add_argument('--room-type', action='append', default=[], help='ResourceType Id to treat as "room" (repeatable)')
    ap.add_argument('--teacher-type', action='append', default=[], help='ResourceType Id to treat as "teacher" (repeatable)')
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
