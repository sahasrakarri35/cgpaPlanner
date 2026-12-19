#include "cgpa/scale.hpp"

#include <array>
#include <cctype>
#include <string>

namespace cgpa {
namespace {

constexpr std::array<Grade, 8> kGrades{{
    {"F", 0},
    {"P", 4},
    {"C", 5},
    {"B", 6},
    {"B+", 7},
    {"A", 8},
    {"A+", 9},
    {"O", 10},
}};

std::string normalize(std::string_view code) {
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

const Grade* find_grade(std::string_view code) {
    const std::string key = normalize(code);
    for (const Grade& g : kGrades) {
        if (g.code == key) {
            return &g;
        }
    }
    return nullptr;
}

} // namespace

std::span<const Grade> grades_ascending() { return kGrades; }

std::optional<int> grade_points(std::string_view code) {
    if (const Grade* g = find_grade(code)) {
        return g->points;
    }
    return std::nullopt;
}

std::optional<std::string_view> canonical_grade(std::string_view code) {
    if (const Grade* g = find_grade(code)) {
        return g->code;
    }
    return std::nullopt;
}

std::string_view grade_for_points(int points) {
    for (const Grade& g : kGrades) {
        if (g.points == points) {
            return g.code;
        }
    }
    return {};
}

} // namespace cgpa
