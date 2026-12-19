#include "cgpa/solver.hpp"

#include "cgpa/scale.hpp"
#include "resolve.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <tuple>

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

struct DpEntry {
    std::vector<int> effs;   // effective points per free subject so far
    std::vector<int> chosen; // grade points to suggest per free subject so far
};

bool lex_better(const DpEntry& a, const DpEntry& b) {
    return a.effs < b.effs || (a.effs == b.effs && a.chosen < b.chosen);
}

// Exact search for the free-subject grades: least free total >= need, then the least spread
// of effective points, then the lexicographically smallest effective points (input order),
// then the lowest chosen grades. The state keeps (total, lo, hi) because spread is not
// decomposable; within a state the lexicographic order is preserved by extension.
std::vector<int> solve_dp(const std::vector<FreeSubject>& free, std::int64_t need) {
    using Key = std::tuple<std::int64_t, int, int>;
    std::map<Key, DpEntry> layer{{Key{0, kMaxPoints + 1, -1}, DpEntry{}}};
    for (const FreeSubject& f : free) {
        // Effective values: the floor (suggest F, the lowest grade that leaves it unchanged)
        // and every grade above the floor.
        std::vector<std::pair<int, int>> domain{{f.floor, 0}};
        for (const Grade& g : grades_ascending()) {
            if (g.points > f.floor) {
                domain.emplace_back(g.points, g.points);
            }
        }
        std::map<Key, DpEntry> next;
        for (const auto& [key, entry] : layer) {
            const auto [total, lo, hi] = key;
            for (const auto& [eff, chosen] : domain) {
                DpEntry cand = entry;
                cand.effs.push_back(eff);
                cand.chosen.push_back(chosen);
                const Key k{total + f.cq * eff, std::min(lo, eff), std::max(hi, eff)};
                auto it = next.find(k);
                if (it == next.end()) {
                    next.emplace(k, std::move(cand));
                } else if (lex_better(cand, it->second)) {
                    it->second = std::move(cand);
                }
            }
        }
        layer = std::move(next);
    }

    const DpEntry* best = nullptr;
    std::int64_t best_total = 0;
    int best_spread = 0;
    for (const auto& [key, entry] : layer) {
        const auto [total, lo, hi] = key;
        if (total < need) {
            continue;
        }
        const int spread = hi - lo;
        if (best == nullptr || total < best_total ||
            (total == best_total &&
             (spread < best_spread || (spread == best_spread && lex_better(entry, *best))))) {
            best = &entry;
            best_total = total;
            best_spread = spread;
        }
    }
    return best ? best->chosen : std::vector<int>{};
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
        const std::int64_t need = (num + 99) / 100; // num > 0 here
        const std::vector<int> chosen = solve_dp(p.free, need);
        std::int64_t free_total = 0;
        for (std::size_t i = 0; i < p.free.size(); ++i) {
            r.suggested.push_back({p.free[i].code, std::string(grade_for_points(chosen[i]))});
            free_total += p.free[i].cq * std::max(p.free[i].floor, chosen[i]);
        }
        r.projected_cgpa = static_cast<double>(p.P + free_total) / C;
    }
    return r;
}

} // namespace cgpa
