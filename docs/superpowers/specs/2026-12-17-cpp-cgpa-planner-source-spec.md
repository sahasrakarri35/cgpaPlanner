---
name: cpp-cgpa-planner
description: Use when building or extending a portfolio-grade C++20 desktop application that combines a credit-weighted CGPA/SGPA calculator, an overall-subject grade prediction and discrete target-GPA solver, and a course-linked academic to-do list, or when such work must be delivered to a user's GitHub repository (CMake, vcpkg, SQLite3, Dear ImGui, ImPlot, CLI11, GoogleTest, Google Benchmark).
---

# C++ Academic CGPA & Task Planner

## Overview

Connect to the user's GitHub, work on an isolated branch, build a modern, local-first C++20 desktop and CLI application that fuses **semesters + credit-weighted subjects + discrete grade prediction + coursework to-do tasks**, prove it with unit, integration, and benchmark suites, and merge only after everything passes and the user approves.

**Core principle:** SQLite holds raw academic records, pure C++20 domain functions compute GPA, grade allocations, and task priority scores, and the Dear ImGui / CLI layer only renders state and dispatches commands. No GPA or prediction math ever lives in UI or database code, and no ungraded or in-progress subject is ever silently treated as `0.0`.

Run the phases in order. Each phase has an exit gate; do not start the next phase until the gate is true.

| Phase | Work | Exit gate |
|---|---|---|
| 0 | GitHub authentication | `gh auth status` succeeds |
| 1 | Repository and branch | On a new branch, clean tree, user confirmed the repo |
| 2 | Scales, dependencies, and storage | Grading configs validated, vcpkg manifest pinned, licenses verified |
| 3 | Scaffold | Empty `cgpa_core`, GUI window, and one GoogleTest build and run |
| 4 | Implement, test first | Every domain module has tests written before its code |
| 5 | Verify | All gates in "Definition of done" pass |
| 6 | PR and merge | CI green and user explicitly says merge |

## Phase 0: Authenticate GitHub

1. Check for an existing login first:
   ```bash
   gh auth status
   ```
2. If `gh` is missing, install it (`brew install gh`, `winget install GitHub.cli`, or the distro package).
3. If not logged in, have the **user** run this and finish the browser prompt themselves:
   ```bash
   gh auth login --hostname github.com --git-protocol https --web
   ```
4. Wire git to that login and confirm the account:
   ```bash
   gh auth setup-git
   ```
   ```bash
   gh api user --jq .login
   ```
5. Show the username and ask: "Is this the account you want to use?"

Never ask the user to paste a token or password into chat. Never put a token in a remote URL, a file, or a commit. If the push needs the `workflow` scope (CI files), the user runs `gh auth refresh -s workflow`.

## Phase 1: Repository and branch

**Always ask which repository.** Never infer it from the current directory.

```bash
gh repo list --limit 50 --json nameWithOwner,visibility,updatedAt
```

Ask: (a) which repo, or create a new one, and if new, public or private; (b) which folder the project goes in; (c) if code exists, is it a base to build on or unrelated.

Then inspect before touching anything:

```bash
gh repo clone OWNER/REPO work && cd work
```
```bash
git status && git branch -a && gh pr list
```

Pick the path by what is there:

| Situation | Action |
|---|---|
| Empty repo | Create a minimal initial commit on the default branch, then `git switch -c feat/cgpa-planner` |
| Code on default branch | `git switch -c feat/cgpa-planner origin/<default>` |
| Wanted code is on another branch | `git switch -c feat/cgpa-planner origin/<their-branch>`, then `git rebase origin/<default>`. Only the new branch moves |
| Only some commits are wanted | Branch from `origin/<default>`, then `git cherry-pick -x <sha>...` |
| Only some files are wanted | Branch from `origin/<default>`, then `git restore --source=origin/<their-branch> -- <paths>` |
| Branch name already exists | Ask. Do not reuse or overwrite it |
| Uncommitted local changes | Stop and ask. Use a separate worktree; do not stash or reset their work |

Detect the default branch, do not assume `main`:

