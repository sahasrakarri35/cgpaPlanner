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

// Fixed-size bit set over totals 0..size-1, with shift-or for subset-sum reachability.
class Bits {
public:
    explicit Bits(std::size_t size) : words_((size + 63) / 64, 0), size_(size) {}
    void set(std::size_t i) { words_[i / 64] |= std::uint64_t{1} << (i % 64); }
    [[nodiscard]] bool test(std::size_t i) const {
        return i < size_ && ((words_[i / 64] >> (i % 64)) & 1U) != 0;
    }
    // this |= (src << k), truncated to size.
    void or_shifted(const Bits& src, std::size_t k) {
        const std::size_t word_shift = k / 64;
        const std::size_t bit_shift = k % 64;
        for (std::size_t w = words_.size(); w-- > word_shift;) {
            const std::size_t from = w - word_shift;
            std::uint64_t v = src.words_[from] << bit_shift;
            if (bit_shift != 0 && from > 0) {
                v |= src.words_[from - 1] >> (64 - bit_shift);
            }
            words_[w] |= v;
        }
        if (const std::size_t extra = words_.size() * 64 - size_; extra != 0) {
            words_.back() &= ~std::uint64_t{0} >> extra;
        }
    }

private:
    std::vector<std::uint64_t> words_;
    std::size_t size_;
};

struct Choice {
    int eff;    // effective points
    int chosen; // grade points to suggest
};

// reach[i]: totals that subjects i..n-1 can add using only effective values in [lo, hi].
std::vector<Bits> reachability(const std::vector<FreeSubject>& free,
                               const std::vector<std::vector<Choice>>& domains, std::size_t width,
                               int lo, int hi) {
    const std::size_t n = free.size();
    std::vector<Bits> reach(n + 1, Bits(width));
    reach[n].set(0);
    for (std::size_t i = n; i-- > 0;) {
        for (const Choice& c : domains[i]) {
            if (c.eff >= lo && c.eff <= hi) {
                reach[i].or_shifted(reach[i + 1], static_cast<std::size_t>(free[i].cq * c.eff));
            }
        }
    }
    return reach;
}

// Exact choice of grades for the free subjects, by the objective in the design doc:
//  1. least free total >= need;
//  2. least spread (max - min) of effective points;
//  3. lexicographically smallest effective points in input order (each effective value maps to
//     one suggested grade: the floor maps to F, the lowest grade that leaves a retake unchanged).
// (1) comes from subset-sum reachability. For (2), the least spread is the narrowest window
// [lo, hi] of effective values that can still hit that total exactly. For (3), within each such
// window, pick the lowest value per subject that can still finish exactly; keep the smallest.
std::vector<int> solve_dp(const std::vector<FreeSubject>& free, std::int64_t need) {
    const std::size_t n = free.size();
    std::vector<std::vector<Choice>> domains(n);
    std::int64_t max_total = 0;
    for (std::size_t i = 0; i < n; ++i) {
        domains[i].push_back({free[i].floor, 0});
        for (const Grade& g : grades_ascending()) {
            if (g.points > free[i].floor) {
                domains[i].push_back({g.points, g.points});
            }
        }
        max_total += free[i].cq * kMaxPoints;
    }
    const auto width = static_cast<std::size_t>(max_total) + 1;

    const std::vector<Bits> any = reachability(free, domains, width, 0, kMaxPoints);
    std::size_t target = width;
    for (auto s = static_cast<std::size_t>(std::max<std::int64_t>(need, 0)); s < width; ++s) {
        if (any[0].test(s)) {
            target = s;
            break;
        }
    }
    if (target == width) {
        return {};
    }

    for (int spread = 0; spread <= kMaxPoints; ++spread) {
        std::vector<int> best_effs, best_chosen;
        for (int lo = 0; lo + spread <= kMaxPoints; ++lo) {
            const std::vector<Bits> reach = reachability(free, domains, width, lo, lo + spread);
            if (!reach[0].test(target)) {
                continue;
            }
            std::vector<int> effs, chosen;
            std::size_t left = target;
            for (std::size_t i = 0; i < n; ++i) {
                for (const Choice& c : domains[i]) { // ascending effective value
                    const auto step = static_cast<std::size_t>(free[i].cq * c.eff);
                    if (c.eff >= lo && c.eff <= lo + spread && step <= left &&
                        reach[i + 1].test(left - step)) {
                        effs.push_back(c.eff);
                        chosen.push_back(c.chosen);
                        left -= step;
                        break;
                    }
                }
            }
            if (best_effs.empty() || effs < best_effs) {
                best_effs = std::move(effs);
                best_chosen = std::move(chosen);
            }
        }
        if (!best_effs.empty()) {
            return best_chosen;
        }
    }
    return {};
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
        // Fixed and locked points alone may already exceed the target: then nothing is needed.
        r.required_average = static_cast<double>(std::max<std::int64_t>(num, 0)) /
                             (100.0 * static_cast<double>(free_cq));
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
