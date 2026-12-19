#include "cgpa/gpa.hpp"

#include <gtest/gtest.h>

using namespace cgpa;

namespace {
Subject graded(std::string code, double credits, std::string grade) {
    return Subject{std::move(code), "t", credits, std::move(grade), std::nullopt};
}
Subject remaining(std::string code, double credits) {
    return Subject{std::move(code), "t", credits, std::nullopt, std::nullopt};
}
} // namespace

TEST(Gpa, CgpaIsCreditWeightedNotMeanOfSgpa) {
    Transcript t{{Semester{"A", {graded("X1", 1, "O")}}, Semester{"B", {graded("Y1", 4, "C")}}}};
    EXPECT_DOUBLE_EQ(*sgpa(t.semesters[0]), 10.0);
    EXPECT_DOUBLE_EQ(*sgpa(t.semesters[1]), 5.0);
    EXPECT_DOUBLE_EQ(*cgpa::cgpa(t), 30.0 / 5.0);
}

TEST(Gpa, FractionalCredits) {
    Transcript t{{Semester{"A", {graded("A1", 1.5, "O"), graded("A2", 3.5, "B")}}}};
    EXPECT_DOUBLE_EQ(*cgpa::cgpa(t), 36.0 / 5.0);
}

TEST(Gpa, UngradedExcludedNotZero) {
    Transcript t{{Semester{"A", {graded("A1", 4, "A"), remaining("A2", 4)}}}};
    EXPECT_DOUBLE_EQ(*sgpa(t.semesters[0]), 8.0);
    EXPECT_DOUBLE_EQ(*cgpa::cgpa(t), 8.0);
}

TEST(Gpa, EmptySemesterIsNullopt) {
    EXPECT_FALSE(sgpa(Semester{"S", {}}));
    EXPECT_FALSE(sgpa(Semester{"S", {remaining("A1", 4)}}));
    EXPECT_FALSE(cgpa::cgpa(Transcript{{Semester{"S", {remaining("A1", 4)}}}}));
}

TEST(Gpa, AllFailIsZero) {
    Transcript t{{Semester{"A", {graded("A1", 4, "F"), graded("A2", 3, "F")}}}};
    ASSERT_TRUE(cgpa::cgpa(t).has_value());
    EXPECT_DOUBLE_EQ(*cgpa::cgpa(t), 0.0);
}

TEST(Gpa, RetakeKeepsHighest) {
    Transcript t{{Semester{"Sem 1", {graded("HS101", 1.5, "F")}},
                  Semester{"Sem 2", {graded("hs101 ", 1.5, "B")}}}};
    EXPECT_DOUBLE_EQ(*cgpa::cgpa(t), 6.0);
    const CreditSummary c = credit_summary(t);
    EXPECT_DOUBLE_EQ(c.attempted, 3.0);
    EXPECT_DOUBLE_EQ(c.gpa_credits, 1.5);
    EXPECT_DOUBLE_EQ(c.earned, 1.5);
}

TEST(Gpa, RetakeLowerSecondAttemptIgnored) {
    Transcript t{{Semester{"Sem 1", {graded("X", 4, "B")}}, Semester{"Sem 2", {graded("X", 4, "C")}}}};
    EXPECT_DOUBLE_EQ(*cgpa::cgpa(t), 6.0);
}

TEST(Gpa, FormatGpa) {
    EXPECT_EQ(format_gpa(7.246575), "7.25");
    EXPECT_EQ(format_gpa(6.730769), "6.73");
    EXPECT_EQ(format_gpa(std::nullopt), "n/a");
    EXPECT_EQ(format_gpa(7.125), "7.13");
    EXPECT_EQ(format_gpa(10.0), "10.00");
}