```bash
gh repo view --json defaultBranchRef --jq .defaultBranchRef.name
```

Rules:
- Never commit to, rebase, or force-push the default branch or someone else's branch.
- On a rebase conflict, show the conflicting files. If the right resolution is not obvious, ask. `git rebase --abort` is always available.
- Re-run the full test suite after every rebase.
- Merging happens only in Phase 6.

## Phase 2: Grading scales, dependencies, and storage

The application runs **100% locally with zero API keys or cloud dependencies.** All user data lives in a local SQLite database with portable JSON and CSV import/export.

| Role | Default choice | Why | Typical license (verify) |
|---|---|---|---|
| Desktop GUI | `Dear ImGui` (`imgui[glfw-binding,opengl3-binding]`) | Lightweight, fast vcpkg builds, crisp dark-mode dashboard | MIT |
| Charts & plots | `ImPlot` | Real-time SGPA/CGPA trend lines and credit-sensitivity bar charts | MIT |
| Windowing / GL | `GLFW3` + OpenGL 3.3 | Cross-platform desktop windowing (Windows, macOS, Linux) | Zlib |
| Headless CLI | `CLI11` | Scriptable subcommands (`cgpa add`, `cgpa predict`, `cgpa todo`) + headless verification | BSD-3-Clause |
| Persistence | `SQLite3` (custom RAII wrapper) | Zero-config ACID storage, foreign keys, versioned migrations | Public Domain |
| Config & scales | `yaml-cpp` | Human-editable `config/scales.yaml` | MIT |
| Import / export | `nlohmann/json` | Portable transcript backups and sample datasets | MIT |
| Logging | `spdlog` | Structured diagnostics, zero overhead when disabled | MIT |
| Testing & perf | `GoogleTest` / `GoogleMock` + `Google Benchmark` | Headless unit/integration tests + solver latency profiling | BSD-3-Clause / Apache-2.0 |

Confirm academic rules in `config/scales.yaml` before writing domain code:
- **Built-in scales:** 10.0 CBCS (`O=10, A+=9, A=8, B+=7, B=6, C=5, P=4, F=0`), 4.0 US (`A=4.0, A-=3.7, ..., F=0.0`), and custom user-defined scales.
- **Credit precision:** Support fractional credits (`1.5`, `3.0`, `4.5`) with strict validation (`credits > 0`) and integer-scaled quarter-credit units inside the discrete solver to prevent floating-point drift.
- **Non-GPA grades:** `P`, `NP`, `W`, `I`, `AU` explicitly set `counts_toward_gpa = false`.
- **Retake policies:** `ReplaceHighest` (default), `ReplaceLatest`, `AverageAll`.
- **Database migrations:** Version the SQLite schema with `PRAGMA user_version` and forward-only SQL migrations in `src/storage/migrations/`. Add `*.db` and `*.sqlite*` to `.gitignore`.

## Phase 3: Architecture

### System view

```
 Dear ImGui + ImPlot Desktop UI   |   CLI11 Headless Subcommands
                 \                |                /
                  +---------------+---------------+
                                  |
  [1] App Service     orchestrates use cases, transactions, undo/redo stack
          |
  [2] Validation      strict domain checks: credits > 0, valid scale codes
          |
  [3] Storage         IRepository (RAII SQLite3 + in-memory fake), JSON/CSV I/O
          |
  [4] Grading         pure functions: scale lookup, retake deduplication
          |
  [5] GPA Engine      pure functions: per-semester SGPA, credit-weighted overall CGPA
          |
  [6] Predictor       pure functions: what-if projection, min/max bounds,
          |           discrete credit-weighted target solver (DP / branch-and-bound),
          |           per-subject credit sensitivity ranking
  [7] Task Engine     pure functions: course-linked to-do list, urgency + credit leverage
                      priority scoring, overdue detection via injected IClock
```

### Separation and determinism

