#pragma once

#include <optional>
#include <span>
#include <string_view>

namespace cgpa {

struct Grade {
    std::string_view code;
    int points;
};

inline constexpr int kMaxPoints = 10;

// The CBCS 10-point scale, lowest grade first: F, P, C, B, B+, A, A+, O.
std::span<const Grade> grades_ascending();

// Points for a grade code; trims whitespace and ignores case. nullopt if unknown.
std::optional<int> grade_points(std::string_view code);

// Canonical spelling of a grade code (" a+ " -> "A+"). nullopt if unknown.
std::optional<std::string_view> canonical_grade(std::string_view code);

// Grade code with exactly these points. Precondition: points is on the scale.
std::string_view grade_for_points(int points);

} // namespace cgpa
