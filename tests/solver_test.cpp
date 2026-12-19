#include "cgpa/solver.hpp"

#include "fixtures.hpp"

#include <gtest/gtest.h>

#include <algorithm>

using namespace cgpa;
using test_fixtures::graded;
using test_fixtures::remaining;
using test_fixtures::sample_transcript;

namespace {

SolverResult ok(const std::variant<SolverResult, SolverError>& r) {
    if (const auto* e = std::get_if<SolverError>(&r)) {
        ADD_FAILURE() << "unexpected solver error: "
                      << (e->messages.empty() ? "" : e->messages.front());
        return {};
    }
    return std::get<SolverResult>(r);
}

std::vector<std::string> err(const std::variant<SolverResult, SolverError>& r) {
    if (const auto* e = std::get_if<SolverError>(&r)) {
        return e->messages;
    }
    ADD_FAILURE() << "expected a solver error";
    return {};
}

bool any_contains(const std::vector<std::string>& v, std::string_view needle) {
    return std::any_of(v.begin(), v.end(),
                       [&](const std::string& s) { return s.find(needle) != std::string::npos; });
}

Transcript exact_8_5() {
    return Transcript{{Semester{"S", {graded("X", "t", 2, "O"), graded("Y", "t", 2, "B+")}}}};
}

Transcript retake_floor() {
    return Transcript{{Semester{"Sem 1", {graded("CS101", "t", 4, "C")}},
                       Semester{"Sem 2", {remaining("CS101", "t", 4)}}}};
}

} // namespace

TEST(Solver, SampleAchievable) {
    const auto r = ok(solve_target(sample_transcript(), 7.5));
    EXPECT_EQ(r.verdict, Verdict::Achievable);
    ASSERT_TRUE(r.required_average);
    EXPECT_NEAR(*r.required_average, 8.5, 1e-9);
    EXPECT_NEAR(r.min_cgpa, 1112.0 / 180, 1e-9);
    EXPECT_NEAR(r.max_cgpa, 1392.0 / 180, 1e-9);
}

TEST(Solver, SampleStretch) {
    const auto r = ok(solve_target(sample_transcript(), 7.7));
    EXPECT_EQ(r.verdict, Verdict::Stretch);
    ASSERT_TRUE(r.required_average);
    EXPECT_NEAR(*r.required_average, 27400.0 / 2800, 1e-9);
}

TEST(Solver, SampleImpossible) {
    const auto r = ok(solve_target(sample_transcript(), 7.8));
    EXPECT_EQ(r.verdict, Verdict::Impossible);
    EXPECT_NEAR(r.max_cgpa, 1392.0 / 180, 1e-9);
    EXPECT_TRUE(r.suggested.empty());
    EXPECT_FALSE(r.projected_cgpa);
}

TEST(Solver, SampleAlreadyMet) {
    const auto r = ok(solve_target(sample_transcript(), 6.0));
    EXPECT_EQ(r.verdict, Verdict::AlreadyMet);
    ASSERT_EQ(r.suggested.size(), 2u);
    EXPECT_EQ(r.suggested[0].course_code, "CS301");
    EXPECT_EQ(r.suggested[0].grade, "F");
    EXPECT_EQ(r.suggested[1].course_code, "CS302");
    EXPECT_EQ(r.suggested[1].grade, "F");
}

TEST(Solver, LockMakesImpossible) {
    const auto r = ok(solve_target(sample_transcript(), 7.5, {{"cs302", "C"}}));
    EXPECT_EQ(r.verdict, Verdict::Impossible);
    EXPECT_NEAR(r.max_cgpa, 1332.0 / 180, 1e-9);
}

TEST(Solver, ExactBoundary) {
    const auto met = ok(solve_target(exact_8_5(), 8.50));
    EXPECT_EQ(met.verdict, Verdict::AlreadyMet);
    EXPECT_FALSE(met.required_average);
    EXPECT_TRUE(met.suggested.empty());

    const auto above = ok(solve_target(exact_8_5(), 8.51));
    EXPECT_EQ(above.verdict, Verdict::Impossible);
    EXPECT_FALSE(above.required_average);
    EXPECT_TRUE(above.suggested.empty());
}

TEST(Solver, ZeroFreeCreditsBelowTarget) {
    EXPECT_EQ(ok(solve_target(exact_8_5(), 9)).verdict, Verdict::Impossible);
}

TEST(Solver, RetakeFloor) {
    const auto low = ok(solve_target(retake_floor(), 4.0));
    EXPECT_EQ(low.verdict, Verdict::AlreadyMet);
    EXPECT_NEAR(low.min_cgpa, 5.0, 1e-9);
    ASSERT_EQ(low.suggested.size(), 1u);
    EXPECT_EQ(low.suggested[0].course_code, "CS101");
    EXPECT_EQ(low.suggested[0].grade, "F");

    const auto high = ok(solve_target(retake_floor(), 8.0));
    EXPECT_NEAR(high.min_cgpa, 5.0, 1e-9);
    EXPECT_NEAR(high.max_cgpa, 10.0, 1e-9);
    ASSERT_TRUE(high.required_average);
    EXPECT_NEAR(*high.required_average, 8.0, 1e-9);
}

TEST(Solver, RejectsBadTarget) {
    for (double target : {10.5, -1.0, 8.555}) {
        EXPECT_TRUE(any_contains(err(solve_target(sample_transcript(), target)),
                                 "target must be between 0 and 10"))
            << target;
    }
}

TEST(Solver, RejectsBadLocks) {
    EXPECT_TRUE(any_contains(err(solve_target(sample_transcript(), 7.5, {{"ZZ999", "A"}})), "ZZ999"));
    EXPECT_TRUE(
        any_contains(err(solve_target(sample_transcript(), 7.5, {{"CS301", "Q"}})), "unknown grade"));
    EXPECT_TRUE(any_contains(err(solve_target(sample_transcript(), 7.5, {{"MA101", "A"}})), "MA101"));
}

TEST(Solver, RejectsEmptyTranscript) {
    const auto messages = err(solve_target(Transcript{}, 8.0));
    ASSERT_EQ(messages.size(), 1u);
    EXPECT_EQ(messages[0], "transcript has no subjects");
}
