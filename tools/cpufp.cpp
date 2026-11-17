// tools/cpufp.cpp — prints the build machine's CPU fingerprint
// (src/cpu_fingerprint.h). `make` stores it next to the precompiled runtime
// object as build/cstar_rt.cpu, and the driver compares it with the running
// machine's before using that object.
#include <cstdio>

#include "cpu_fingerprint.h"

int main() {
  std::printf("%s\n", cstar::cpu_fingerprint().c_str());
  return 0;
}
