#include "cgpa/json_io.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

namespace cgpa {
namespace {

using nlohmann::json;

// Reads one subject, recording "<path>: <problem>" for each structural error.
class Reader {
public:
    std::vector<std::string> errors;

    std::optional<std::string> string_field(const json& obj, const char* key, const std::string& path,
                                            bool required) {
        const auto it = obj.find(key);
        if (it == obj.end() || it->is_null()) {
            if (required) {
                errors.push_back(path + "." + key + ": missing");
            }
            return std::nullopt;
        }
        if (!it->is_string()) {
            errors.push_back(path + "." + key + ": expected string");
            return std::nullopt;
        }
        return it->get<std::string>();
    }

    std::optional<double> number_field(const json& obj, const char* key, const std::string& path) {
        const auto it = obj.find(key);
        if (it == obj.end() || it->is_null()) {
            errors.push_back(path + "." + key + ": missing");
            return std::nullopt;
        }
        if (!it->is_number()) {
            errors.push_back(path + "." + key + ": expected number");
            return std::nullopt;
        }
        return it->get<double>();
    }

    const json* array_field(const json& obj, const char* key, const std::string& path) {
        const auto it = obj.find(key);
        const std::string where = path.empty() ? key : path + "." + key;
        if (it == obj.end()) {
            errors.push_back(where + ": missing");
            return nullptr;
        }
        if (!it->is_array()) {
            errors.push_back(where + ": expected array");
            return nullptr;
        }
        return &*it;
    }
};

} // namespace

LoadResult parse_transcript(std::string_view json_text) {
    json doc;
    try {
        doc = json::parse(json_text);
    } catch (const json::parse_error& e) {
        return LoadResult{std::nullopt, {std::string("invalid JSON: ") + e.what()}};
    }
    if (!doc.is_object()) {
        return LoadResult{std::nullopt, {"document: expected object"}};
    }

    Reader rd;
    Transcript t;
    if (const json* sems = rd.array_field(doc, "semesters", "")) {
        for (std::size_t i = 0; i < sems->size(); ++i) {
            const json& sj = (*sems)[i];
            const std::string sp = "semesters[" + std::to_string(i) + "]";
            if (!sj.is_object()) {
                rd.errors.push_back(sp + ": expected object");
                t.semesters.emplace_back(); // placeholder keeps later indices aligned
                continue;
            }
            Semester sem;
            sem.name = rd.string_field(sj, "name", sp, true).value_or("");
            if (const json* subs = rd.array_field(sj, "subjects", sp)) {
                for (std::size_t j = 0; j < subs->size(); ++j) {
                    const json& bj = (*subs)[j];
                    const std::string bp = sp + ".subjects[" + std::to_string(j) + "]";
                    if (!bj.is_object()) {
                        rd.errors.push_back(bp + ": expected object");
                        sem.subjects.emplace_back(); // placeholder keeps later indices aligned
                        continue;
                    }
                    Subject sub;
                    sub.code = rd.string_field(bj, "code", bp, true).value_or("");
                    sub.title = rd.string_field(bj, "title", bp, false).value_or("");
                    sub.credits = rd.number_field(bj, "credits", bp).value_or(0.0);
                    sub.grade = rd.string_field(bj, "grade", bp, false);
                    sub.locked = rd.string_field(bj, "locked", bp, false);
                    sem.subjects.push_back(std::move(sub));
                }
            }
            t.semesters.push_back(std::move(sem));
        }
    }
    // Report every problem at once: structural errors, then value errors from validate(),
    // skipping value errors on a field (or element) that already has a structural error.
    std::vector<std::string> errors = std::move(rd.errors);
    const std::size_t structural = errors.size();
    for (std::string& e : validate(t)) {
        const std::string path = e.substr(0, e.find(':'));
        const bool covered = std::any_of(errors.begin(), errors.begin() + static_cast<std::ptrdiff_t>(structural),
                                         [&](const std::string& s) {
                                             const std::string sp = s.substr(0, s.find(':'));
                                             return path.compare(0, sp.size(), sp) == 0;
                                         });
        const bool redundant = structural > 0 && e == "transcript has no subjects";
        if (!covered && !redundant) {
            errors.push_back(std::move(e));
        }
    }
    if (!errors.empty()) {
        return LoadResult{std::nullopt, std::move(errors)};
    }
    return LoadResult{std::move(t), {}};
}

LoadResult load_transcript(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return LoadResult{std::nullopt, {"cannot open " + path.string()}};
    }
    std::ostringstream buf;
    buf << in.rdbuf();
    return parse_transcript(buf.str());
}

std::string to_json_text(const Transcript& t) {
    nlohmann::ordered_json doc;
    doc["semesters"] = nlohmann::ordered_json::array();
    for (const Semester& sem : t.semesters) {
        nlohmann::ordered_json sj;
        sj["name"] = sem.name;
        sj["subjects"] = nlohmann::ordered_json::array();
        for (const Subject& sub : sem.subjects) {
            nlohmann::ordered_json bj;
            bj["code"] = sub.code;
            bj["title"] = sub.title;
            if (sub.credits == std::floor(sub.credits)) {
                bj["credits"] = static_cast<std::int64_t>(sub.credits);
            } else {
                bj["credits"] = sub.credits;
            }
            if (sub.grade) {
                bj["grade"] = *sub.grade;
            }
            if (sub.locked) {
                bj["locked"] = *sub.locked;
            }
            sj["subjects"].push_back(std::move(bj));
        }
        doc["semesters"].push_back(std::move(sj));
    }
    return doc.dump(2) + "\n";
}

bool save_transcript(const std::filesystem::path& path, const Transcript& t, std::string& error) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "cannot write " + path.string();
        return false;
    }
    out << to_json_text(t);
    out.close();
    if (!out) {
        error = "cannot write " + path.string();
        return false;
    }
    return true;
}

} // namespace cgpa
