#include "cgpa/scale.hpp"
#include "cgpa/solver.hpp"

#include "fixtures.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <map>
#include <random>

using namespace cgpa;
using test_fixtures::graded;
using test_fixtures::remaining;
using test_fixtures::sample_transcript;

namespace {

SolverResult ok(const std::variant<SolverResult, SolverError>& r) {
    EXPECT_TRUE(std::holds_alternative<SolverResult>(r));
    return std::holds_alternative<SolverResult>(r) ? std::get<SolverResult>(r) : SolverResult{};
}

std::vector<std::pair<std::string, std::string>> pairs(const SolverResult& r) {
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& s : r.suggested) {
        out.emplace_back(s.course_code, s.grade);
    }
    return out;
}

using Pairs = std::vector<std::pair<std::string, std::string>>;

// Exhaustive reference: tries every grade for every free subject and applies the same
// objective: least total >= need, then least spread of effective points, then the
// lexicographically smallest effective points, then the lowest chosen grades.
struct BruteForce {
    bool feasible{false};
    bool all_f_meets{false};
    Pairs best;
};

BruteForce brute_force(const Transcript& t, double target) {
    const auto t100 = static_cast<std::int64_t>(std::llround(target * 100));
    std::map<std::string, std::pair<std::int64_t, int>> graded_best; // code -> (cq, pts)
    std::vector<const Subject*> rem;
    for (const auto& sem : t.semesters) {
        for (const auto& s : sem.subjects) {
            if (!s.grade) {
                rem.push_back(&s);
                continue;
            }
            const auto cq = std::llround(s.credits * 4);
            const int pts = *grade_points(*s.grade);
            auto it = graded_best.find(s.code);
            if (it == graded_best.end() || pts >= it->second.second) {
                graded_best[s.code] = {cq, pts};
            }
        }
    }
    std::int64_t C = 0, P = 0;
    struct Free {
        std::string code;
        std::int64_t cq;
        int floor;
    };
    std::vector<Free> free;
    for (const Subject* s : rem) {
        int floor = 0;
        if (auto it = graded_best.find(s->code); it != graded_best.end()) {
            floor = it->second.second;
            graded_best.erase(it);
        }
        const auto cq = std::llround(s->credits * 4);
        C += cq;
        if (s->locked) {
            P += cq * std::max(floor, *grade_points(*s->locked));
        } else {
            free.push_back({s->code, cq, floor});
        }
    }
    for (const auto& [code, a] : graded_best) {
        C += a.first;
        P += a.first * a.second;
    }

    const auto grades = grades_ascending();
    BruteForce out;
    std::int64_t best_total = -1;
    int best_spread = 0;
    std::vector<int> best_effs, best_chosen;
    const std::size_t k = free.size();
    std::vector<std::size_t> idx(k, 0);
    while (true) {
        std::int64_t total = P;
        std::vector<int> effs(k), chosen(k);
        for (std::size_t i = 0; i < k; ++i) {
            chosen[i] = grades[idx[i]].points;
            effs[i] = std::max(free[i].floor, chosen[i]);
            total += free[i].cq * effs[i];
        }
        const bool all_f = std::all_of(idx.begin(), idx.end(), [](std::size_t v) { return v == 0; });
        if (100 * total >= t100 * C) {
            if (all_f) {
                out.all_f_meets = true;
            }
            const int spread = k ? *std::max_element(effs.begin(), effs.end()) -
                                       *std::min_element(effs.begin(), effs.end())
                                 : 0;
            const bool better =
                best_total < 0 || total < best_total ||
                (total == best_total &&
                 (spread < best_spread ||
                  (spread == best_spread &&
                   (effs < best_effs || (effs == best_effs && chosen < best_chosen)))));
            if (better) {
                best_total = total;
                best_spread = spread;
                best_effs = effs;
                best_chosen = chosen;
            }
        }
        std::size_t pos = 0;
        while (pos < k && ++idx[pos] == grades.size()) {
            idx[pos++] = 0;
        }
        if (pos == k) {
            break;
        }
    }
    out.feasible = best_total >= 0;
    for (std::size_t i = 0; out.feasible && i < k; ++i) {
        out.best.emplace_back(free[i].code, std::string(grade_for_points(best_chosen[i])));
    }
    return out;
}

} // namespace

TEST(SolverDp, SampleSuggestsLeastOvershoot) {
    const auto r = ok(solve_target(sample_transcript(), 7.5));
    EXPECT_EQ(pairs(r), (Pairs{{"CS301", "A+"}, {"CS302", "A"}}));
    ASSERT_TRUE(r.projected_cgpa);
    EXPECT_NEAR(*r.projected_cgpa, 1352.0 / 180, 1e-9);
}

