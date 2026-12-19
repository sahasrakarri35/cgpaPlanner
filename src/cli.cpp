#include "cgpa/cli.hpp"

#include "cgpa/gpa.hpp"
#include "cgpa/json_io.hpp"
#include "cgpa/solver.hpp"

#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <istream>
#include <ostream>

namespace cgpa {
namespace {

constexpr int kOk = 0;
constexpr int kUsage = 1;
constexpr int kInvalid = 2;

using ojson = nlohmann::ordered_json;

std::string format_credits(double credits) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%g", credits);
    return buf;
}

double semester_credits(const Semester& s) {
    double total = 0;
    for (const Subject& sub : s.subjects) {
        total += sub.credits;
    }
    return total;
}

int print_errors(const std::vector<std::string>& errors, std::ostream& err) {
    for (const std::string& e : errors) {
        err << e << "\n";
    }
    return kInvalid;
}

ojson optional_number(std::optional<double> v) { return v ? ojson(*v) : ojson(nullptr); }

int cmd_report(const std::string& file, bool as_json, std::ostream& out, std::ostream& err) {
    const LoadResult loaded = load_transcript(file);
    if (!loaded.transcript) {
        return print_errors(loaded.errors, err);
    }
    const Transcript& t = *loaded.transcript;
    const CreditSummary credits = credit_summary(t);
    if (as_json) {
        ojson doc;
        doc["semesters"] = ojson::array();
        for (const Semester& s : t.semesters) {
            doc["semesters"].push_back(
                {{"name", s.name}, {"sgpa", optional_number(sgpa(s))}, {"credits", semester_credits(s)}});
        }
        doc["cgpa"] = optional_number(cgpa(t));
        doc["credits"] = {
            {"attempted", credits.attempted}, {"earned", credits.earned}, {"gpa", credits.gpa_credits}};
        out << doc.dump(2) << "\n";
        return kOk;
    }
    for (const Semester& s : t.semesters) {
        out << s.name << "  SGPA: " << format_gpa(sgpa(s)) << "  (" << format_credits(semester_credits(s))
            << " cr)\n";
    }
    out << "CGPA: " << format_gpa(cgpa(t)) << "\n";
    out << "Credits: attempted " << format_credits(credits.attempted) << ", earned "
        << format_credits(credits.earned) << ", GPA " << format_credits(credits.gpa_credits) << "\n";
    return kOk;
}

// Parses the whole string as a number; NaN when it is not one (rejected by the solver).
double parse_target(const std::string& text) {
    char* end = nullptr;
    const double v = std::strtod(text.c_str(), &end);
    if (text.empty() || end != text.c_str() + text.size()) {
        return std::nan("");
    }
    return v;
}

int cmd_predict(const std::string& file, const std::string& target_text,
                const std::vector<std::string>& lock_args, bool as_json, std::ostream& out,
                std::ostream& err) {
    std::map<std::string, std::string> locks;
    for (const std::string& arg : lock_args) {
        const auto eq = arg.find('=');
        if (eq == std::string::npos || eq == 0 || eq + 1 == arg.size()) {
            err << "--lock expects CODE=GRADE, got '" << arg << "'\n";
            return kUsage;
        }
        locks[arg.substr(0, eq)] = arg.substr(eq + 1);
    }
    const LoadResult loaded = load_transcript(file);
    if (!loaded.transcript) {
        return print_errors(loaded.errors, err);
    }
    const auto solved = solve_target(*loaded.transcript, parse_target(target_text), locks);
    if (const auto* e = std::get_if<SolverError>(&solved)) {
        return print_errors(e->messages, err);
    }
    const SolverResult& r = std::get<SolverResult>(solved);
    if (as_json) {
        ojson doc;
        doc["verdict"] = std::string(to_string(r.verdict));
        doc["required_average"] = optional_number(r.required_average);
        doc["min_cgpa"] = r.min_cgpa;
        doc["max_cgpa"] = r.max_cgpa;
        doc["suggested"] = ojson::array();
        for (const Suggestion& s : r.suggested) {
            doc["suggested"].push_back({{"code", s.course_code}, {"grade", s.grade}});
        }
        doc["projected_cgpa"] = optional_number(r.projected_cgpa);
        out << doc.dump(2) << "\n";
        return kOk;
    }
    out << "Verdict: " << to_string(r.verdict) << "\n";
    out << "Required average: " << format_gpa(r.required_average) << "\n";
    out << "Min CGPA: " << format_gpa(r.min_cgpa) << "\n";
    out << "Max CGPA: " << format_gpa(r.max_cgpa) << "\n";
    if (!r.suggested.empty()) {
        out << "Suggested grades:\n";
        for (const Suggestion& s : r.suggested) {
            out << "  " << s.course_code << "  " << s.grade << "\n";
        }
    }
    if (r.projected_cgpa) {
        out << "Projected CGPA: " << format_gpa(r.projected_cgpa) << "\n";
    }
    return kOk;
}

} // namespace

int run_cli(const std::vector<std::string>& args, std::istream& in, std::ostream& out,
            std::ostream& err) {
    (void)in;
    CLI::App app{"CBCS SGPA/CGPA calculator and target-grade solver", "cgpa"};
    app.require_subcommand(1);

    std::string file;
    bool as_json = false;
    auto* report = app.add_subcommand("report", "Per-semester SGPA, CGPA and credits");
    report->add_option("transcript", file, "Transcript JSON file")->required();
    report->add_flag("--json", as_json, "Machine-readable output");

    std::string target;
    std::vector<std::string> locks;
    auto* predict = app.add_subcommand("predict", "Grades needed to reach a target CGPA");
    predict->add_option("transcript", file, "Transcript JSON file")->required();
    predict->add_option("--target", target, "Target CGPA (0-10, up to 2 decimals)")->required();
    predict->add_option("--lock", locks, "Commit to a grade: CODE=GRADE (repeatable)");
    predict->add_flag("--json", as_json, "Machine-readable output");

    std::vector<std::string> rest(args.begin() + (args.empty() ? 0 : 1), args.end());
    std::reverse(rest.begin(), rest.end()); // CLI11 expects the arguments reversed
    try {
        app.parse(rest);
    } catch (const CLI::ParseError& e) {
        const int code = app.exit(e, out, err);
        return code == 0 ? kOk : kUsage;
    }

    if (report->parsed()) {
        return cmd_report(file, as_json, out, err);
    }
    return cmd_predict(file, target, locks, as_json, out, err);
}

} // namespace cgpa
