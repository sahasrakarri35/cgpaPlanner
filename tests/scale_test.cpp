#include "cgpa/scale.hpp"

#include <gtest/gtest.h>

using namespace cgpa;

TEST(Scale, PointsForEveryCode) {
    EXPECT_EQ(grade_points("O"), 10);
    EXPECT_EQ(grade_points("A+"), 9);
    EXPECT_EQ(grade_points("A"), 8);
    EXPECT_EQ(grade_points("B+"), 7);
    EXPECT_EQ(grade_points("B"), 6);
    EXPECT_EQ(grade_points("C"), 5);
    EXPECT_EQ(grade_points("P"), 4);
    EXPECT_EQ(grade_points("F"), 0);
}

TEST(Scale, CaseInsensitiveAndTrimmed) {
    EXPECT_EQ(grade_points(" a+ "), 9);
    EXPECT_EQ(canonical_grade(" a+ "), "A+");
    EXPECT_EQ(grade_points("o"), 10);
}

TEST(Scale, UnknownCodeRejected) {
    EXPECT_FALSE(grade_points("A-"));
    EXPECT_FALSE(grade_points(""));
    EXPECT_FALSE(grade_points("AB"));
}

TEST(Scale, AscendingOrder) {
    auto g = grades_ascending();
    ASSERT_EQ(g.size(), 8u);
    EXPECT_EQ(g.front().code, "F");
    EXPECT_EQ(g.back().code, "O");
    for (size_t i = 1; i < g.size(); ++i) {
        EXPECT_LT(g[i - 1].points, g[i].points);
    }
}

TEST(Scale, GradeForPoints) {
    EXPECT_EQ(grade_for_points(7), "B+");
    EXPECT_EQ(grade_for_points(0), "F");
}