- Stages 4 through 7 compile into a standalone static library (`cgpa_core`) with **zero** OpenGL, GLFW, ImGui, SQLite, filesystem, or wall-clock dependencies. Every unit test and benchmark links only against `cgpa_core` and runs headless in CI.
- Time is injected through `IClock` (`std::int64_t now_epoch_ms() const`) so overdue checks and deadline urgency are 100% deterministic and tests never sleep.
- Never compute overall CGPA as the unweighted mean of semester SGPAs. Always compute $\frac{\sum (c_i \cdot g_i)}{\sum c_i}$ across all resolved GPA-eligible subjects.
- Strict RAII throughout: no owning raw pointers, no manual `new`/`delete`, and move-only RAII wrappers around `sqlite3*`, `sqlite3_stmt*`, and `GLFWwindow*`.

### Project layout

```
CMakeLists.txt  CMakePresets.json  vcpkg.json
.clang-format  .clang-tidy
config/scales.yaml                  # built-in grading scales & solver thresholds
examples/sample_transcript.json     # 4-semester demo dataset for reviewers
include/cgpa/{core,grading,gpa,predictor,tasks,storage,app,ui}/
src/{same modules}/
apps/cgpa_desktop/main.cpp          # Dear ImGui + ImPlot desktop application
apps/cgpa_cli/main.cpp              # headless CLI11 entry point
tests/{unit,integration,replay,fixtures}/
bench/solver_bench.cpp              # Google Benchmark for target solver scaling
.github/workflows/ci.yml
```

### Stack

C++20, CMake >= 3.25 + Ninja, vcpkg manifest mode, SQLite3, `yaml-cpp`, `nlohmann/json`, `CLI11`, `Dear ImGui` (GLFW + OpenGL3 backends), `ImPlot`, `spdlog`, `GoogleTest`/`GoogleMock`, `Google Benchmark`.

### Key interfaces

```cpp
namespace cgpa {

class IClock {
public:
    virtual ~IClock() = default;
    [[nodiscard]] virtual std::int64_t now_epoch_ms() const = 0;
};

struct GradeEntry {
    std::string code;
    std::optional<double> points;   // nullopt for P, W, I, AU
    bool counts_toward_gpa{true};
    bool counts_toward_earned_credits{true};
};

struct GradeScale {
    std::string id;
    double max_points{10.0};
    std::vector<GradeEntry> entries;
};

enum class SubjectStatus { Completed, InProgress, Planned };
enum class RetakePolicy { ReplaceHighest, ReplaceLatest, AverageAll };
enum class Feasibility { AlreadyMet, Achievable, Stretch, Impossible };

struct Subject {
    std::string id;
    std::string course_code;
    std::string title;
    std::string semester_id;
    double credits{0.0};
    SubjectStatus status{SubjectStatus::InProgress};
    std::optional<std::string> grade_code;           // nullopt = ungraded, distinct from F
    std::optional<std::string> predicted_grade_code;
};

struct TaskItem {
    std::string id;
    std::string title;
    std::optional<std::string> subject_id;
    std::optional<double> assessment_weight_pct;     // e.g. 25.0 for a 25% midterm
    std::optional<std::int64_t> due_epoch_ms;
    int manual_priority{1};                          // 0=low, 1=medium, 2=high
    bool completed{false};
};

struct PredictionAudit {
    double completed_points{0.0};
    double completed_credits{0.0};
    double remaining_credits{0.0};
    double required_remaining_points{0.0};
    std::optional<double> required_average_gpa;
    double min_achievable_cgpa{0.0};
    double max_achievable_cgpa{0.0};
};

struct PredictionResult {
    Feasibility feasibility{Feasibility::Impossible};
    std::unordered_map<std::string, std::string> suggested_grades;  // subject_id -> grade_code
    double projected_cgpa{0.0};
    PredictionAudit audit;
};

// Pure. nullopt means "no GPA-eligible credits yet", distinct from 0.0.
[[nodiscard]] std::optional<double> calculate_cgpa(
    std::span<const Subject> subjects,
    const GradeScale& scale,
    RetakePolicy policy);

// Pure. Solves minimum-overshoot discrete grade assignment weighted by subject credits.
[[nodiscard]] PredictionResult predict_target_cgpa(
    std::span<const Subject> subjects,
    double target_cgpa,
    const GradeScale& scale,
    RetakePolicy policy,
    const std::unordered_map<std::string, std::string>& locked_grades = {});

}  // namespace cgpa
```

