// src/cpu_fingerprint.h — the ISA fingerprint of the running x86-64 CPU.
//
// `make` precompiles the runtime with -march=native and embeds the object in
// the driver together with the build machine's fingerprint; the driver uses
// that object only when the machine it runs on has the same fingerprint, so
// a copied binary never executes instructions its CPU lacks. Both sides call
// this function (tools/cpufp.cpp at build time, src/main.cpp at run time),
// which reads the CPU's feature flags with `cpuid` — the same on Linux and
// Windows, unlike /proc/cpuinfo.
#ifndef CSTAR_CPU_FINGERPRINT_H
#define CSTAR_CPU_FINGERPRINT_H

#include <string>

namespace cstar {

// Feature-flag registers (cpuid leaves 1, 7.0, 7.1 and 0x80000001, plus the
// OS-enabled state XCR0) as text. "" when cpuid is unavailable; the driver
// then never uses the embedded object.
std::string cpu_fingerprint();

}  // namespace cstar

#endif  // CSTAR_CPU_FINGERPRINT_H
