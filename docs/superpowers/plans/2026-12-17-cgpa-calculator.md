# CGPA Calculator & Target Solver Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** A C++20 CLI (`cgpa`) that computes CBCS SGPA/CGPA from a JSON transcript, and solves for the most even, least-overshoot discrete grades needed to reach a target CGPA.

**Architecture:** `cgpa_core` is a pure static library with no I/O and no third-party deps (scale, model and validation, GPA, solver). `cgpa_io` handles JSON load/save with nlohmann-json. `cgpa_cli` is a library exposing `run_cli(...)` (CLI11), so tests drive the CLI in-process. `apps/cgpa/main.cpp` is a 3-line shim around it. The solver works entirely in integers: quarter-credits × grade points.

**Tech Stack:** C++20, CMake ≥ 3.25, Ninja, vcpkg manifest mode, nlohmann-json, CLI11, GoogleTest, MSVC (VS 18 Build Tools).

**Spec:** `docs/superpowers/specs/2026-12-17-cgpa-calculator-design.md`

## Global Constraints

- C++20; CMake ≥ 3.25; vcpkg manifest mode with `builtin-baseline` = `8b4495a24d1c45b37f62bd381cd7c658810c8bc6` (the commit of `C:\dev\vcpkg`).
- Dependencies: `nlohmann-json`, `cli11`, `gtest`. Nothing else.
- `cgpa_core` links only the standard library.
- Warnings as errors on our targets only: `/W4 /WX /permissive-` (MSVC), `-Wall -Wextra -Wpedantic -Werror` (others).
- Scale: O=10, A+=9, A=8, B+=7, B=6, C=5, P=4, F=0. All count in GPA. F earns no credit. Grade codes are case-insensitive and trimmed.
- Credits must be > 0 and a multiple of 0.25. Course codes compare case-insensitively after trimming.
- CGPA is never the mean of SGPAs. An ungraded subject is "remaining", never 0. Retakes keep the highest grade (ties go to the latest).
- The solver's feasibility math is exact `int64`. The target must be in [0, 10] with at most 2 decimals. Stretch means a required average ≥ 9.0.
- Exit codes: 0 ok, 1 usage, 2 validation/JSON error, listing all problems.
- Build from a VS Developer shell: `cmake --preset dev && cmake --build --preset dev && ctest --preset dev --output-on-failure`.
- Every commit message ends with `Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>`.

## Review Focus

1. **Empty transcript, or one with no subjects:** `report` prints "CGPA: n/a" and `predict` exits 2 with "transcript has no subjects". There must be no divide-by-zero. Test in Task 2 (validate), Task 4 (solver error) and Task 7 (CLI).
2. **Bad `--target`** (`10.5`, `-1`, `8.555`, `abc`): exits 2 with "target must be between 0 and 10 with at most 2 decimals". Test in Task 4.
3. **`--lock` on a code that isn't a remaining subject, or with an unknown grade:** exits 2 naming the code. Test in Task 4.
4. **Non-quarter, zero or negative credits** (`3.3`, `0`, `-1`) in JSON or interactive input: rejected with the field path, or a re-prompt. Test in Tasks 2 and 8.
5. **Messy codes** (`" a+ "`, `cs201` vs `CS201`): accepted and treated as the same grade or course. Test in Tasks 1 and 3.

---

### Task 1: Scaffold + grading scale

**Files:**
- Create: `CMakeLists.txt`, `CMakePresets.json`, `vcpkg.json`, `.gitignore`, `.clang-format`
- Create: `include/cgpa/scale.hpp`, `src/scale.cpp`
- Test: `tests/scale_test.cpp`

**Interfaces:**
- Produces:
```cpp
namespace cgpa {
struct Grade { std::string_view code; int points; };
inline constexpr int kMaxPoints = 10;
std::span<const Grade> grades_ascending();                     // F,P,C,B,B+,A,A+,O
std::optional<int> grade_points(std::string_view code);        // trims, case-insensitive
std::optional<std::string_view> canonical_grade(std::string_view code); // " a+ " -> "A+"
std::string_view grade_for_points(int points);                 // exact match; precondition: valid
}
```

