#pragma once

#include "cgpa/model.hpp"

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace cgpa {

enum class Verdict { AlreadyMet, Achievable, Stretch, Impossible };

// "Already met", "Achievable", "Stretch", "Impossible"
std::string_view to_string(Verdict v);

struct Suggestion {
    std::string course_code; // normalized
    std::string grade;       // canonical
};

struct SolverResult {
    Verdict verdict{Verdict::Impossible};
    double min_cgpa{0};
    double max_cgpa{0};
    std::optional<double> required_average; // never negative; nullopt when no free credits
    std::vector<Suggestion> suggested;      // free subjects in input order; empty for Impossible
    std::optional<double> projected_cgpa;   // nullopt for Impossible
};

struct SolverError {
    std::vector<std::string> messages;
};

// Grades needed in the remaining (ungraded, unlocked) subjects to reach target_cgpa.
// extra_locks maps a course code (any case) to a grade and adds to / overrides Subject::locked.
std::variant<SolverResult, SolverError>
solve_target(const Transcript& t, double target,
             const std::map<std::string, std::string>& extra_locks = {});

} // namespace cgpa
