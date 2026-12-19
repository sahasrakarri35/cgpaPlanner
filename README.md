# cgpaPlanner

**[Open the live planner](https://sahasrakarri35.github.io/cgpaPlanner/web/)** (works on phones too)

A small C++20 command-line tool for students on the **10-point CBCS scale**. It does two things:

- **Calculates your grades:** SGPA for each semester and your overall CGPA, weighted by credits.
- **Plans what you need:** "what grades do I need in my remaining subjects to reach a CGPA of X?" It gives an honest answer, including when the target is out of reach.

## Web page

Use it [online](https://sahasrakarri35.github.io/cgpaPlanner/web/), or open [`web/index.html`](web/index.html) in a browser. There is nothing to install or build. Edit your semesters, move the target, and the page shows the grades to aim for. Your grades stay in that browser; **Save file** and **Open file** use the same JSON format as the command line.

The page has its own JavaScript version of the calculator (`web/engine.js`). `tests/web/parity_test.js` compares it with the C++ program on 300 random transcripts; CTest runs it when Node is installed.

## Grading scale

| Grade  | O  | A+ | A | B+ | B | C | P | F |
|--------|----|----|---|----|---|---|---|---|
| Points | 10 | 9  | 8 | 7  | 6 | 5 | 4 | 0 |

All eight grades count toward GPA. F earns no credit.

- **Credits:** can be fractional, in steps of 0.25 (`1.5`, `3.5`, …), up to 100 per subject.
- **Retakes:** if a course appears more than once, only its best grade counts.
- **Ungraded subjects:** a subject with no grade is *remaining*. It is never counted as 0.

## Build

You need CMake ≥ 3.25, Ninja, a C++20 compiler and [vcpkg](https://github.com/microsoft/vcpkg), with `VCPKG_ROOT` set. On Windows, run this from a *Developer PowerShell for VS*:

```powershell
cmake --preset dev
cmake --build --preset dev
ctest --preset dev
```

Dependencies come from `vcpkg.json` and are pinned to a vcpkg baseline:

| Library | License |
|---|---|
| nlohmann-json | MIT |
| CLI11 | BSD-3-Clause |
| GoogleTest | BSD-3-Clause |

## Usage

The transcript is a JSON file; [`examples/sample_transcript.json`](examples/sample_transcript.json) is a 4-semester example. To create your own, use `cgpa new my.json`. It asks for each semester and subject, and a blank grade means the subject is still remaining. It won't overwrite an existing file unless you add `--force`.

```json
{ "semesters": [ { "name": "Sem 1", "subjects": [
    { "code": "MA101", "title": "Calculus", "credits": 4, "grade": "A" },
    { "code": "CS201", "title": "DSA", "credits": 3.5 },
    { "code": "PH102", "title": "Physics Lab", "credits": 1.5, "locked": "A+" } ] } ] }
```

### `cgpa report`

```
$ cgpa report examples/sample_transcript.json
Sem 1  SGPA: 7.44  (12.5 cr)
Sem 2  SGPA: 6.72  (12.5 cr)
Sem 3  SGPA: 6.73  (13 cr)
Sem 4  SGPA: n/a  (8.5 cr)
CGPA: 7.25
Credits: attempted 38, earned 36.5, GPA 36.5
```

### `cgpa predict`

```
$ cgpa predict examples/sample_transcript.json --target 7.5
Verdict: Achievable
Required average: 8.50
Min CGPA: 6.18
Max CGPA: 7.73
Suggested grades:
  CS301  A+
  CS302  A
Projected CGPA: 7.51
```

- `--lock CODE=GRADE` (repeatable) commits you to a grade in a remaining subject. Locks can also be stored in the file as `"locked"`.
- `--json` on `report` and `predict` prints machine-readable output.

Exit codes:

| Code | Meaning |
|---|---|
| 0 | OK |
| 1 | Usage error |
| 2 | Invalid transcript or target (every problem is listed) |

## How the prediction works

**CGPA** is `Σ credits × points / Σ credits` over every graded course, keeping the best attempt of each. It is never the average of the SGPAs.

**Exact arithmetic.** The solver uses only whole numbers, so a target like 8.50 can't be "met" by 8.4999:
- credits are counted in quarter-credits (`cq = credits × 4`);
- the target must have at most two decimals and becomes `t = target × 100`;
- a total `T = Σ cq × points` meets the target when `100 × T ≥ t × Σ cq`.

**Subject categories:**
- **Fixed:** graded courses.
- **Locked:** remaining subjects with a committed grade.
- **Free:** every other remaining subject. These are what the solver chooses grades for.

A remaining subject that retakes a graded course counts its credits once, and its value is `max(old grade, new grade)`.

**Verdict:**

| Verdict | When |
|---|---|
| Already met | Even F in every free subject reaches the target. |
| Impossible | Even O in every free subject falls short. The best reachable CGPA is shown. |
| Stretch | The required average over the free credits is ≥ 9.0. |
| Achievable | Anything else. |

The required average is `(target × total credits − fixed and locked points) / free credits`, or 0 if that is negative. A Min or Max CGPA that falls just short of the target is rounded down, so it never looks equal to it.

**Suggested grades** are exact, never a heuristic. The solver chooses by these rules, in order:
1. The smallest total that clears the target (least overshoot).
2. Among those, the most even grades (smallest gap between highest and lowest).
3. Then the lowest grades, in subject order.

The least total comes from subset-sum reachability over the possible point totals. The most even plan is the narrowest grade window that can still hit that total exactly. Within that window, the solver picks the lowest grade per subject that can still finish exactly. A test compares the solver with a brute-force search over 300 random transcripts. Planning for 30 remaining subjects takes about 50 ms, even in a Debug build.

## Project layout

```
include/cgpa/   public headers: scale, model, gpa, solver, json_io, cli
src/            implementation (cgpa_core has no dependencies; cgpa_io adds JSON; cgpa_cli adds CLI11)
apps/cgpa/      the executable
web/            the web page (engine.js calculates, app.js is the interface)
tests/          GoogleTest suite (written test-first)
examples/       sample transcript
```

## Known limitations

- Only the CBCS 10-point scale is supported.
- Retakes always keep the highest grade.
- CI runs on Windows (MSVC) only.