### Metrics and formulas catalogue

| Group | Metric | Computation | Edge / Display rule |
|---|---|---|---|
| Core GPA | Semester GPA (SGPA) | $\frac{\sum (c_i \cdot g_i)}{\sum c_i}$ for GPA-eligible completed subjects in semester | `std::nullopt` if denominator is `0` |
| Core GPA | Overall CGPA | $\frac{\sum (c_i \cdot g_i)}{\sum c_i}$ across all resolved GPA-eligible subjects | Never average SGPAs |
| Credits | Attempted / Earned / GPA credits | Separate counters from `GradeEntry` flags | `F` counts in GPA, not earned; `P` counts in earned, not GPA |
| Prediction | Projected CGPA (What-If) | Completed subjects + `predicted_grade_code` on in-progress/planned subjects | Skips subjects where `predicted_grade_code == nullopt` |
| Prediction | Min / Max Achievable CGPA | Fill unlocked remaining credits with `0.0` (min) or `scale.max_points` (max) | Always computed and shown as gauge/range |
| Prediction | Required Average GPA | $\frac{\text{target} \cdot (C_{\text{done}} + C_{\text{rem}}) - P_{\text{done}}}{C_{\text{rem}}}$ | `Impossible` if `> scale.max_points` |
| Prediction | Discrete Target Solver | Minimize $\sum c_i g_i \ge P_{\text{req}}$ over discrete scale grades (DP / branch-and-bound) | Respects locked subjects; prefers balanced grades on ties |
| Prediction | Credit Sensitivity (Leverage) | $\Delta\text{CGPA} = \frac{c_i \cdot \Delta g_i}{C_{\text{total}}}$ per subject | Rendered as ranked ImPlot bar chart |
| To-Do | Academic Impact Score | Urgency decay from `(due_epoch_ms - now_ms)` $\times$ subject credit share $\times$ assessment weight | Unlinked tasks fall back to due date + `manual_priority` |
| To-Do | Overdue & Workload | Count of incomplete tasks where `due_epoch_ms < clock.now_epoch_ms()` | Filterable by semester, subject, completion, and window |

### Fusion, solver, and UI panels

- **Completed vs. Predicted isolation:** Official CGPA uses only `SubjectStatus::Completed` with valid GPA-eligible grades. What-if and target solvers fuse completed records with `InProgress` and `Planned` subjects without mutating persisted grades.
- **Locked vs. Unlocked constraints:** Users can lock predicted grades on specific subjects (e.g., locking `MATH201` (4 cr) to `B`). The solver deducts locked credits and points before optimizing the remaining unlocked subjects.
- **Infeasible targets:** If `required_average_gpa > scale.max_points` (or `remaining_credits == 0` and current CGPA < target), return `Feasibility::Impossible` with exact `max_achievable_cgpa`. Never silently clamp or fabricate a passing plan.
- **Stretch warning:** If achievable, but `required_average_gpa >= 0.90 * scale.max_points` (configurable), return `Feasibility::Stretch`.
- **Retake deduplication:** Repeated `course_code` entries across semesters are resolved strictly by `RetakePolicy` before any GPA or solver summation.
- **To-Do <-> Subject integrity:** Foreign keys in SQLite enforce valid `subject_id` links (`ON DELETE SET NULL`). The dashboard highlights high-leverage tasks attached to high-credit subjects or subjects sitting below their target-predicted grade.
- **Desktop dashboard layout (Dear ImGui + ImPlot):**
  1. **Overview & Charts:** Current CGPA, earned/GPA credits, ImPlot dual-line chart (per-semester SGPA vs. cumulative CGPA), and credit-sensitivity bar chart.
  2. **Semesters & Subjects:** Editable table grouped by semester with credits, status, grade dropdown, and inline validation.
  3. **What-If & Target Predictor:** Target CGPA slider bounded by `[min_achievable, max_achievable]`, per-subject lock checkboxes, discrete solver output table, and expandable `PredictionAudit` math breakdown.
  4. **Coursework To-Do Board:** Tasks sorted by Academic Impact Score or due date, filterable by subject/overdue, with quick-complete checkboxes and assessment weight badges.

