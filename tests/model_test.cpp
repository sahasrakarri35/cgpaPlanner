#include "cgpa/model.hpp"

#include <gtest/gtest.h>

#include <algorithm>

using namespace cgpa;

namespace {
bool any_contains(const std::vector<std::string>& errors, std::string_view needle) {
    return std::any_of(errors.begin(), errors.end(),
                       [&](const std::string& e) { return e.find(needle) != std::string::npos; });
}
} // namespace

TEST(QuarterCredits, Accepts) {
    EXPECT_EQ(quarter_credits(1.5), 6);
    EXPECT_EQ(quarter_credits(4), 16);
    EXPECT_EQ(quarter_credits(0.25), 1);
}

TEST(QuarterCredits, Rejects) {
    EXPECT_FALSE(quarter_credits(3.3));
    EXPECT_FALSE(quarter_credits(0));
    EXPECT_FALSE(quarter_credits(-1));
    EXPECT_FALSE(quarter_credits(0.1));
}

TEST(Validate, ValidTranscriptHasNoErrors) {
    Transcript t{{Semester{"Sem 1",
                           {Subject{"MA101", "Calculus", 4, "A", std::nullopt},
                            Subject{"CS201", "DSA", 3.5, std::nullopt, "A+"}}}}};
    EXPECT_TRUE(validate(t).empty());
}

TEST(Validate, ReportsEveryProblemWithPath) {
    Transcript t{{Semester{"",
                           {Subject{"X1", "t", 3.3, std::nullopt, std::nullopt},
                            Subject{"X2", "t", 4, "Z", std::nullopt},
                            Subject{"X3", "t", 4, "A", "O"}}}}};
    const auto errors = validate(t);
    EXPECT_EQ(errors.size(), 4u);
    EXPECT_TRUE(any_contains(errors, "semesters[0].name"));
    EXPECT_TRUE(any_contains(errors, "semesters[0].subjects[0].credits"));
    EXPECT_TRUE(any_contains(errors, "semesters[0].subjects[1].grade"));
    EXPECT_TRUE(any_contains(errors, "semesters[0].subjects[2].locked"));
}

TEST(Validate, EmptyCourseCodeRejected) {
    Transcript t{{Semester{"S", {Subject{"  ", "t", 4, "A", std::nullopt}}}}};
    const auto errors = validate(t);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_TRUE(any_contains(errors, ".code"));
}

TEST(Validate, TwoRemainingAttemptsOfSameCourseRejected) {
    Transcript t{{Semester{"Sem 3", {Subject{"cs301", "OS", 4, std::nullopt, std::nullopt}}},
                  Semester{"Sem 4", {Subject{"CS301", "OS", 4, std::nullopt, std::nullopt}}}}};
    const auto errors = validate(t);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_TRUE(any_contains(errors, "CS301"));
    EXPECT_TRUE(any_contains(errors, "more than one remaining attempt"));
}

TEST(Validate, NoSubjectsRejected) {
    const auto empty = validate(Transcript{});
    ASSERT_EQ(empty.size(), 1u);
    EXPECT_EQ(empty[0], "transcript has no subjects");

    const auto no_subjects = validate(Transcript{{Semester{"S", {}}}});
    ASSERT_EQ(no_subjects.size(), 1u);
    EXPECT_EQ(no_subjects[0], "transcript has no subjects");
}

TEST(NormalizeCourseCode, TrimsAndUppercases) { EXPECT_EQ(normalize_course_code(" cs201 "), "CS201"); }

TEST(Validate, RejectsAbsurdCredits) {
    Transcript t{{Semester{"S", {Subject{"X", "t", 100000000, std::nullopt, std::nullopt},
                                 Subject{"Y", "t", 100, "A", std::nullopt}}}}};
    const auto errors = validate(t);
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_TRUE(any_contains(errors, "semesters[0].subjects[0].credits: must be at most 100"));
}