- [ ] **Step 1: Write the build files**
  - `vcpkg.json`: name `cgpa-planner`, deps `nlohmann-json`, `cli11`, `gtest`, plus the baseline above.
  - `CMakePresets.json`: configure preset `dev` (generator Ninja, `binaryDir` `${sourceDir}/build/dev`, `toolchainFile` `$env{VCPKG_ROOT}/scripts/buildsystems/vcpkg.cmake`, `CMAKE_BUILD_TYPE` Debug), with build and test presets also named `dev`.
  - Root `CMakeLists.txt`: `project(cgpa_planner CXX)`, C++20 required, a `cgpa_warnings` INTERFACE target carrying the warning flags, `cgpa_core` STATIC from `src/scale.cpp` (more sources are added in later tasks), `enable_testing()`, and `cgpa_tests` linking `GTest::gtest_main` with `gtest_discover_tests`.
  - `.gitignore`: `build/`, `out/`, `.vs/`, `CMakeUserPresets.json`.
  - `.clang-format`: LLVM base, `IndentWidth: 4`, `ColumnLimit: 100`.

- [ ] **Step 2: Write the failing tests** in `tests/scale_test.cpp`
```cpp
TEST(Scale, PointsForEveryCode) {
    EXPECT_EQ(grade_points("O"), 10); EXPECT_EQ(grade_points("A+"), 9); EXPECT_EQ(grade_points("A"), 8);
    EXPECT_EQ(grade_points("B+"), 7); EXPECT_EQ(grade_points("B"), 6); EXPECT_EQ(grade_points("C"), 5);
    EXPECT_EQ(grade_points("P"), 4); EXPECT_EQ(grade_points("F"), 0);
}
TEST(Scale, CaseInsensitiveAndTrimmed) {
    EXPECT_EQ(grade_points(" a+ "), 9); EXPECT_EQ(canonical_grade(" a+ "), "A+"); EXPECT_EQ(grade_points("o"), 10);
}
TEST(Scale, UnknownCodeRejected) {
    EXPECT_FALSE(grade_points("A-")); EXPECT_FALSE(grade_points("")); EXPECT_FALSE(grade_points("AB"));
}
TEST(Scale, AscendingOrder) {
    auto g = grades_ascending(); ASSERT_EQ(g.size(), 8u);
    EXPECT_EQ(g.front().code, "F"); EXPECT_EQ(g.back().code, "O");
    for (size_t i = 1; i < g.size(); ++i) EXPECT_LT(g[i-1].points, g[i].points);
}
TEST(Scale, GradeForPoints) { EXPECT_EQ(grade_for_points(7), "B+"); EXPECT_EQ(grade_for_points(0), "F"); }
```

- [ ] **Step 3: Configure and build; verify the tests fail**
  - Run: `cmake --preset dev && cmake --build --preset dev`
  - Expected: a link or compile error, because the scale functions are undefined.

- [ ] **Step 4: Implement `src/scale.cpp`**
  - Use a static `std::array<Grade, 8>`.
  - Trim ASCII whitespace and uppercase before comparing.

- [ ] **Step 5: Run the tests**
  - Run: `cmake --build --preset dev && ctest --preset dev --output-on-failure`
  - Expected: all `Scale.*` tests pass.

- [ ] **Step 6: Commit**
  - Run: `git add CMakeLists.txt CMakePresets.json vcpkg.json .gitignore .clang-format include src tests`
  - Then: `git commit -m "build: scaffold CMake/vcpkg; add CBCS grading scale"`

### Task 2: Model + validation

**Files:**
- Create: `include/cgpa/model.hpp`, `src/model.cpp`
- Test: `tests/model_test.cpp`

**Interfaces:**
- Consumes: `grade_points`.
- Produces:
```cpp
namespace cgpa {
struct Subject {
    std::string code; std::string title; double credits{0.0};
    std::optional<std::string> grade;   // nullopt = remaining
    std::optional<std::string> locked;  // only when grade is nullopt
};
struct Semester { std::string name; std::vector<Subject> subjects; };
struct Transcript { std::vector<Semester> semesters; };
std::optional<std::int64_t> quarter_credits(double credits);   // 4.0 -> 16; 3.3 -> nullopt; <=0 -> nullopt
std::string normalize_course_code(std::string_view code);      // trim + uppercase
std::vector<std::string> validate(const Transcript& t);        // empty = valid
}
```

