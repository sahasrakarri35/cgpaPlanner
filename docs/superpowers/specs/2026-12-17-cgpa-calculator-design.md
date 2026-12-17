# CGPA Calculator & Target Solver — Design

Date: 2026-12-17
Branch: `feat/cgpa-planner` (from `main`)
Scope: reduced by the owner from the full planner in [`2026-12-17-cpp-cgpa-planner-source-spec.md`](2026-12-17-cpp-cgpa-planner-source-spec.md). That file is kept for reference only; where it disagrees with this doc, this doc wins. Estimated effort: about 2–3 hours.

## 1. Intent and why

A small, clean C++20 command-line tool that a student on the **10-point CBCS scale** can use:
- to get correct SGPA per semester and credit-weighted CGPA;
- to ask "what grades do I need in my remaining subjects to reach CGPA X?" and get an honest answer.

It is a portfolio piece. A reviewer should see tidy CMake/vcpkg, pure tested domain code, exact integer math in the solver, and tests written first.

## 2. Goals, non-goals, anti-goals

**Goals**
- Read semesters and subjects (fractional credits) from a JSON file, or enter them interactively.
- Print each semester's SGPA and the overall CGPA.
- Target solver: verdict, required average, min/max achievable CGPA, suggested discrete grades, with locked subjects respected.
- GoogleTest suite, written test-first.

**Non-goals (dropped from the source spec)**
- To-do list, SQLite, ImGui/ImPlot dashboard, YAML scales, US or custom scales.
- Retake policies other than keep-highest, undo, CSV, migrations.
- Benchmarks, multi-OS CI, coverage gates, sanitizers.

**Anti-goals**
- CGPA computed as the mean of SGPAs.
- An ungraded subject counted as 0. An ungraded subject is "remaining", never F.
- An unreachable target presented as reachable.
- A wrong verdict at a boundary due to floating point (e.g. 8.50 vs 8.4999).

## 3. Constraints
- C++20, CMake ≥ 3.25, vcpkg manifest mode (pinned baseline), Ninja.
- Dependencies: `nlohmann-json`, `cli11`, `gtest`. Nothing else.
- Owner's machine: Windows 11, VS 18 Build Tools (MSVC), vcpkg at `C:\dev\vcpkg`. Must build from a VS Developer shell with `cmake --preset dev`.
- Warnings as errors on our targets: `/W4 /WX /permissive-` on MSVC, `-Wall -Wextra -Wpedantic -Werror` elsewhere.
- Domain code (`cgpa_core`) has no I/O and no third-party dependencies.

## 4. Approaches

**Scope (decided by the owner):** calculator plus target solver only, instead of the full planner, or core-then-dashboard.

**Solver (my call):**
- **Exact dynamic programming over integers. Chosen.** It is provably optimal and easy to check against brute force in tests. At realistic sizes (≤ 30 remaining subjects) it is instant.
- Branch-and-bound: fast, but its optimality is harder to prove.
- Greedy (raise the heaviest subject first): not optimal. Rejected.

## 5. Design

### 5.1 Layout
```
CMakeLists.txt  CMakePresets.json  vcpkg.json  .gitignore  .clang-format  README.md
include/cgpa/{scale,model,gpa,solver,json_io}.hpp
src/{scale,gpa,solver,json_io}.cpp
apps/cgpa/main.cpp
tests/{scale,gpa,solver,json_io,cli}_test.cpp
examples/sample_transcript.json
.github/workflows/ci.yml
```
Targets:
- `cgpa_core`: scale, model, gpa, solver. Standard library only.
- `cgpa_io`: JSON load/save, using nlohmann-json.
- `cgpa`: the CLI, using CLI11.
- `cgpa_tests`.

### 5.2 Scale (hard-coded CBCS)
| Code | O | A+ | A | B+ | B | C | P | F |
|---|---|---|---|---|---|---|---|---|
| Points | 10 | 9 | 8 | 7 | 6 | 5 | 4 | 0 |

- Max is 10. All eight grades count toward GPA.
- `F` counts in GPA but earns no credit.
- Lookup is case-insensitive. An unknown code is a validation error.

### 5.3 Model
```cpp
struct Subject {
  std::string code;                      // course code, e.g. "CS201"
  std::string title;
  double credits;                        // > 0, multiple of 0.25
  std::optional<std::string> grade;      // nullopt = remaining (ungraded)
  std::optional<std::string> locked;     // only for remaining: grade the user commits to
};
struct Semester { std::string name; std::vector<Subject> subjects; };
struct Transcript { std::vector<Semester> semesters; };  // order = chronological
```
Validation returns a list of errors:
- credits must be > 0 and a multiple of 0.25;
- grade codes must be known;
- `locked` is set only on ungraded subjects;
- semester names must be non-empty.

### 5.4 GPA
- **SGPA(semester)** = `Σ credits·points / Σ credits` over that semester's graded subjects. `nullopt` if nothing is graded.
- **CGPA** = the same formula across all semesters after **keep-highest retakes**: if a course code appears graded more than once, only its best attempt counts (ties go to the latest). If the code also appears ungraded later, that is a retake to be solved (§5.5). `nullopt` if nothing is graded. It is never the mean of SGPAs.
- Also reported: total credits attempted, credits earned (excluding F), and GPA credits.
- Display rounds to 2 decimals. Comparisons never use the rounded value.

