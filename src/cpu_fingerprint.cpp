// src/cpu_fingerprint.cpp — see cpu_fingerprint.h.
#include "cpu_fingerprint.h"

#include <cstdio>

#if defined(__x86_64__) || defined(__i386__)
#include <cpuid.h>
#endif

namespace cstar {

#if defined(__x86_64__) || defined(__i386__)

namespace {

// XCR0: which register states (SSE, AVX, AVX-512, ...) the OS saves and
// restores. -march=native code may use a feature only if the OS enables it.
unsigned long long read_xcr0() {
  unsigned int eax = 0, edx = 0;
  __asm__ volatile("xgetbv" : "=a"(eax), "=d"(edx) : "c"(0));
  return (static_cast<unsigned long long>(edx) << 32) | eax;
}

}  // namespace

std::string cpu_fingerprint() {
  unsigned int a = 0, b = 0, c = 0, d = 0;
  const unsigned int max_leaf = __get_cpuid_max(0, nullptr);
  if (max_leaf < 1) return std::string();

  // Leaf 1: the classic feature flags. Bit 31 of ECX only says "running
  // under a hypervisor" — not an ISA feature — so it is masked out: the
  // same CPU gives the same fingerprint inside and outside a VM.
  __cpuid(1, a, b, c, d);
  const unsigned int l1_ecx = c & ~(1u << 31);
  const unsigned int l1_edx = d;

  // Leaf 7: the extended feature flags (AVX2, AVX-512, ...).
  unsigned int l7_ebx = 0, l7_ecx = 0, l7_edx = 0, l71_eax = 0;
  if (max_leaf >= 7) {
    __cpuid_count(7, 0, a, b, c, d);
    const unsigned int l7_subleaves = a;
    l7_ebx = b;
    l7_ecx = c;
    l7_edx = d;
    if (l7_subleaves >= 1) {
      __cpuid_count(7, 1, a, b, c, d);
      l71_eax = a;
    }
  }

  // Leaf 0x80000001: the AMD-defined extended flags (LZCNT, SSE4a, ...).
  unsigned int e1_ecx = 0, e1_edx = 0;
  // clang 15 and older declare __get_cpuid_max as returning int, newer
  // compilers unsigned int; the cast keeps -Wsign-compare quiet on both.
  if (static_cast<unsigned int>(__get_cpuid_max(0x80000000u, nullptr)) >= 0x80000001u) {
    __cpuid(0x80000001u, a, b, c, d);
    e1_ecx = c;
    e1_edx = d;
  }

  const unsigned long long xcr0 = (l1_ecx & (1u << 27)) ? read_xcr0() : 0;

  char buf[160];
  std::snprintf(buf, sizeof buf,
                "cpuid:1=%08x.%08x:7=%08x.%08x.%08x:7.1=%08x:x1=%08x.%08x:"
                "xcr0=%llx",
                l1_ecx, l1_edx, l7_ebx, l7_ecx, l7_edx, l71_eax, e1_ecx,
                e1_edx, xcr0);
  return std::string(buf);
}

#else

std::string cpu_fingerprint() { return std::string(); }

#endif

}  // namespace cstar