- [ ] **Step 1: Write the failing tests**
  - `QuarterCredits.Accepts`: `quarter_credits(1.5) == 6`, `quarter_credits(4) == 16`, `quarter_credits(0.25) == 1`.
  - `QuarterCredits.Rejects`: returns nullopt for `3.3`, `0`, `-1`, `0.1`.
    - Implementation: `llround(c*4)`, and accept only when `|c*4 - q| < 1e-9` and `q > 0`.
  - `Validate.ValidTranscriptHasNoErrors`: one semester `"Sem 1"` with `{MA101, Calculus, 4, "A"}` and `{CS201, DSA, 3.5, nullopt, "A+"}` gives an empty result.
  - `Validate.ReportsEveryProblemWithPath`: each bad field gives its own error.
    - Input: a semester with name `""`, plus subjects with `credits 3.3`, `grade "Z"`, and `grade "A"` together with `locked "O"`.
    - Expect 4 errors, containing `semesters[0].name`, `semesters[0].subjects[0].credits`, `semesters[0].subjects[1].grade` and `semesters[0].subjects[2].locked`.
  - `Validate.EmptyCourseCodeRejected`: the error contains `.code`.
  - `Validate.TwoRemainingAttemptsOfSameCourseRejected`: `cs301` ungraded in Sem 3 and `CS301` ungraded in Sem 4 give an error containing `CS301` and `more than one remaining attempt`.
  - `Validate.NoSubjectsRejected`: `Transcript{}`, and a transcript whose only semester has no subjects, each give exactly one error: `transcript has no subjects`.

- [ ] **Step 2: Build and run; verify the tests fail**
  - Run: `cmake --build --preset dev`
  - Expected: compile error, because `model.hpp` doesn't exist yet.

- [ ] **Step 3: Implement `src/model.cpp`**
  - Add it to `cgpa_core`.
  - Error message format: `<path>: <reason>`.

- [ ] **Step 4: Run the tests**
  - Run: `cmake --build --preset dev && ctest --preset dev --output-on-failure`
  - Expected: everything passes.

- [ ] **Step 5: Commit**
  - Run: `git add include/cgpa/model.hpp src/model.cpp tests/model_test.cpp CMakeLists.txt`
  - Then: `git commit -m "core: transcript model and validation"`

### Task 3: GPA engine

**Files:**
- Create: `include/cgpa/gpa.hpp`, `src/gpa.cpp`
- Test: `tests/gpa_test.cpp`

**Interfaces:**
- Consumes: `Transcript`, `quarter_credits`, `grade_points`, `normalize_course_code`.
- Produces (all functions assume `validate(t)` is empty):
```cpp
namespace cgpa {
struct CreditSummary { double attempted{0}; double earned{0}; double gpa_credits{0}; };
std::optional<double> sgpa(const Semester& s);     // graded subjects only; nullopt if none
std::optional<double> cgpa(const Transcript& t);   // keep-highest across semesters; nullopt if none graded
CreditSummary credit_summary(const Transcript& t);
std::string format_gpa(std::optional<double> v);   // "7.25", or "n/a"; half-up to 2 dp
}
```
- Definitions:
  - `attempted`: the sum of the credits of every graded attempt.
  - Retake resolution: one best attempt per normalized code (highest points, ties go to the later semester or later position).
  - `gpa_credits`: the sum of the credits of the resolved attempts.
  - `earned`: the resolved attempts whose points are > 0.
  - Do the sums in integers (`cq·pts`), then divide.

- [ ] **Step 1: Write the failing tests**
  - `Gpa.CgpaIsCreditWeightedNotMeanOfSgpa`:
    - Sem A: `{X1, 1cr, O}`, giving SGPA 10.
    - Sem B: `{Y1, 4cr, C}`, giving SGPA 5.
    - Expect `cgpa == 30.0/5.0` (6.0), not 7.5.
  - `Gpa.FractionalCredits`: `{A1, 1.5, O}` and `{A2, 3.5, B}` give `(15+21)/5 = 7.2`.
  - `Gpa.UngradedExcludedNotZero`: `{A1, 4, A}` plus ungraded `{A2, 4}` give SGPA 8.0 and CGPA 8.0.
  - `Gpa.EmptySemesterIsNullopt`: `sgpa(Semester{"S", {}})` is false, and so is `sgpa` of a semester with only ungraded subjects.
  - `Gpa.AllFailIsZero`: two F subjects give `cgpa == 0.0` (has a value, not nullopt).
  - `Gpa.RetakeKeepsHighest`: Sem 1 `{HS101, 1.5, F}` and Sem 2 `{hs101 , 1.5, B}` (messy code).
    - CGPA 6.0, attempted 3.0, gpa_credits 1.5, earned 1.5.
  - `Gpa.RetakeLowerSecondAttemptIgnored`: B then C on the same code gives CGPA 6.0.
  - `Gpa.FormatGpa`:
    - `format_gpa(7.246575)` gives `"7.25"`, `format_gpa(6.730769)` gives `"6.73"` and `format_gpa(nullopt)` gives `"n/a"`.
    - Half-up: `format_gpa(7.125)` gives `"7.13"`. Implementation: `floor(v*100 + 0.5 + 1e-9)/100`.

- [ ] **Step 2: Build and run; verify the tests fail**
  - Expected: compile error.

