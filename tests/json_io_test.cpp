#include "cgpa/gpa.hpp"
#include "cgpa/json_io.hpp"

#include "fixtures.hpp"

#include <gtest/gtest.h>

#include <algorithm>

using namespace cgpa;

namespace {

bool any_contains(const std::vector<std::string>& v, std::string_view needle) {
    return std::any_of(v.begin(), v.end(),
                       [&](const std::string& s) { return s.find(needle) != std::string::npos; });
}

void expect_same(const Transcript& a, const Transcript& b) {
    ASSERT_EQ(a.semesters.size(), b.semesters.size());
    for (std::size_t i = 0; i < a.semesters.size(); ++i) {
        EXPECT_EQ(a.semesters[i].name, b.semesters[i].name);
        ASSERT_EQ(a.semesters[i].subjects.size(), b.semesters[i].subjects.size());
        for (std::size_t j = 0; j < a.semesters[i].subjects.size(); ++j) {
            const Subject& x = a.semesters[i].subjects[j];
            const Subject& y = b.semesters[i].subjects[j];
            EXPECT_EQ(x.code, y.code);
            EXPECT_EQ(x.title, y.title);
            EXPECT_DOUBLE_EQ(x.credits, y.credits);
            EXPECT_EQ(x.grade, y.grade);
            EXPECT_EQ(x.locked, y.locked);
        }
    }
}

constexpr std::string_view kSpecExample = R"({ "semesters": [ { "name": "Sem 1", "subjects": [
    { "code": "MA101", "title": "Calculus", "credits": 4, "grade": "A" },
    { "code": "CS201", "title": "DSA", "credits": 3.5 },
    { "code": "PH102", "title": "Physics Lab", "credits": 1.5, "locked": "A+" } ] } ] })";

} // namespace

TEST(JsonIo, ParsesSpecExample) {
    const auto r = parse_transcript(kSpecExample);
    ASSERT_TRUE(r.errors.empty()) << r.errors.front();
    ASSERT_TRUE(r.transcript);
    ASSERT_EQ(r.transcript->semesters.size(), 1u);
    const auto& subjects = r.transcript->semesters[0].subjects;
    ASSERT_EQ(subjects.size(), 3u);
    EXPECT_FALSE(subjects[1].grade);
    EXPECT_EQ(subjects[2].locked, "A+");
}

TEST(JsonIo, SampleFileMatchesFixture) {
    const auto r = load_transcript(CGPA_EXAMPLES_DIR "/sample_transcript.json");
    ASSERT_TRUE(r.errors.empty()) << r.errors.front();
    EXPECT_NEAR(*cgpa::cgpa(*r.transcript), 264.5 / 36.5, 1e-9);
    expect_same(*r.transcript, test_fixtures::sample_transcript());
}

TEST(JsonIo, TypeErrorHasPath) {
    const auto r = parse_transcript(
        R"({"semesters":[{"name":"S","subjects":[{"code":"A","title":"t","credits":"four"}]}]})");
    EXPECT_FALSE(r.transcript);
    EXPECT_TRUE(any_contains(r.errors, "semesters[0].subjects[0].credits"));
}

TEST(JsonIo, MalformedRejected) {
    const auto r = parse_transcript(R"({"semesters": [)");
    EXPECT_FALSE(r.transcript);
    ASSERT_FALSE(r.errors.empty());
    EXPECT_EQ(r.errors[0].rfind("invalid JSON", 0), 0u);
}

TEST(JsonIo, ValidationErrorsSurface) {
    const auto r = parse_transcript(
        R"({"semesters":[{"name":"S","subjects":[{"code":"A","title":"t","credits":3.3}]}]})");
    EXPECT_FALSE(r.transcript);
    EXPECT_TRUE(any_contains(r.errors, "multiple of 0.25"));
}

TEST(JsonIo, RoundTrip) {
    const auto r = parse_transcript(to_json_text(test_fixtures::sample_transcript()));
    ASSERT_TRUE(r.errors.empty()) << r.errors.front();
    expect_same(*r.transcript, test_fixtures::sample_transcript());
}

TEST(JsonIo, MissingFile) {
    const auto r = load_transcript("no/such/file.json");
    EXPECT_FALSE(r.transcript);
    EXPECT_TRUE(any_contains(r.errors, "cannot open"));
}

TEST(JsonIo, TypeErrorsAndValueErrorsReportedTogether) {
    const auto r = parse_transcript(
        R"({"semesters":[{"name":"","subjects":[{"code":"A","credits":3.3,"grade":"B"},)"
        R"({"code":"B","credits":0},{"code":"C","credits":-1}]},)"
        R"({"name":"S2","subjects":[{"code":"D","credits":4,"grade":5}]}]})");
    EXPECT_FALSE(r.transcript);
    EXPECT_TRUE(any_contains(r.errors, "semesters[0].name"));
    EXPECT_TRUE(any_contains(r.errors, "semesters[0].subjects[0].credits"));
    EXPECT_TRUE(any_contains(r.errors, "semesters[0].subjects[1].credits"));
    EXPECT_TRUE(any_contains(r.errors, "semesters[0].subjects[2].credits"));
    EXPECT_TRUE(any_contains(r.errors, "semesters[1].subjects[0].grade: expected string"));
    EXPECT_EQ(r.errors.size(), 5u);
}

TEST(JsonIo, MissingFieldReportedOnce) {
    const auto r = parse_transcript(R"({"semesters":[{"subjects":[{"code":"A","credits":4}]}]})");
    ASSERT_EQ(r.errors.size(), 1u);
    EXPECT_EQ(r.errors[0], "semesters[0].name: missing");
}
