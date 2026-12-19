#pragma once

#include <iosfwd>
#include <string>
#include <vector>

namespace cgpa {

// Runs the cgpa command line. args[0] is the program name. Returns the exit code:
// 0 ok, 1 usage error, 2 validation or JSON error.
int run_cli(const std::vector<std::string>& args, std::istream& in, std::ostream& out,
            std::ostream& err);

} // namespace cgpa