TEST(SolverDp, SampleStretchNeedsTopGrades) {
    const auto r = ok(solve_target(sample_transcript(), 7.7));
    EXPECT_EQ(pairs(r), (Pairs{{"CS301", "O"}, {"CS302", "O"}}));
}

TEST(SolverDp, PrefersEvenGrades) {
    Transcript t{{Semester{"S", {remaining("S1", "t", 4), remaining("S2", "t", 4)}}}};
    const auto r = ok(solve_target(t, 8.0));
    EXPECT_EQ(pairs(r), (Pairs{{"S1", "A"}, {"S2", "A"}}));
}

TEST(SolverDp, RetakeSuggestsGradeAboveFloor) {
    Transcript t{{Semester{"Sem 1", {graded("CS101", "t", 4, "C")}},
                  Semester{"Sem 2", {remaining("CS101", "t", 4)}}}};
    const auto r = ok(solve_target(t, 8.0));
    EXPECT_EQ(pairs(r), (Pairs{{"CS101", "A"}}));
}

TEST(SolverDp, MatchesBruteForce) {
    std::mt19937 rng(42);
    const double credit_choices[] = {0.5, 1, 1.5, 3, 3.5, 4, 4.5};
    const auto grades = grades_ascending();
    auto pick = [&](int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); };

    for (int iter = 0; iter < 300; ++iter) {
        Transcript t;
        t.semesters.push_back(Semester{"Done", {}});
        t.semesters.push_back(Semester{"Next", {}});
        const int n_graded = pick(4);
        const int n_remaining = 1 + pick(6);
        for (int i = 0; i < n_graded; ++i) {
            t.semesters[0].subjects.push_back(graded("G" + std::to_string(i), "t", credit_choices[pick(7)],
                                                     std::string(grades[pick(8)].code)));
        }
        std::vector<bool> reused(static_cast<std::size_t>(n_graded), false);
        for (int i = 0; i < n_remaining; ++i) {
            Subject s = remaining("R" + std::to_string(i), "t", credit_choices[pick(7)]);
            if (n_graded > 0 && pick(5) == 0) {
                const int g = pick(n_graded);
                if (!reused[static_cast<std::size_t>(g)]) {
                    reused[static_cast<std::size_t>(g)] = true;
                    s.code = t.semesters[0].subjects[static_cast<std::size_t>(g)].code;
                    s.credits = t.semesters[0].subjects[static_cast<std::size_t>(g)].credits;
                }
            }
            if (pick(5) == 0) {
                s.locked = std::string(grades[pick(8)].code);
            }
            t.semesters[1].subjects.push_back(std::move(s));
        }
        const double target = static_cast<double>(pick(1001)) / 100.0;

        const auto r = ok(solve_target(t, target));
        const auto ref = brute_force(t, target);
        SCOPED_TRACE("iteration " + std::to_string(iter) + ", target " + std::to_string(target));
        switch (r.verdict) {
        case Verdict::Achievable:
        case Verdict::Stretch:
            EXPECT_EQ(pairs(r), ref.best);
            break;
        case Verdict::Impossible:
            EXPECT_FALSE(ref.feasible);
            break;
        case Verdict::AlreadyMet:
            EXPECT_TRUE(ref.all_f_meets);
            break;
        }
    }
}

TEST(SolverDp, ThirtyRemainingSubjectsIsFast) {
    // The design promises an instant answer up to 30 remaining subjects.
    Transcript t;
    t.semesters.push_back(Semester{"Done", {}});
    t.semesters.push_back(Semester{"Next", {}});
    const double credits[] = {1.5, 3, 3.5, 4, 4.5};
    const char* grades[] = {"A", "B", "C", "O"};
    for (int i = 0; i < 20; ++i) {
        t.semesters[0].subjects.push_back(graded("G" + std::to_string(i), "t", credits[i % 5], grades[i % 4]));
    }
    for (int i = 0; i < 30; ++i) {
        t.semesters[1].subjects.push_back(remaining("R" + std::to_string(i), "t", credits[(i * 3) % 5]));
    }
    const auto start = std::chrono::steady_clock::now();
    const auto r = ok(solve_target(t, 8.5));
    const auto elapsed = std::chrono::steady_clock::now() - start;
    EXPECT_TRUE(r.verdict == Verdict::Achievable || r.verdict == Verdict::Stretch);
    EXPECT_EQ(r.suggested.size(), 30u);
    EXPECT_LT(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count(), 500);
}