- [ ] **Step 3: Implement `src/gpa.cpp`**
  - Add it to `cgpa_core`.

- [ ] **Step 4: Run the tests**
  - Expected: everything passes.

- [ ] **Step 5: Commit**
  - Run: `git commit -m "core: SGPA, credit-weighted CGPA, keep-highest retakes"` on the 3 files and `CMakeLists.txt`.

### Task 4: Solver — bounds, verdict, required average, errors

**Files:**
- Create: `include/cgpa/solver.hpp`, `src/solver.cpp`
- Test: `tests/solver_test.cpp`, `tests/fixtures.hpp`

**Interfaces:**
- Consumes: Tasks 1–3.
- Produces:
```cpp
namespace cgpa {
enum class Verdict { AlreadyMet, Achievable, Stretch, Impossible };
std::string_view to_string(Verdict v);   // "Already met", "Achievable", "Stretch", "Impossible"
struct Suggestion { std::string course_code; std::string grade; };   // canonical code + canonical grade
struct SolverResult {
    Verdict verdict{Verdict::Impossible};
    double min_cgpa{0}; double max_cgpa{0};
    std::optional<double> required_average;   // nullopt when no free credits
    std::vector<Suggestion> suggested;        // free subjects in input order; empty for Impossible
    std::optional<double> projected_cgpa;     // nullopt for Impossible
};
struct SolverError { std::vector<std::string> messages; };
// extra_locks: course code (any case) -> grade code; overrides/adds to Subject::locked
std::variant<SolverResult, SolverError> solve_target(
    const Transcript& t, double target,
    const std::map<std::string, std::string>& extra_locks = {});
}
```
- `tests/fixtures.hpp` provides `cgpa::Transcript sample_transcript()`. The same data goes in `examples/sample_transcript.json` in Task 6.

  | Sem | Subjects |
  |---|---|
  | Sem 1 | MA101 Calculus 4 A · PH101 Physics 3 B+ · CS101 Programming 4 O · HS101 English 1.5 F |
  | Sem 2 | MA102 Linear Algebra 4 A+ · CS102 OOP 4 B · EE101 Circuits 3 C · HS101 English 1.5 B |
  | Sem 3 | CS201 DSA 4 A · CS202 DBMS 3.5 B+ · MA201 Probability 4 P · CS203 DSA Lab 1.5 O |
  | Sem 4 | CS301 Operating Systems 4 (remaining) · CS302 Networks 3 (remaining) · CS303 Networks Lab 1.5 locked A+ |

  Hand-computed values (used in Tasks 3–7):
  - **SGPA:** 7.44 (93/12.5), 6.72 (84/12.5), 6.730769 (87.5/13), and n/a for Sem 4.
  - **CGPA:** 264.5/36.5 = 7.246575.
  - **Credits:** attempted 38, gpa_credits 36.5, earned 36.5.

