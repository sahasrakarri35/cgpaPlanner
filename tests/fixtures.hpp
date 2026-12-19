#pragma once

#include "cgpa/model.hpp"

namespace test_fixtures {

inline cgpa::Subject graded(std::string code, std::string title, double credits, std::string grade) {
    return cgpa::Subject{std::move(code), std::move(title), credits, std::move(grade), std::nullopt};
}

inline cgpa::Subject remaining(std::string code, std::string title, double credits,
                               std::optional<std::string> locked = std::nullopt) {
    return cgpa::Subject{std::move(code), std::move(title), credits, std::nullopt, std::move(locked)};
}

// Same data as examples/sample_transcript.json.
// SGPA: 7.44, 6.72, 6.730769, n/a. CGPA 264.5/36.5. Attempted 38, GPA 36.5, earned 36.5.
inline cgpa::Transcript sample_transcript() {
    return cgpa::Transcript{{
        cgpa::Semester{"Sem 1",
                       {graded("MA101", "Calculus", 4, "A"), graded("PH101", "Physics", 3, "B+"),
                        graded("CS101", "Programming", 4, "O"),
                        graded("HS101", "English", 1.5, "F")}},
        cgpa::Semester{"Sem 2",
                       {graded("MA102", "Linear Algebra", 4, "A+"), graded("CS102", "OOP", 4, "B"),
                        graded("EE101", "Circuits", 3, "C"), graded("HS101", "English", 1.5, "B")}},
        cgpa::Semester{"Sem 3",
                       {graded("CS201", "DSA", 4, "A"), graded("CS202", "DBMS", 3.5, "B+"),
                        graded("MA201", "Probability", 4, "P"),
                        graded("CS203", "DSA Lab", 1.5, "O")}},
        cgpa::Semester{"Sem 4",
                       {remaining("CS301", "Operating Systems", 4), remaining("CS302", "Networks", 3),
                        remaining("CS303", "Networks Lab", 1.5, "A+")}},
    }};
}

} // namespace test_fixtures
