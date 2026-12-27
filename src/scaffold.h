// scaffold.h — `cstar new` (SPEC §16.11): the first files of a program or a
// package.
#pragma once

#include <string>
#include <vector>

namespace cstar {

struct NewRequest {
  std::string folder;
  std::string package;  // its name; empty for a program
};

// "" or what is wrong with the arguments.
std::string parse_new(const std::vector<std::string>& args, NewRequest& out);

// `cstar new`; the exit code.
int new_main(const NewRequest& request);

}  // namespace cstar
