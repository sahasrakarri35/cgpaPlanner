#include "cgpa/model.hpp"

#include "cgpa/scale.hpp"

#include <cctype>
#include <cmath>
#include <map>

namespace cgpa {

std::optional<std::int64_t> quarter_credits(double credits) {
    if (!std::isfinite(credits)) {
        return std::nullopt;
    }
    const double scaled = credits * 4.0;
    const auto q = static_cast<std::int64_t>(std::llround(scaled));
    if (q <= 0 || std::fabs(scaled - static_cast<double>(q)) >= 1e-9) {
        return std::nullopt;
    }
    return q;
}

std::string normalize_course_code(std::string_view code) {
    const auto is_space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    while (!code.empty() && is_space(code.front())) {
        code.remove_prefix(1);
    }
    while (!code.empty() && is_space(code.back())) {
        code.remove_suffix(1);
    }
    std::string out(code);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

std::vector<std::string> validate(const Transcript& t) {
    std::size_t subject_count = 0;
    for (const Semester& s : t.semesters) {
        subject_count += s.subjects.size();
    }
    if (subject_count == 0) {
        return {"transcript has no subjects"};
    }

    std::vector<std::string> errors;
    std::map<std::string, int> remaining_attempts;
    for (std::size_t i = 0; i < t.semesters.size(); ++i) {
        const Semester& sem = t.semesters[i];
        const std::string sem_path = "semesters[" + std::to_string(i) + "]";
        if (normalize_course_code(sem.name).empty()) {
            errors.push_back(sem_path + ".name: must not be empty");
        }
        for (std::size_t j = 0; j < sem.subjects.size(); ++j) {
            const Subject& sub = sem.subjects[j];
            const std::string path = sem_path + ".subjects[" + std::to_string(j) + "]";
            const std::string code = normalize_course_code(sub.code);
            if (code.empty()) {
                errors.push_back(path + ".code: must not be empty");
            }
            if (!quarter_credits(sub.credits)) {
                errors.push_back(path + ".credits: must be > 0 and a multiple of 0.25");
            } else if (sub.credits > kMaxCredits) {
                errors.push_back(path + ".credits: must be at most 100");
            }
            if (sub.grade && !grade_points(*sub.grade)) {
                errors.push_back(path + ".grade: unknown grade " + *sub.grade);
            }
            if (sub.locked) {
                if (sub.grade) {
                    errors.push_back(path + ".locked: only allowed on a subject without a grade");
                } else if (!grade_points(*sub.locked)) {
                    errors.push_back(path + ".locked: unknown grade " + *sub.locked);
                }
            }
            if (!sub.grade && !code.empty() && ++remaining_attempts[code] == 2) {
                errors.push_back("course " + code + ": more than one remaining attempt");
            }
        }
    }
    return errors;
}

} // namespace cgpa
