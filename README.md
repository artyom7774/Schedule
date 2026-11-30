<div align="center">

<img src="documentation/logo.png" alt="SuperZavych" width="100%">

# SuperZavych

**A timetable generator that doesn't make the vice-principal cry.**

[Website & docs](https://superzavych.pythonanywhere.com/) · [Download](https://github.com/artyom7774/Schedule/releases) · [Report a bug](https://github.com/artyom7774/Schedule/issues) · [Telegram channel](https://web.telegram.org/k/#@superzavych)

![License](https://img.shields.io/badge/license-GPLv3-blue.svg)
![Stars](https://img.shields.io/github/stars/artyom7774/Schedule?style=flat)

<img src="documentation/demo.gif" alt="Demo: fill in data, press Run, get a timetable" width="800">

</div>

---

## Why I built this

Making a school timetable by hand is a puzzle where every move breaks two other things. A teacher can't be in two rooms at once, Year 9 shouldn't have maths three times on Monday and none on Thursday, and nobody wants a 45-minute "window" between lessons.

So I wrote a program that does the puzzle for you. You describe the school once: classes, teachers, rooms, who is free when. It searches for a timetable and hands you an Excel file.

It's not magic, and I'll tell you where it falls short further down. But on real school it produced a usable timetable in30 minutes where the manual process can took more than week.

---

## What it does

You fill in a few tabs, press **Run**, and get a schedule.

- **Settings**: days per week, lessons per day, parallels, subjects (each with a difficulty), shifts
- **Classes**: how many times per week each class takes each subject
- **Classrooms**: rooms, grouped, and linked to subjects (e.g. chemistry only in the lab)
- **Teachers**: what they teach, to whom, and when they're available
- **Constants**: "this lesson must stay exactly here", frozen before generation starts
- **Groups**: profile groups and split classes
- **Run > Edit > Export**: generate, inspect and edit by class or by teacher, save to `.xlsx`
- **AI assistant**: drop in an old timetable or a spreadsheet and it fills the project for you

---

## Try it in two minutes

**Windows & Linux, no setup:** grab installer from [Releases](https://github.com/artyom7774/Schedule/releases), run it, and go through **Settings → Classes → Classrooms → Teachers**, then hit **Run**.

**From source:**

```bash
git clone https://github.com/artyom7774/Schedule.git
cd Schedule
pip install -r requirements.txt
python start.py
```

Want to see a result before typing in your own data? Open the demo project in `src/files/test/test.json`. Load this file in project and test program on real data yourself.

---

## How it actually works

The core is **simulated annealing**. In code terms, the loop looks roughly like this (simplified):

```python
schedule = initial_schedule()

for i in range(ITERATIONS):
    # temperature falls geometrically from T_START to T_END
    temperature = T_START * (T_END / T_START) ** (i / ITERATIONS)

    candidate = make_small_change(schedule)      # swap / move a lesson
    delta = score(candidate) - score(schedule)   # lower score = better timetable

    # always accept improvements, sometimes accept worse moves
    if delta < 0 or random() < exp(-delta / temperature):
        schedule = candidate

return schedule
```

[Replace with a snippet or description of your real implementation. Mention what a "move" is in your graph model, and how you pick T_START and T_END.]

### What "good" means

Every candidate timetable gets a score: a sum of penalties, each multiplied by a weight you can change. The algorithm tries to push the score down.

| Penalty | In plain words |
|-------------------------|---------------------------------------------------|
| Repeated lessons | Same subject twice in one day for the same class |
| Uneven lessons per day | Six lessons Monday, two Wednesday |
| Gaps in lessons | Windows in a class's day |
| Difficulty distribution | All the hard subjects stacked on one day |
| Teacher free time | A teacher sitting around between two lessons |
| Gaps in groups | One group idle while it still has lessons later |
| Group bonus (a reward) | Lessons where several groups run at the same time |

Because the weights are yours to change, "good" is adjustable. A school that hates teacher windows can raise that weight and regenerate in a minute. You can up canPlaceLesson by 2 time and algorithm create schedule with fewer empty slots.

---

## Numbers

| Dataset | Classes | Teachers | Lessons/week | Generation time |
|---------|---------|----------|--------------|---|
| Small | [10] | [15] | [300] | [<1 min] |
| Medium | [30] | [50] | [1000] | [~2 min] |
| Large | [60] | [100] | [2500] | [~5 min] |

*Measured on [CPU / RAM / OS].*

<img src="documentation/bench/components.png" alt="Score dropping over iterations" width="100%">

*The score dropping as the "temperature" falls. Fast at the start, then slowly polishing.*

---

## The AI assistant

I added it because typing a whole school into forms takes a long time.

Attach a file and it can read it and import the data into the project, or just answer questions about what's in it. It understands `.xlsx`, `.xls`, `.csv`, `.json`, `.txt`, `.md`, `.html`, `.xml`, `.pdf`, `.docx`, and SQLite databases (`.db`, `.sqlite`, `.sqlite3`).

---

## What's next

- [ ] [Web version]
- [ ] [Better handling of hard constraints]
- [ ] [Import from electronic gradebooks]
- [ ] [Tests for the scoring functions]

Ideas and bug reports are welcome in [Issues](https://github.com/artyom7774/Schedule/issues). If you want to contribute, fork the repo, make a branch, and open a pull request. Small fixes are just as welcome as big features.

---

## License & contact

Released under the **GNU General Public License v3.0**, see [LICENSE](LICENSE).

Made by [**artyom7777**](https://github.com/artyom7774). If you use SuperZavych in your school, I'd genuinely love to hear how it went: [Telegram](https://web.telegram.org/k/#@superzavych)
