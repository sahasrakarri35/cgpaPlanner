#include "cgpa/solver.hpp"

#include "cgpa/scale.hpp"
#include "resolve.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace cgpa {
namespace {

struct FreeSubject {
    std::string code;
    std::int64_t cq{0};
    int floor{0}; // best existing points for a retake, else 0
};

// The target problem in exact integers. A total T (sum of cq * effective points over all
// counted subjects) meets the target when 100 * T >= t100 * C.
struct Problem {
    std::int64_t t100{0};
    std::int64_t C{0}; // quarter credits counted, each course once
    std::int64_t P{0}; // cq * points over fixed + locked subjects
    std::vector<FreeSubject> free;
};

std::optional<std::int64_t> target_hundredths(double target) {
    if (!std::isfinite(target) || target < 0.0 || target > 10.0) {
        return std::nullopt;
    }
    const double scaled = target * 100.0;
    const auto t100 = static_cast<std::int64_t>(std::llround(scaled));
    if (std::fabs(scaled - static_cast<double>(t100)) >= 1e-6) {
        return std::nullopt;
    }
    return t100;
}

std::variant<Problem, SolverError> build_problem(const Transcript& t, double target,
                                                 const std::map<std::string, std::string>& extra) {
    if (auto errors = validate(t); !errors.empty()) {
        return SolverError{std::move(errors)};
    }
    std::vector<std::string> errors;
    const auto t100 = target_hundredths(target);
    if (!t100) {
        errors.emplace_back("target must be between 0 and 10 with at most 2 decimals");
    }

    struct Remaining {
        std::string code;
        std::int64_t cq;
        std::optional<int> lock;
    };
    std::vector<Remaining> remaining;
    for (const Semester& sem : t.semesters) {
        for (const Subject& sub : sem.subjects) {
            if (!sub.grade) {
                std::optional<int> lock;
                if (sub.locked) {
                    lock = grade_points(*sub.locked);
                }
                remaining.push_back({normalize_course_code(sub.code), *quarter_credits(sub.credits), lock});
            }
        }
    }
    for (const auto& [raw_code, grade] : extra) {
        const std::string code = normalize_course_code(raw_code);
        auto it = std::find_if(remaining.begin(), remaining.end(),
                               [&](const Remaining& r) { return r.code == code; });
        if (it == remaining.end()) {
            errors.push_back("--lock " + code + ": no remaining subject with that code");
            continue;
        }
        const auto pts = grade_points(grade);
        if (!pts) {
            errors.push_back("--lock " + code + ": unknown grade " + grade);
            continue;
        }
        it->lock = pts;
    }
    if (!errors.empty()) {
        return SolverError{std::move(errors)};
    }

    Problem p;
    p.t100 = *t100;
    auto fixed = detail::best_graded_attempts(t);
    for (const Remaining& r : remaining) {
        int floor = 0;
        if (auto it = fixed.find(r.code); it != fixed.end()) {
            floor = it->second.points;
            fixed.erase(it);
        }
        p.C += r.cq;
        if (r.lock) {
            p.P += r.cq * std::max(floor, *r.lock);
        } else {
            p.free.push_back({r.code, r.cq, floor});
        }
    }
    for (const auto& [code, a] : fixed) {
        p.C += a.cq;
        p.P += a.cq * a.points;
    }
    return p;
}

} // namespace

std::string_view to_string(Verdict v) {
    switch (v) {
    case Verdict::AlreadyMet:
        return "Already met";
    case Verdict::Achievable:
        return "Achievable";
    case Verdict::Stretch:
        return "Stretch";
    case Verdict::Impossible:
        return "Impossible";
    }
    return "Impossible";
}

std::variant<SolverResult, SolverError>
solve_target(const Transcript& t, double target, const std::map<std::string, std::string>& extra_locks) {
    auto built = build_problem(t, target, extra_locks);
    if (auto* e = std::get_if<SolverError>(&built)) {
        return std::move(*e);
    }
    const Problem& p = std::get<Problem>(built);

    std::int64_t min_total = p.P;
    std::int64_t max_total = p.P;
    std::int64_t free_cq = 0;
    for (const FreeSubject& f : p.free) {
        min_total += f.cq * f.floor;
        max_total += f.cq * kMaxPoints;
        free_cq += f.cq;
    }

    SolverResult r;
    const auto C = static_cast<double>(p.C);
    r.min_cgpa = static_cast<double>(min_total) / C;
    r.max_cgpa = static_cast<double>(max_total) / C;
    const std::int64_t num = p.t100 * p.C - 100 * p.P;
    if (free_cq > 0) {
        r.required_average = static_cast<double>(num) / (100.0 * static_cast<double>(free_cq));
    }

    if (100 * min_total >= p.t100 * p.C) {
        r.verdict = Verdict::AlreadyMet;
        for (const FreeSubject& f : p.free) {
            r.suggested.push_back({f.code, std::string(grade_for_points(0))});
        }
        r.projected_cgpa = r.min_cgpa;
    } else if (100 * max_total < p.t100 * p.C) {
        r.verdict = Verdict::Impossible;
    } else {
        r.verdict = num >= 900 * free_cq ? Verdict::Stretch : Verdict::Achievable;
    }
    return r;
}

} // namespace cgpa
