// src/manager.h — the background-program commands of the `cstar` driver:
// start, stop, restart, delete, list and logs (SPEC §10.1).
#ifndef CSTAR_MANAGER_H
#define CSTAR_MANAGER_H

#include <string>
#include <vector>

namespace cstar {

// What the commands need from the driver (src/main.cpp).
struct ManagerHooks {
  // Compiles a source file to an executable; 0, or 1 after a message.
  int (*build)(const std::string& source, const std::string& out);
  // Prints the message and the usage; 2.
  int (*usage_error)(const std::string& message);
  // The usage error for a path that is not a `.cst` file; 2.
  int (*source_path_error)(const std::string& path);
  const char* default_entry;
};

bool is_manager_command(const std::string& word);
// `args` begins with the command word. The process's exit code.
int manager_main(const std::vector<std::string>& args, const ManagerHooks& hooks);

}  // namespace cstar

#endif  // CSTAR_MANAGER_H
