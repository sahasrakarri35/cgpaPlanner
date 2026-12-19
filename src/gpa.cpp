#include "cgpa/gpa.hpp"

#include "resolve.hpp"

#include <cmath>
#include <cstdio>

namespace cgpa {

std::optional<double> sgpa(const Semester& s) {
    std::int64_t weighted = 0;
    std::int64_t credits = 0;
    for (const Subject& sub : s.subjects) {
        if (!sub.grade) {
            continue;
        }
        const std::int64_t cq = *quarter_credits(sub.credits);
        weighted += cq * *grade_points(*sub.grade);
        credits += cq;
    }
    if (credits == 0) {
        return std::nullopt;
    }
    return static_cast<double>(weighted) / static_cast<double>(credits);
}

std::optional<double> cgpa(const Transcript& t) {
    std::int64_t weighted = 0;
    std::int64_t credits = 0;
    for (const auto& [code, a] : detail::best_graded_attempts(t)) {
        weighted += a.cq * a.points;
        credits += a.cq;
    }
    if (credits == 0) {
        return std::nullopt;
    }
    return static_cast<double>(weighted) / static_cast<double>(credits);
}

CreditSummary credit_summary(const Transcript& t) {
    std::int64_t attempted = 0;
    for (const Semester& sem : t.semesters) {
        for (const Subject& sub : sem.subjects) {
            if (sub.grade) {
                attempted += *quarter_credits(sub.credits);
            }
        }
    }
    std::int64_t earned = 0;
    std::int64_t gpa_credits = 0;
    for (const auto& [code, a] : detail::best_graded_attempts(t)) {
        gpa_credits += a.cq;
        if (a.points > 0) {
            earned += a.cq;
        }
    }
    return CreditSummary{static_cast<double>(attempted) / 4.0, static_cast<double>(earned) / 4.0,
                         static_cast<double>(gpa_credits) / 4.0};
}

namespace {
std::string two_decimals(double v) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.2f", v);
    return buf;
}
} // namespace

std::string format_gpa(std::optional<double> v) {
    return v ? two_decimals(std::floor(*v * 100.0 + 0.5 + 1e-9) / 100.0) : "n/a";
}

std::string format_gpa_down(double v) { return two_decimals(std::floor(v * 100.0 + 1e-9) / 100.0); }

} // namespace cgpa