## Phase 4: Implement, test first

**REQUIRED SUB-SKILL:** superpowers:test-driven-development

Build in this order, one commit per green step:

1. CMake + vcpkg + `CMakePresets.json` scaffold + one trivial passing GoogleTest + CI
2. `core`: `IClock`, domain structs, validation helpers, rounding policy
3. `grading`: YAML scale loader (`config/scales.yaml`), grade lookup, retake policy resolver
4. `gpa`: SGPA, credit-weighted overall CGPA, attempted/earned/GPA credit accounting
5. `predictor`: min/max bounds, what-if projection, discrete credit-weighted target solver, credit sensitivity ranker
6. `tasks`: task model, subject linking, impact priority scoring, overdue & filter queries
7. `storage`: `IRepository`, RAII SQLite3 wrapper, schema migrations, JSON/CSV import & export
8. `app`: application service wiring repository + pure engines + undo/redo log
9. `apps/cgpa_cli`: headless CLI11 subcommands (`init`, `semester`, `subject`, `predict`, `todo`, `export`)
10. `apps/cgpa_desktop`: Dear ImGui + GLFW + OpenGL3 + ImPlot dashboard + demo dataset loader
11. Integration tests, multi-semester replay fixtures, and `bench/solver_bench.cpp`

### Test plan

| Level | What it proves | Required cases |
|---|---|---|
| Unit: grading | Scale & retake logic holds | 10.0 and 4.0 scales, invalid grade code rejected, `ReplaceHighest`, `ReplaceLatest`, `AverageAll`, `P`/`W`/`I`/`F` flags |
| Unit: gpa | Credit math is exact | Unequal semester credits (proves CGPA != mean of SGPAs), fractional credits (`1.5`, `3.5`), empty semester (`nullopt`), all `F` (`0.0`), zero-credit audit course |
| Unit: predictor | Solver & bounds are sound | `AlreadyMet`, `Achievable`, `Stretch`, `Impossible`, locked subjects respected, zero remaining credits, floating-point boundary (`8.499999` vs `8.50`), optimality (no valid lower-overshoot assignment) |
| Unit: tasks | Priority & time logic holds | Overdue detection via `FakeClock`, linked vs unlinked tasks, credit-weighted ranking, invalid weight (`<0` or `>100`), subject deletion unlinking |
| Unit: config | Bad YAML fails loudly | Missing file, duplicate grade code, negative max points, unknown retake policy |
| Unit: storage | SQLite & I/O are safe | Schema creation & migration v1->v2, foreign-key enforcement, corrupted JSON rejected, export/import round-trip fidelity, unwritable path error |
| Integration | Layers compose cleanly | End-to-end `AppService` over `:memory:` SQLite: add semesters -> verify CGPA -> run solver -> lock grade -> add linked tasks -> undo -> export JSON |
| Replay | Real transcript matches math | 4-semester fixture (`examples/sample_transcript.json`) verified against hand-computed reference values to `1e-4` |
| Performance | Solver stays interactive | `solver_bench` across 5, 15, 30 remaining subjects (< 5 ms p95 so ImGui stays locked at 60+ FPS during slider drags) |

Unit tests never open a window, touch disk, or call `std::chrono::system_clock::now()`. Example of the expected style:

