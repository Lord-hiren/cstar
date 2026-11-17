// tests/unit/sha256_test.cpp — checks src/sha256.cpp, the built-in SHA-256
// that keys the run cache (SPEC §10, §11.6).
//
//   sha256_test              FIPS 180-4 vectors + streaming in uneven chunks
//   sha256_test --file PATH  print the digest of PATH (the harness compares
//                            it with `sha256sum` on random buffers)
//
// Built and run by tests/run_tests.sh (extra check sha256_builtin).
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "sha256.h"

namespace {

struct Vector {
  const char* name;
  std::string message;
  const char* digest;
};

int check(const char* name, const std::string& got, const char* want) {
  if (got == want) return 0;
  std::printf("FAIL %s: got %s, want %s\n", name, got.c_str(), want);
  return 1;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc == 3 && std::strcmp(argv[1], "--file") == 0) {
    std::ifstream in(argv[2], std::ios::binary);
    if (!in) {
      std::fprintf(stderr, "cannot read %s\n", argv[2]);
      return 2;
    }
    std::string data((std::istreambuf_iterator<char>(in)),
                     std::istreambuf_iterator<char>());
    std::printf("%s\n", cstar::sha256_hex(data).c_str());
    return 0;
  }

  const std::string million_a(1000000, 'a');
  const Vector vectors[] = {
      {"empty", "",
       "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"},
      {"abc", "abc",
       "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"},
      {"448-bit", "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq",
       "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1"},
      {"896-bit",
       "abcdefghbcdefghicdefghijdefghijkefghijklfghijklmghijklmnhijklmnoijklmnopj"
       "klmnopqklmnopqrlmnopqrsmnopqrstnopqrstu",
       "cf5b16a778af8380036ce59e7b0492370b249b11e8f07a51afac45037afee9d1"},
      {"one million 'a'", million_a,
       "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0"},
  };

  int failures = 0;
  int checks = 0;
  for (const Vector& v : vectors) {
    failures += check(v.name, cstar::sha256_hex(v.message), v.digest);
    ++checks;
  }

  // The same message fed in uneven chunks must give the same digest.
  for (std::size_t step = 1; step <= 130; step += 7) {
    cstar::Sha256 s;
    std::size_t off = 0, n = step;
    while (off < million_a.size()) {
      std::size_t take = std::min(n, million_a.size() - off);
      s.update(million_a.data() + off, take);
      off += take;
      n = n % 97 + 1;  // vary the chunk size as we go
    }
    failures += check("streamed one million 'a'", s.hex_digest(),
                      vectors[4].digest);
    ++checks;
  }

  if (failures != 0) return 1;
  std::printf("sha256: %d checks ok\n", checks);
  return 0;
}
