#include "cgpa/cli.hpp"
#include "cgpa/json_io.hpp"

#include <gtest/gtest.h>

#include <filesystem>
#include <sstream>

namespace {

struct RunResult {
    int code;
    std::string out;
    std::string err;
};

std::string fresh_path(const std::string& name) {
    const auto path = std::filesystem::path(testing::TempDir()) / name;
    std::filesystem::remove(path);
    return path.string();
}

RunResult run_new(const std::string& path, const std::string& stdin_text) {
    std::istringstream in(stdin_text);
    std::ostringstream out, err;
    const int code = cgpa::run_cli({"cgpa", "new", path}, in, out, err);
    return {code, out.str(), err.str()};
}

std::size_t count(const std::string& hay, const std::string& needle) {
    std::size_t n = 0;
    for (auto pos = hay.find(needle); pos != std::string::npos; pos = hay.find(needle, pos + 1)) {
        ++n;
    }
    return n;
}

} // namespace

TEST(CliNew, WritesFile) {
    const auto path = fresh_path("new_writes.json");
    const auto r = run_new(path, "Sem 1\nMA101\nCalculus\n4\nA\nCS201\nDSA\n3.5\n\n\n\n");
    ASSERT_EQ(r.code, 0) << r.err;
    EXPECT_NE(r.out.find("Saved"), std::string::npos);
    EXPECT_NE(r.out.find("(1 semesters, 2 subjects)"), std::string::npos);
    const auto loaded = cgpa::load_transcript(path);
    ASSERT_TRUE(loaded.transcript) << loaded.errors.front();
    const auto& subjects = loaded.transcript->semesters.at(0).subjects;
    ASSERT_EQ(subjects.size(), 2u);
    EXPECT_EQ(subjects[0].grade, "A");
    EXPECT_FALSE(subjects[1].grade);
    EXPECT_DOUBLE_EQ(subjects[1].credits, 3.5);
}

TEST(CliNew, ShowsPrompts) {
    const auto r = run_new(fresh_path("new_prompts.json"), "S\nX1\nT\n4\nA\n\n\n");
    EXPECT_NE(r.out.find("Semester name (blank to finish): "), std::string::npos);
    EXPECT_NE(r.out.find("  Course code (blank to end semester): "), std::string::npos);
    EXPECT_NE(r.out.find("  Title: "), std::string::npos);
    EXPECT_NE(r.out.find("  Credits: "), std::string::npos);
    EXPECT_NE(r.out.find("  Grade (blank = remaining): "), std::string::npos);
}

TEST(CliNew, RepromptsBadCreditsAndGrade) {
    const auto path = fresh_path("new_reprompt.json");
    const auto r = run_new(path, "S\nX1\nT\n3.3\n0\n4\nZ\n a+ \n\n\n");
    ASSERT_EQ(r.code, 0) << r.err;
    EXPECT_EQ(count(r.out, "  Credits must be > 0 and a multiple of 0.25."), 2u);
    EXPECT_EQ(count(r.out, "  Unknown grade. Use O, A+, A, B+, B, C, P, F or blank."), 1u);
    const auto loaded = cgpa::load_transcript(path);
    ASSERT_TRUE(loaded.transcript);
    EXPECT_EQ(loaded.transcript->semesters.at(0).subjects.at(0).grade, "A+");
}

TEST(CliNew, NothingEntered) {
    const auto path = fresh_path("new_nothing.json");
    const auto r = run_new(path, "\n");
    EXPECT_EQ(r.code, 1);
    EXPECT_NE(r.out.find("Nothing entered; no file written."), std::string::npos);
    EXPECT_FALSE(std::filesystem::exists(path));
}

TEST(CliNew, EofMidSubjectDropsPartial) {
    const auto path = fresh_path("new_eof.json");
    const auto r = run_new(path, "S\nX1\nT\n4\nA\nX2\nT2");
    ASSERT_EQ(r.code, 0) << r.err;
    const auto loaded = cgpa::load_transcript(path);
    ASSERT_TRUE(loaded.transcript);
    EXPECT_EQ(loaded.transcript->semesters.at(0).subjects.size(), 1u);
}