```cpp
TEST(TargetPredictor, FlagsImpossibleWhenRequiredAverageExceedsScaleMax) {
    const auto scale = test_fixtures::cbcs_10_scale();
    const std::vector<Subject> subjects{
        {.id = "s1", .course_code = "CS101", .title = "Intro", .semester_id = "sem1",
         .credits = 20.0, .status = SubjectStatus::Completed, .grade_code = "B"},  // 6.0 * 20 = 120
        {.id = "s2", .course_code = "CS201", .title = "DSA", .semester_id = "sem2",
         .credits = 4.0, .status = SubjectStatus::InProgress},
    };

    const auto result = predict_target_cgpa(
        subjects, /*target_cgpa=*/8.5, scale, RetakePolicy::ReplaceHighest);

    EXPECT_EQ(result.feasibility, Feasibility::Impossible);
    EXPECT_NEAR(result.audit.max_achievable_cgpa, 160.0 / 24.0, 1e-4);
    ASSERT_TRUE(result.audit.required_average_gpa.has_value());
    EXPECT_GT(*result.audit.required_average_gpa, scale.max_points);
}
```

## Phase 5: Verify

```bash
cmake --preset dev && cmake --build --preset dev && ctest --preset dev --output-on-failure
```

Definition of done. Every line is checked by running something and reading the output:

- [ ] Clean build with `-Wall -Wextra -Wpedantic -Werror` (and `/W4 /WX` on MSVC)
- [ ] All unit, integration, and replay tests pass headless; line coverage >= 90% for `grading`, `gpa`, `predictor`, `tasks`, >= 80% overall
- [ ] ASan + UBSan preset runs clean on `cgpa_core` and `storage` tests with zero leaks or undefined behavior
- [ ] `clang-format --dry-run -Werror` and `clang-tidy` pass clean
- [ ] CI green on Ubuntu and macOS (and Windows if targeting MSVC)
- [ ] `solver_bench` runs and latency numbers are recorded (< 5 ms p95 for typical course loads)
- [ ] Live desktop run performed with the user (ImGui window launches cleanly, ImPlot charts update live as target slider moves, restart persistence verified on SQLite)
- [ ] `git status` shows no `.db`, `.sqlite`, `build/`, `.env`, or temp exports staged
- [ ] Portfolio-ready README with architecture diagram, desktop dashboard screenshot/GIF, build instructions, prediction math explanation, benchmark table, and known limitations

Report failures and unrun checks as such. Passing headless unit tests is not proof that the Dear ImGui layout and live slider interactions feel right on screen.

## Phase 6: PR and merge

1. Rebase the feature branch on the current default branch and re-run Phase 5.
2. Push the branch and open a **draft** PR:
   ```bash
   git push -u origin HEAD
   ```
   ```bash
   gh pr create --draft --fill
   ```
3. Put test output, coverage, sanitizer status, solver benchmark numbers, dependency licenses, and known limitations in the PR body.
4. Wait for CI. Fix failures on the branch.
5. Ask the user: "All checks pass. Do you want me to merge this PR?"
6. Merge only on a clear yes, using the repo's configured merge method. Never bypass branch protection.

If you must update an already-pushed feature branch after a rebase, use `--force-with-lease`, on that branch only.

## Common mistakes

| Mistake | Fix |
|---|---|
| Averaging semester SGPAs to get CGPA | Always sum `credits * points` across all eligible subjects and divide by total eligible credits |
| Treating an ungraded subject as `0.0` | Store `std::optional<std::string>` and exclude `nullopt` from official CGPA |
| Counting Pass/Fail or Withdrawn credits in GPA denominator | Separate `counts_toward_gpa` and `counts_toward_earned_credits` per scale entry |
| Double-counting retaken courses | Deduplicate by `course_code` via `RetakePolicy` before summing |
| Hiding infeasible targets by clamping grades | Return `Feasibility::Impossible` and expose `max_achievable_cgpa` |
| Running heavy solver recomputation on every ImGui frame | Cache `PredictionResult` and recompute only when inputs or slider values change |
| Putting SQLite or ImGui calls inside `cgpa_core` | Keep `cgpa_core` pure C++20 so tests and CI run completely headless |
| Raw `sqlite3*` / `sqlite3_stmt*` / `GLFWwindow*` leaks | Wrap handles in move-only RAII classes and verify with ASan |
| Committing local `.db` files | Gitignore `*.db` and ship `examples/sample_transcript.json` instead |
| Rebasing the user's original branch | Create the new branch first, rebase that |