### 5.5 Target solver
**Integer domain.**
- Credits are stored as quarter-units: `cq = credits·4`.
- Points are stored as whole numbers. The CBCS scale is already integral; hundredths aren't needed.
- The target must have at most 2 decimals and is stored as `t = target·100`.
- The target is met when `100·Σ(cq·pts) ≥ t·Σcq`, computed exactly in `int64`.

**Inputs.**
- **Fixed:** graded subjects after keep-highest. For any course that also has a remaining attempt, see the retake rule below.
- **Locked:** remaining subjects with `locked` set, at their locked grade.
- **Free:** remaining subjects without a lock. These are the solver's variables, and each can take any of the 8 grades.

**Retakes (keep-highest).** A remaining subject whose code already has a graded attempt counts its credits once. Its effective points are `max(existing, chosen)`. Its old attempt is removed from the fixed totals. If no remaining subject repeats a graded code, this reduces to plain summation.

**Outputs** (`SolverResult`):
- `min_cgpa` / `max_cgpa`: every free subject at F (respecting the retake floor), or every free subject at O.
- `required_average`: the effective points per free credit needed, `(target·C_total − P_fixed_and_locked) / C_free`. `nullopt` if there are no free credits.
- `verdict`, checked in this order:
  - `AlreadyMet` if `min_cgpa ≥ target`. This was kept from the source spec, at the cost of one extra enum value.
  - `Impossible` if `max_cgpa < target`. This includes the case where nothing is free and the current CGPA is below target.
  - `Stretch` if `required_average ≥ 9.0` (90% of max).
  - `Achievable` otherwise.
- `suggested`: a grade per free subject. It is empty for `Impossible`. For `AlreadyMet`, every free subject gets F (the honest minimum).
- `projected_cgpa`: the CGPA if the suggested grades come true.

**DP.**
- Free subjects are processed in input order.
- The state is the total effective `cq·pts` reached so far. Each state keeps one best partial assignment.
- The goal is the smallest total ≥ the required total, i.e. the least overshoot.
- Ties at the same total go first to the smallest spread (max − min) of effective points, so grades are most even.
- After that, ties go to the lexicographically smallest list of grade points in input order. This keeps the result deterministic.
- For a retake, when several chosen grades give the same effective points, the lowest one is suggested.

**Tests must show:**
- each verdict;
- locks are respected;
- zero free credits;
- the 8.50 boundary;
- retake floor;
- fractional credits;
- the DP equals brute force on random cases with ≤ 6 subjects;
- an even-grades tie-break example.

### 5.6 CLI
```
cgpa report <transcript.json>                # per-semester SGPA, CGPA, credits
cgpa predict <transcript.json> --target 8.5  # verdict, required avg, min/max, suggested grades
cgpa new <out.json>                          # interactive: prompt for semesters/subjects, save JSON
```
- `--json` on `report` and `predict` prints machine-readable output.
- `predict --lock CODE=GRADE` (repeatable) adds locks on top of any in the file.
- `cgpa new` asks for:
  - semester names;
  - for each subject: code, title, credits and grade, where a blank grade means remaining.
  - It re-prompts on invalid input, then writes the file. You can then run `report`/`predict` on it.
- Exit codes:
  - 0: ok
  - 1: usage
  - 2: validation or JSON error, with all problems listed

### 5.7 JSON format
```json
{ "semesters": [ { "name": "Sem 1", "subjects": [
    { "code": "MA101", "title": "Calculus", "credits": 4, "grade": "A" },
    { "code": "CS201", "title": "DSA", "credits": 3.5 },
    { "code": "PH102", "title": "Physics Lab", "credits": 1.5, "locked": "A+" } ] } ] }
```
- Unknown keys are ignored.
- Wrong types or a malformed file give a clear error naming the path (e.g. `semesters[1].subjects[0].credits`).
- `examples/sample_transcript.json` has 4 semesters with unequal credits, fractional credits, an F later retaken, and 3 remaining subjects. Its expected numbers are hand-computed in a test, to `1e-4`.

### 5.8 Tests and CI
- GoogleTest. Unit tests cover scale, gpa, solver and json_io.
- A CLI smoke test runs the built `cgpa` on the sample file and checks exit codes and key output.
- Written test-first, one commit per green step.
- CI is one GitHub Actions job on `windows-latest`, matching the owner's MSVC toolchain. It configures, builds and runs `ctest`. This is my call; it keeps a green check on the PR without the dropped multi-OS matrix.
- `.gitignore` covers: `build/`, `out/`, `.vs/`, `CMakeUserPresets.json`.

## 6. Left to the builder
- Helper and file names inside the modules.
- Output table formatting.
- clang-format style (LLVM base, 4-space indent, 100 columns).
- The exact sample values, as long as they cover the cases in §5.7.

## 7. Delivery
Branch `feat/cgpa-planner`, then a draft PR to `main` with test output and known limitations in the body. Merge only on the owner's explicit yes.
