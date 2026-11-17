// src/sha256.h — SHA-256 (FIPS 180-4), used for the run-cache key.
//
// Built in so the driver needs no external hashing tool (it used to pipe
// the key material to `sha256sum`). The digest is the standard one: for the
// same bytes it equals `sha256sum`'s, as tests/unit/sha256_test.cpp checks.
#ifndef CSTAR_SHA256_H
#define CSTAR_SHA256_H

#include <cstddef>
#include <cstdint>
#include <string>

namespace cstar {

class Sha256 {
 public:
  Sha256();
  // Feed more bytes; may be called any number of times.
  void update(const void* data, std::size_t len);
  // Finish and return the digest as 64 lowercase hex digits. The object
  // must not be updated afterwards.
  std::string hex_digest();

 private:
  void compress(const unsigned char* block);

  std::uint32_t h_[8];
  unsigned char buf_[64];
  std::size_t buf_len_ = 0;
  std::uint64_t total_len_ = 0;  // bytes fed so far
};

// One-shot helper: SHA-256 of `data` as 64 lowercase hex digits.
std::string sha256_hex(const std::string& data);

}  // namespace cstar

#endif  // CSTAR_SHA256_H
