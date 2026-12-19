#include "cgpa/cli.hpp"

#include "cgpa/gpa.hpp"
#include "cgpa/json_io.hpp"
#include "cgpa/scale.hpp"
#include "cgpa/solver.hpp"

#include <CLI/CLI.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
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
    // A bound that misses the target must not round up to look equal to it.
    const std::string target = format_gpa(parse_target(target_text));
    const auto format_bound = [&](double bound, bool misses_target) {
        const std::string text = format_gpa(bound);
        return misses_target && text == target ? format_gpa_down(bound) : text;
    };
    out << "Min CGPA: " << format_bound(r.min_cgpa, r.verdict != Verdict::AlreadyMet) << "\n";
    out << "Max CGPA: " << format_bound(r.max_cgpa, r.verdict == Verdict::Impossible) << "\n";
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

std::string trim(std::string s) {
    const auto not_space = [](unsigned char c) { return std::isspace(c) == 0; };
    s.erase(s.begin(), std::find_if(s.begin(), s.end(), not_space));
    s.erase(std::find_if(s.rbegin(), s.rend(), not_space).base(), s.end());
    return s;
}

// Prompts and reads one trimmed line; nullopt at end of input.
std::optional<std::string> ask(std::istream& in, std::ostream& out, const char* prompt) {
    out << prompt << std::flush;
    std::string line;
    if (!std::getline(in, line)) {
        out << "\n";
        return std::nullopt;
    }
    return trim(line);
}

// Reads one subject after its code. nullopt at end of input (the partial subject is dropped).
std::optional<Subject> ask_subject(std::istream& in, std::ostream& out, std::string code) {
    Subject sub;
    sub.code = std::move(code);
    const auto title = ask(in, out, "  Title: ");
    if (!title) {
        return std::nullopt;
    }
    sub.title = *title;
    while (true) {
        const auto text = ask(in, out, "  Credits: ");
        if (!text) {
            return std::nullopt;
        }
        char* end = nullptr;
        const double v = std::strtod(text->c_str(), &end);
        if (text->empty() || end != text->c_str() + text->size() || !quarter_credits(v)) {
            out << "  Credits must be > 0 and a multiple of 0.25.\n";
        } else if (v > kMaxCredits) {
            out << "  Credits must be at most 100.\n";
        } else {
            sub.credits = v;
            break;
        }
    }
    while (true) {
        const auto text = ask(in, out, "  Grade (blank = remaining): ");
        if (!text) {
            return std::nullopt;
        }
        if (text->empty()) {
            break;
        }
        if (const auto canonical = canonical_grade(*text)) {
            sub.grade = std::string(*canonical);
            break;
        }
        out << "  Unknown grade. Use O, A+, A, B+, B, C, P, F or blank.\n";
    }
    return sub;
}

int cmd_new(const std::string& file, bool force, std::istream& in, std::ostream& out,
            std::ostream& err) {
    if (!force && std::filesystem::exists(file)) {
        err << file << " already exists; use --force to overwrite it\n";
        return kUsage;
    }
    Transcript t;
    std::set<std::string> remaining_codes;
    std::size_t subjects = 0;
    bool eof = false;
    while (!eof) {
        const auto name = ask(in, out, "Semester name (blank to finish): ");
        if (!name || name->empty()) {
            break;
        }
        Semester sem{*name, {}};
        while (true) {
            const auto code = ask(in, out, "  Course code (blank to end semester): ");
            if (!code) {
                eof = true;
                break;
            }
            if (code->empty()) {
                break;
            }
            auto sub = ask_subject(in, out, *code);
            if (!sub) {
                eof = true;
                break;
            }
            const std::string key = normalize_course_code(sub->code);
            if (!sub->grade && !remaining_codes.insert(key).second) {
                out << "  " << key
                    << " already has a remaining attempt in this transcript; subject not added.\n";
                continue;
            }
            sem.subjects.push_back(std::move(*sub));
        }
        if (!sem.subjects.empty()) {
            subjects += sem.subjects.size();
            t.semesters.push_back(std::move(sem));
        }
    }
    if (subjects == 0) {
        out << "Nothing entered; no file written.\n";
        return kUsage;
    }
    if (auto errors = validate(t); !errors.empty()) {
        return print_errors(errors, err);
    }
    std::string error;
    if (!save_transcript(file, t, error)) {
        err << error << "\n";
        return kInvalid;
    }
    out << "Saved " << file << " (" << t.semesters.size() << " semesters, " << subjects
        << " subjects).\n";
    return kOk;
}

} // namespace

int run_cli(const std::vector<std::string>& args, std::istream& in, std::ostream& out,
            std::ostream& err) {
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

    std::string out_file;
    auto* create = app.add_subcommand("new", "Enter semesters and subjects interactively");
    create->add_option("out", out_file, "Transcript JSON file to write")->required();
    bool force = false;
    create->add_flag("--force", force, "Overwrite the file if it already exists");

    std::vector<std::string> rest(args.begin() + (args.empty() ? 0 : 1), args.end());
    std::reverse(rest.begin(), rest.end()); // CLI11 expects the arguments reversed
    try {
        app.parse(rest);
    } catch (const CLI::ParseError& e) {
        const int code = app.exit(e, out, err);
        return code == 0 ? kOk : kUsage;
    }

    if (create->parsed()) {
        return cmd_new(out_file, force, in, out, err);
    }
    if (report->parsed()) {
        return cmd_report(file, as_json, out, err);
    }
    return cmd_predict(file, target, locks, as_json, out, err);
}

} // namespace cgpa
