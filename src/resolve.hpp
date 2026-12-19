#pragma once
// Internal: keep-highest retake resolution shared by the GPA engine and the solver.

#include "cgpa/model.hpp"
#include "cgpa/scale.hpp"

#include <cstdint>
#include <map>
#include <string>

namespace cgpa::detail {

struct Attempt {
    std::int64_t cq{0}; // quarter credits
    int points{0};
};

// Best graded attempt per normalized course code: highest points, ties to the later attempt.
// Assumes the transcript is valid.
inline std::map<std::string, Attempt> best_graded_attempts(const Transcript& t) {
    std::map<std::string, Attempt> best;
    for (const Semester& sem : t.semesters) {
        for (const Subject& sub : sem.subjects) {
            if (!sub.grade) {
                continue;
            }
            const Attempt a{*quarter_credits(sub.credits), *grade_points(*sub.grade)};
            const std::string code = normalize_course_code(sub.code);
            auto it = best.find(code);
            if (it == best.end()) {
                best.emplace(code, a);
            } else if (a.points >= it->second.points) {
                it->second = a;
            }
        }
    }
    return best;
}

} // namespace cgpa::detail
