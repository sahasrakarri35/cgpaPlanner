#include "cgpa/cli.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <sstream>

namespace {

struct RunResult {
    int code;
    std::string out;
    std::string err;
};

RunResult run(std::vector<std::string> args, const std::string& stdin_text = "") {
    args.insert(args.begin(), "cgpa");
    std::istringstream in(stdin_text);
    std::ostringstream out, err;
    const int code = cgpa::run_cli(args, in, out, err);
    return {code, out.str(), err.str()};
}

const std::string kSample = CGPA_EXAMPLES_DIR "/sample_transcript.json";

std::string temp_file(const std::string& name, const std::string& content) {
    const auto path = std::filesystem::path(testing::TempDir()) / name;
    std::ofstream(path) << content;
    return path.string();
}

} // namespace

TEST(Cli, ReportSample) {
    const auto r = run({"report", kSample});
    EXPECT_EQ(r.code, 0) << r.err;
    EXPECT_EQ(r.out, "Sem 1  SGPA: 7.44  (12.5 cr)\n"
                     "Sem 2  SGPA: 6.72  (12.5 cr)\n"
                     "Sem 3  SGPA: 6.73  (13 cr)\n"
                     "Sem 4  SGPA: n/a  (8.5 cr)\n"
                     "CGPA: 7.25\n"
                     "Credits: attempted 38, earned 36.5, GPA 36.5\n");
}

TEST(Cli, PredictSample) {
    const auto r = run({"predict", kSample, "--target", "7.5"});
    EXPECT_EQ(r.code, 0) << r.err;
    EXPECT_EQ(r.out, "Verdict: Achievable\n"
                     "Required average: 8.50\n"
                     "Min CGPA: 6.18\n"
                     "Max CGPA: 7.73\n"
                     "Suggested grades:\n"
                     "  CS301  A+\n"
                     "  CS302  A\n"
                     "Projected CGPA: 7.51\n");
}

TEST(Cli, PredictLockImpossible) {
    const auto r = run({"predict", kSample, "--target", "7.5", "--lock", "CS302=C"});
    EXPECT_EQ(r.code, 0) << r.err;
    EXPECT_NE(r.out.find("Verdict: Impossible"), std::string::npos);
    EXPECT_NE(r.out.find("Max CGPA: 7.40"), std::string::npos);
    EXPECT_EQ(r.out.find("Suggested"), std::string::npos);
}

TEST(Cli, PredictJson) {
    const auto r = run({"predict", kSample, "--target", "7.5", "--json"});
    ASSERT_EQ(r.code, 0) << r.err;
    const auto j = nlohmann::json::parse(r.out);
    EXPECT_EQ(j["verdict"], "Achievable");
    EXPECT_EQ(j["suggested"][0]["code"], "CS301");
    EXPECT_EQ(j["suggested"][0]["grade"], "A+");
}

TEST(Cli, ReportJson) {
    const auto r = run({"report", kSample, "--json"});
    ASSERT_EQ(r.code, 0) << r.err;
    const auto j = nlohmann::json::parse(r.out);
    EXPECT_NEAR(j["cgpa"].get<double>(), 264.5 / 36.5, 1e-9);
    EXPECT_TRUE(j["semesters"][3]["sgpa"].is_null());
    EXPECT_EQ(j["credits"]["attempted"], 38.0);
}

TEST(Cli, BadTargetExit2) {
    for (const char* target : {"8.555", "10.5", "-1", "abc"}) {
        const auto r = run({"predict", kSample, "--target", target});
        EXPECT_EQ(r.code, 2) << target;
        EXPECT_NE(r.err.find("target must be between 0 and 10"), std::string::npos) << target;
    }
}

TEST(Cli, BadLockSyntaxExit1) {
    EXPECT_EQ(run({"predict", kSample, "--target", "7.5", "--lock", "CS302"}).code, 1);
}

TEST(Cli, UnknownLockCodeExit2) {
    const auto r = run({"predict", kSample, "--target", "7.5", "--lock", "ZZ999=A"});
    EXPECT_EQ(r.code, 2);
    EXPECT_NE(r.err.find("ZZ999"), std::string::npos);
}

TEST(Cli, MissingFileExit2) {
    const auto r = run({"report", "nope.json"});
    EXPECT_EQ(r.code, 2);
    EXPECT_NE(r.err.find("cannot open"), std::string::npos);
}

TEST(Cli, NoSubcommandExit1) { EXPECT_EQ(run({}).code, 1); }

TEST(Cli, EmptyTranscript) {
    const auto path = temp_file("empty_transcript.json", R"({"semesters":[]})");
    const auto report = run({"report", path});
    EXPECT_EQ(report.code, 2);
    EXPECT_NE(report.err.find("transcript has no subjects"), std::string::npos);
    const auto predict = run({"predict", path, "--target", "8"});
    EXPECT_EQ(predict.code, 2);
    EXPECT_NE(predict.err.find("transcript has no subjects"), std::string::npos);
}

TEST(Cli, RequiredAverageIsZeroNotNegativeWhenAlreadyMet) {
    const auto text = run({"predict", kSample, "--target", "6"});
    EXPECT_NE(text.out.find("Verdict: Already met\nRequired average: 0.00\n"), std::string::npos)
        << text.out;
    const auto json = run({"predict", kSample, "--target", "6", "--json"});
    EXPECT_EQ(nlohmann::json::parse(json.out)["required_average"], 0.0);
}

TEST(Cli, ImpossibleMaxCgpaNeverRoundsUpToTarget) {
    // (4.25 * 8 + 6.5 * 7) / 10.75 = 7.3953..., which rounds to the 7.40 target.
    const auto path = temp_file("just_short.json", R"({"semesters":[{"name":"S","subjects":[
        {"code":"X1","credits":4.25,"grade":"A"},{"code":"X2","credits":6.5,"grade":"B+"}]}]})");
    const auto r = run({"predict", path, "--target", "7.4"});
    EXPECT_NE(r.out.find("Verdict: Impossible"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("Max CGPA: 7.39\n"), std::string::npos) << r.out;
}

TEST(Cli, MinCgpaNeverRoundsUpToTarget) {
    // Worst case (5.25 * 8 + 5.5 * 7) / 11 = 7.3181..., which rounds to the 7.32 target.
    const auto path = temp_file("min_short.json", R"({"semesters":[{"name":"S","subjects":[
        {"code":"X1","credits":5.25,"grade":"A"},{"code":"X2","credits":5.5,"grade":"B+"},
        {"code":"X3","credits":0.25}]}]})");
    const auto r = run({"predict", path, "--target", "7.32"});
    EXPECT_NE(r.out.find("Verdict: Achievable"), std::string::npos) << r.out;
    EXPECT_NE(r.out.find("Min CGPA: 7.31\n"), std::string::npos) << r.out;
}
