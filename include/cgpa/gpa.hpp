#pragma once

#include "cgpa/model.hpp"

#include <optional>
#include <string>

namespace cgpa {

struct CreditSummary {
    double attempted{0};   // every graded attempt
    double earned{0};      // resolved attempts with points > 0
    double gpa_credits{0}; // resolved attempts
};

// All functions assume validate() reports no errors.

// Credit-weighted GPA of the semester's graded subjects. nullopt if none are graded.
std::optional<double> sgpa(const Semester& s);

// Credit-weighted GPA across all semesters, keeping each course's highest grade
// (ties go to the later attempt). Never the mean of SGPAs. nullopt if nothing is graded.
std::optional<double> cgpa(const Transcript& t);

CreditSummary credit_summary(const Transcript& t);

// "7.25" (half-up, 2 decimals), or "n/a".
std::string format_gpa(std::optional<double> v);

// Like format_gpa but rounds down, for a value that must not look higher than it is.
std::string format_gpa_down(double v);

} // namespace cgpa