- Algorithm (integers throughout; `cq` = quarter credits, `pts` = points):
  1. `validate(t)`; any errors → `SolverError`.
  2. Target check: `t100 = llround(target*100)`, valid iff `0 <= target <= 10` and `|target*100 - t100| < 1e-6`. Otherwise the error is `target must be between 0 and 10 with at most 2 decimals`.
  3. Each `extra_locks` key must match a remaining subject's normalized code, else `--lock <CODE>: no remaining subject with that code`. The grade must be valid, else `--lock <CODE>: unknown grade <G>`.
  4. Resolve graded attempts with keep-highest (Task 3's rule).
     - For a code that also has a remaining attempt, its best graded points become that subject's **floor** `f`, and the graded attempt leaves the fixed totals.
     - Otherwise `f = 0` and it stays fixed.
  5. `C` = Σcq over resolved fixed + all remaining. `P` = Σ cq·pts over fixed + locked, where a locked subject's effective points are `max(f, lock)`. `free` = unlocked remaining subjects.
  6. `minT` = P + Σ cq_i·f_i over free. `maxT` = P + Σ cq_i·10. min/max cgpa = `minT/C` and `maxT/C`.
  7. Verdict:
     - `100*minT >= t100*C` → AlreadyMet.
     - Else `100*maxT < t100*C` → Impossible.
     - Else `Cfree = Σcq free`; `num = t100*C - 100*P`; `required_average = num / (100.0*Cfree)` (nullopt if `Cfree == 0`).
     - Stretch iff `num >= 900*Cfree`, else Achievable.
     - `required_average` is also filled for AlreadyMet and Impossible when `Cfree > 0`.
  8. Suggestions are filled in Task 5. For now, AlreadyMet gives every free subject `"F"` and its projected = min_cgpa. Achievable and Stretch leave `suggested` empty for now.

- [ ] **Step 1: Write the failing tests** in `tests/solver_test.cpp`
  - `Solver.SampleAchievable` (target 7.5):
    - Verdict Achievable, `required_average` 8.5.
    - `min_cgpa` 1112.0/180, `max_cgpa` 1392.0/180 (tolerance 1e-9).
  - `Solver.SampleStretch` (7.7): Stretch, required 27400.0/2800.
  - `Solver.SampleImpossible` (7.8): Impossible, `max_cgpa` 1392.0/180, `suggested` empty, `projected_cgpa` nullopt.
  - `Solver.SampleAlreadyMet` (6.0): AlreadyMet, suggested `{CS301 F, CS302 F}`.
  - `Solver.LockMakesImpossible`: target 7.5 with `extra_locks {{"cs302","C"}}` gives Impossible and `max_cgpa` 1332.0/180.
  - `Solver.ExactBoundary`:
    - Transcript is `{X, 2, O}`, `{Y, 2, B+}` (exactly 8.5, nothing free).
    - Target 8.50 → AlreadyMet. 8.51 → Impossible.
    - `required_average` nullopt, `suggested` empty.
  - `Solver.ZeroFreeCreditsBelowTarget`: same transcript, target 9 → Impossible.
  - `Solver.RetakeFloor`: Sem 1 `{CS101, 4, C}`, Sem 2 `{CS101, 4}` remaining.
    - Target 4.0 → AlreadyMet, `min_cgpa` 5.0, suggested `{CS101 F}`.
    - Target 8.0 → `min_cgpa` 5.0, `max_cgpa` 10.0, required 8.0.
  - `Solver.RejectsBadTarget`: for each of `10.5`, `-1`, `8.555` the result is `SolverError`, and a message contains `target must be between 0 and 10`.
  - `Solver.RejectsBadLocks`:
    - `{{"ZZ999","A"}}` → message contains `ZZ999`.
    - `{{"CS301","Q"}}` → message contains `unknown grade`.
    - `{{"MA101","A"}}` (graded, not remaining) → message contains `MA101`.
  - `Solver.RejectsEmptyTranscript`: `Transcript{}` → message `transcript has no subjects`.

- [ ] **Step 2: Build and run; verify the tests fail**
  - Expected: compile error.

- [ ] **Step 3: Implement steps 1–8 of the algorithm** in `src/solver.cpp`.

- [ ] **Step 4: Run the tests**
  - Expected: everything passes.

- [ ] **Step 5: Commit**
  - Message: `"core: target solver bounds, verdict, validation"`.

### Task 5: Solver — exact DP for suggested grades

**Files:**
- Modify: `src/solver.cpp`
- Test: `tests/solver_dp_test.cpp`

**Interfaces:**
- Consumes: Task 4's internal fixed/free split and `t100`, `C`, `P`.
- Produces: `SolverResult::suggested` and `projected_cgpa` for Achievable and Stretch.

- [ ] **Step 1: Write the failing tests**
  - `SolverDp.SampleSuggestsLeastOvershoot`: target 7.5 suggests `{CS301 A+, CS302 A}` (total 240 against a need of 238). `projected_cgpa` is 1352.0/180.
  - `SolverDp.SampleStretchNeedsTopGrades`: target 7.7 suggests `{CS301 O, CS302 O}`.
  - `SolverDp.PrefersEvenGrades`: only remaining `{S1, 4}` and `{S2, 4}`, target 8.0 → `{S1 A, S2 A}` (not A+/B+).
  - `SolverDp.RetakeSuggestsGradeAboveFloor`: the RetakeFloor transcript with target 8.0 → `{CS101 A}`.
  - `SolverDp.MatchesBruteForce`:
    - Use `std::mt19937 rng(42)`, 300 iterations.
    - Each transcript has 0–3 graded subjects and 1–6 remaining.
      - Credits come from {0.5, 1, 1.5, 3, 3.5, 4, 4.5}.
      - Random grades. 20% of remaining subjects reuse a graded code (retake). 20% are locked.
    - Target is a random hundredth in [0, 10].
    - When `solve_target` gives Achievable or Stretch, the result must equal `brute_force(t, target)`.
      - `brute_force` is written in the test file: it enumerates all 8^k grade combos for the free subjects and applies the same objective and tie-break.
    - Otherwise `brute_force` must find no combo meeting the target (Impossible), or the all-F combo must meet it (AlreadyMet).

- [ ] **Step 2: Run the tests; verify they fail**
  - Expected: FAIL, because `suggested` is empty.

- [ ] **Step 3: Implement the DP** in `src/solver.cpp`
  - Objective, in priority order:
    1. minimize effective total `T >= need`, where `need = ceil_div(t100*C - 100*P, 100)` (`ceil_div` for non-negative numerators; num > 0 here);
    2. minimize spread `max(eff) - min(eff)` over free subjects;
    3. minimize lexicographically the vector of eff points in input order.
  - The spread is not decomposable, so the state carries min and max:
```
state key: (total, lo, hi)   // total in [0, Σ cq_i*10], lo/hi in 0..10
value: vector<int> effs (lexicographically smallest reaching this key), vector<int> grade_pts
init: before first subject, no state; for subject i with floor f, domain of eff values:
      { f } ∪ { g.points : g.points > f }, where eff==f maps to chosen grade "F" (lowest grade
      whose max(f, pts)==f, i.e. pts <= f → pick F) and eff>f maps to that grade
transition: for each state and each eff e: key' = (total + cq_i*e, min(lo,e), max(hi,e));
            keep candidate if key' unseen or its effs vector is lexicographically smaller
answer: among keys with total >= need pick min total, then min (hi-lo), then lexicographically smallest effs
```
  - Use `std::map<std::tuple<int64,int,int>, Entry>` per layer. The state count stays small: ≤ 30 subjects × 18 cq × 10 pts × 121 (lo,hi) pairs.
  - `projected_cgpa = (P + T) / C`.

- [ ] **Step 4: Run the tests**
  - Run: `ctest --preset dev --output-on-failure`
  - Expected: everything passes, including `MatchesBruteForce`.

- [ ] **Step 5: Commit**
  - Message: `"core: exact DP for least-overshoot, most-even grade suggestions"`.

### Task 6: JSON load/save + sample file

**Files:**
- Create: `include/cgpa/json_io.hpp`, `src/json_io.cpp`, `examples/sample_transcript.json`
- Test: `tests/json_io_test.cpp`

**Interfaces:**
- Consumes: `Transcript`, `validate`.
- Produces (target `cgpa_io`, a STATIC library linking `cgpa_core` and `nlohmann_json::nlohmann_json`):
```cpp
namespace cgpa {
struct LoadResult { std::optional<Transcript> transcript; std::vector<std::string> errors; };
LoadResult parse_transcript(std::string_view json_text);          // also runs validate()
LoadResult load_transcript(const std::filesystem::path& path);    // "cannot open <path>" on failure
std::string to_json_text(const Transcript& t);                    // 2-space indent; omits null grade/locked
bool save_transcript(const std::filesystem::path& path, const Transcript& t, std::string& error);
}
```
- Format: exactly spec §5.7. Unknown keys are ignored. Type errors carry the path, e.g. `semesters[1].subjects[0].credits: expected number`. Malformed JSON gives `invalid JSON: <nlohmann message>`.
- The sample file holds the Task 4 fixture data. Add CMake `target_compile_definitions(cgpa_tests PRIVATE CGPA_EXAMPLES_DIR="${CMAKE_SOURCE_DIR}/examples")`.

- [ ] **Step 1: Write the failing tests**
  - `JsonIo.ParsesSpecExample`:
    - Input is the JSON in spec §5.7.
    - Expect 1 semester and 3 subjects. `subjects[1].grade` is nullopt and `subjects[2].locked` is `"A+"`.
  - `JsonIo.SampleFileMatchesFixture`: `load_transcript(CGPA_EXAMPLES_DIR "/sample_transcript.json")` has no errors and `cgpa == 264.5/36.5`.
  - `JsonIo.TypeErrorHasPath`: `{"semesters":[{"name":"S","subjects":[{"code":"A","title":"t","credits":"four"}]}]}` gives an error containing `semesters[0].subjects[0].credits`.
  - `JsonIo.MalformedRejected`: `{"semesters": [` gives an error starting `invalid JSON`.
  - `JsonIo.ValidationErrorsSurface`: credits 3.3 gives an error containing `multiple of 0.25`.
  - `JsonIo.RoundTrip`: `parse_transcript(to_json_text(sample_transcript()))` equals the fixture field by field.
  - `JsonIo.MissingFile`: `load_transcript("no/such/file.json")` gives an error containing `cannot open`.

- [ ] **Step 2: Run the tests; verify they fail**
  - Expected: compile error.

- [ ] **Step 3: Implement `src/json_io.cpp` and write `examples/sample_transcript.json`**

- [ ] **Step 4: Run the tests**
  - Expected: everything passes.

- [ ] **Step 5: Commit**
  - Message: `"io: JSON transcript load/save and sample transcript"`.

### Task 7: CLI — `report` and `predict`

**Files:**
- Create: `include/cgpa/cli.hpp`, `src/cli.cpp`, `apps/cgpa/main.cpp`
- Test: `tests/cli_test.cpp`

**Interfaces:**
- Consumes: Tasks 3–6.
- Produces:
  - Target `cgpa_cli` (STATIC, links `cgpa_io` and `CLI11::CLI11`).
  - Executable `cgpa`.
```cpp
namespace cgpa {
// args[0] is the program name. Returns the process exit code (0/1/2).
int run_cli(const std::vector<std::string>& args, std::istream& in, std::ostream& out, std::ostream& err);
}
```
- `main.cpp` builds `args` from argv and calls `run_cli(args, std::cin, std::cout, std::cerr)`.
- CLI11 note: `app.parse(std::vector<std::string>)` expects the arguments **reversed** and without the program name.
- Catch `CLI::ParseError`. Use `app.exit(e, out, err)` for help output; any other parse error returns 1.
- Text output, as fixed copy that tests match exactly line by line:
```
report:
Sem 1  SGPA: 7.44  (12.5 cr)
Sem 2  SGPA: 6.72  (12.5 cr)
Sem 3  SGPA: 6.73  (13 cr)
Sem 4  SGPA: n/a  (8.5 cr)
CGPA: 7.25
Credits: attempted 38, earned 36.5, GPA 36.5

predict --target 7.5:
Verdict: Achievable
Required average: 8.50
Min CGPA: 6.18
Max CGPA: 7.73
Suggested grades:
  CS301  A+
  CS302  A
Projected CGPA: 7.51
```
  - A semester's `(N cr)` is the sum of all its subjects' credits, graded or not.
  - Credits print with `std::format("{}", x)`-style shortest form (12.5, 13, 38).
  - Omit the "Suggested grades" block when it's empty.
  - Print `Required average: n/a` when nullopt.
  - Omit "Projected" when nullopt.
- `--json` output:
  - report: `{"semesters":[{"name","sgpa"|null,"credits"}],"cgpa"|null,"credits":{"attempted","earned","gpa"}}`
  - predict: `{"verdict":"Achievable","required_average","min_cgpa","max_cgpa","suggested":[{"code","grade"}],"projected_cgpa"}`
  - Numbers are unrounded.
- `--lock CODE=GRADE` is repeatable. A malformed value (no `=`) exits 1.
- Errors print one per line to `err` and exit 2.

- [ ] **Step 1: Write the failing tests** in `tests/cli_test.cpp`
  - Use a helper `run(std::vector<std::string>, std::string stdin_text = "")` that returns `{code, out, err}`. Paths use `CGPA_EXAMPLES_DIR`.
  - `Cli.ReportSample`: exit 0, `out` equals the report block above exactly.
  - `Cli.PredictSample`: `predict <sample> --target 7.5` gives exit 0 and the predict block above exactly.
  - `Cli.PredictLockImpossible`: `--target 7.5 --lock CS302=C` gives exit 0, `out` contains `Verdict: Impossible` and `Max CGPA: 7.40`, and has no `Suggested`.
  - `Cli.PredictJson`: `--target 7.5 --json` gives a parsed `verdict == "Achievable"` and `suggested[0] == {"code":"CS301","grade":"A+"}`.
  - `Cli.BadTargetExit2`: `--target 8.555` gives exit 2, and `err` contains `target must be between 0 and 10`.
  - `Cli.BadLockSyntaxExit1`: `--lock CS302` gives exit 1.
  - `Cli.MissingFileExit2`: `report nope.json` gives exit 2, and `err` contains `cannot open`.
  - `Cli.NoSubcommandExit1`: `{"cgpa"}` gives exit 1.
  - `Cli.EmptyTranscript`: a temp file containing `{"semesters":[]}` gives:
    - `report`: exit 2, `err` contains `transcript has no subjects`;
    - `predict --target 8`: exit 2, `err` contains `transcript has no subjects`.
- Also add a CTest smoke test that runs the real executable: `add_test(NAME cgpa_smoke COMMAND cgpa report ${CMAKE_SOURCE_DIR}/examples/sample_transcript.json)` with `PASS_REGULAR_EXPRESSION "CGPA: 7.25"`.

- [ ] **Step 2: Run the tests; verify they fail**
  - Expected: compile error.

- [ ] **Step 3: Implement `src/cli.cpp` and `apps/cgpa/main.cpp`**

- [ ] **Step 4: Run the tests**
  - Run: `ctest --preset dev --output-on-failure`
  - Expected: everything passes, including `cgpa_smoke`.

- [ ] **Step 5: Commit**
  - Message: `"cli: report and predict commands"`.

### Task 8: CLI — interactive `new`

**Files:**
- Modify: `src/cli.cpp`
- Test: `tests/cli_new_test.cpp`

**Interfaces:**
- Consumes: `run_cli`, `save_transcript`, `quarter_credits`, `canonical_grade`.
- Produces: the `cgpa new <out.json>` subcommand.

Prompts, as exact copy written to `out` without a trailing newline:
- `Semester name (blank to finish): `
- `  Course code (blank to end semester): `
- `  Title: `
- `  Credits: `
- `  Grade (blank = remaining): `

Rules:
- Invalid credits print `  Credits must be > 0 and a multiple of 0.25.` and re-ask. An unknown grade prints `  Unknown grade. Use O, A+, A, B+, B, C, P, F or blank.` and re-ask.
- End of input acts like a blank answer: a half-entered subject is dropped, and what's complete is saved.
- On finish:
  - If there are no subjects, print `Nothing entered; no file written.` and exit 1.
  - Otherwise save. Print `Saved <path> (<n> semesters, <m> subjects).` and exit 0. A save failure exits 2.

- [ ] **Step 1: Write the failing tests**
  - `CliNew.WritesFile`:
    - stdin: `"Sem 1\nMA101\nCalculus\n4\nA\nCS201\nDSA\n3.5\n\n\n\n"`.
    - Expect exit 0. The output file loads with 2 subjects, the second with no grade.
    - `out` contains `Saved` and `(1 semesters, 2 subjects)`.
  - `CliNew.RepromptsBadCreditsAndGrade`:
    - stdin: `"S\nX1\nT\n3.3\n0\n4\nZ\n a+ \n\n\n"`.
    - Expect exit 0, `out` contains the credits message twice and the grade message once, and the saved grade is `"A+"`.
  - `CliNew.NothingEntered`: stdin `"\n"` gives exit 1, and no file is created.
  - `CliNew.EofMidSubjectDropsPartial`: stdin `"S\nX1\nT\n4\nA\nX2\nT2"` gives exit 0 with 1 subject saved.

- [ ] **Step 2: Run the tests; verify they fail**

- [ ] **Step 3: Implement the `new` subcommand**

- [ ] **Step 4: Run the tests**
  - Expected: everything passes.

- [ ] **Step 5: Commit**
  - Message: `"cli: interactive transcript entry"`.

### Task 9: CI + README

**Files:**
- Create: `.github/workflows/ci.yml`
- Modify: `README.md`

- [ ] **Step 1: Write `.github/workflows/ci.yml`**
  - Trigger on `push` and `pull_request`. One job on `windows-latest`.
  - `actions/checkout@v4`, then `ilammy/msvc-dev-cmd@v1`.
  - Set env `VCPKG_ROOT: ${{ env.VCPKG_INSTALLATION_ROOT }}`. vcpkg needs the full history for the baseline: run `git -C $env:VCPKG_ROOT fetch --unshallow` if shallow, otherwise `git pull`.
  - Cache `${{ github.workspace }}/build/dev/vcpkg_installed`, keyed on `hashFiles('vcpkg.json')`.
  - Steps: `cmake --preset dev`, `cmake --build --preset dev`, `ctest --preset dev --output-on-failure`.

- [ ] **Step 2: Write `README.md`**
  - What it does.
  - The CBCS table.
  - Build steps for a VS Developer shell.
  - The three commands, with the sample output from Task 7.
  - Prediction math:
    - the integer feasibility test;
    - required average formula;
    - the DP objective and tie-break;
    - keep-highest retakes.
  - Dependencies and licenses: nlohmann-json MIT, CLI11 BSD-3-Clause, GoogleTest BSD-3-Clause.
  - Known limitations: CBCS only, keep-highest only, Windows CI only.

- [ ] **Step 3: Verify the full build from clean**
  - Run: `Remove-Item -Recurse -Force build; cmake --preset dev; cmake --build --preset dev; ctest --preset dev --output-on-failure`
  - Expected: zero warnings and all tests pass.
  - Also: `git status` shows no `build/` and no stray `.json` files outside `examples/`.

- [ ] **Step 4: Commit**
  - Message: `"ci: Windows build+test workflow; docs: README"`.

- [ ] **Step 5: Push and open the draft PR** (on the owner's go-ahead)
  - Run: `git push -u origin feat/cgpa-planner`
  - Then: `gh pr create --draft --base main` with test output and known limitations in the body.
