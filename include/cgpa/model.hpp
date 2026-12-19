#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace cgpa {

struct Subject {
    std::string code;
    std::string title;
    double credits{0.0};
    std::optional<std::string> grade;  // nullopt = remaining (ungraded)
    std::optional<std::string> locked; // only when grade is nullopt
};

struct Semester {
    std::string name;
    std::vector<Subject> subjects;
};

struct Transcript {
    std::vector<Semester> semesters; // chronological order
};

// Largest credit value accepted for one subject.
inline constexpr double kMaxCredits = 100.0;

// Credits as whole quarter-credits (4.0 -> 16). nullopt unless > 0 and a multiple of 0.25.
std::optional<std::int64_t> quarter_credits(double credits);

// Course code key: trimmed and uppercased.
std::string normalize_course_code(std::string_view code);

// Every problem in the transcript as "<path>: <reason>". Empty means valid.
std::vector<std::string> validate(const Transcript& t);

} // namespace cgpa
