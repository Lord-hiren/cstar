// ctypes.h — the C types of native interop declarations (SPEC §15.2).
// Shared by the semantic pass (which names are valid where) and codegen
// (the C spelling and the conversion each type uses).
#pragma once

#include <string>

namespace cstar {

enum class CTypeKind {
  Signed,    // int64_t and narrower: range-checked int
  Unsigned,  // uint32_t and narrower: range-checked int
  U64,       // uint64_t / size_t: int >= 0; a result above 2^63-1 raises
  F64,       // double
  F32,       // float
  Bool,      // bool
  Void,      // None: result only
  Text,      // const char* (12-02)
  Bytes,     // const uint8_t* + length (12-02)
  Buffer,    // uint8_t* + length (14-01)
  Ptr,       // void* (13-01)
};

struct CTypeInfo {
  const char* name;   // the cstar spelling (`i32`)
  const char* c_type; // the C spelling (`int32_t`)
  CTypeKind kind;
  const char* min;    // Signed/Unsigned: C expressions for the range
  const char* max;
};

// The §15.2 table; null when `name` is not a C type.
inline const CTypeInfo* find_ctype(const std::string& name) {
  static const CTypeInfo table[] = {
      {"int", "int64_t", CTypeKind::Signed, "INT64_MIN", "INT64_MAX"},
      {"i64", "int64_t", CTypeKind::Signed, "INT64_MIN", "INT64_MAX"},
      {"i32", "int32_t", CTypeKind::Signed, "INT32_MIN", "INT32_MAX"},
      {"i16", "int16_t", CTypeKind::Signed, "INT16_MIN", "INT16_MAX"},
      {"i8", "int8_t", CTypeKind::Signed, "INT8_MIN", "INT8_MAX"},
      {"u32", "uint32_t", CTypeKind::Unsigned, "0", "UINT32_MAX"},
      {"u16", "uint16_t", CTypeKind::Unsigned, "0", "UINT16_MAX"},
      {"u8", "uint8_t", CTypeKind::Unsigned, "0", "UINT8_MAX"},
      {"u64", "uint64_t", CTypeKind::U64, nullptr, nullptr},
      {"usize", "size_t", CTypeKind::U64, nullptr, nullptr},
      {"float", "double", CTypeKind::F64, nullptr, nullptr},
      {"f64", "double", CTypeKind::F64, nullptr, nullptr},
      {"f32", "float", CTypeKind::F32, nullptr, nullptr},
      {"bool", "bool", CTypeKind::Bool, nullptr, nullptr},
      {"None", "void", CTypeKind::Void, nullptr, nullptr},
      {"text", "const char*", CTypeKind::Text, nullptr, nullptr},
      {"bytes", "const uint8_t*", CTypeKind::Bytes, nullptr, nullptr},
      {"buffer", "uint8_t*", CTypeKind::Buffer, nullptr, nullptr},
      {"ptr", "void*", CTypeKind::Ptr, nullptr, nullptr},
  };
  for (const CTypeInfo& t : table)
    if (name == t.name) return &t;
  return nullptr;
}

// During 0.5 development: C types whose plan has not landed yet
// (SPEC §15 status note). text/bytes: 12-02; ptr: 13-01; buffer: 14-01.
inline bool ctype_not_supported_yet(CTypeKind k) {
  return k == CTypeKind::Text || k == CTypeKind::Bytes ||
         k == CTypeKind::Ptr || k == CTypeKind::Buffer;
}

// C11 keywords plus the <stdbool.h> macros: a parameter of a C function
// cannot be named by one (SPEC §15.3).
inline bool is_c_keyword(const std::string& w) {
  static const char* const kws[] = {
      "auto", "break", "case", "char", "const", "continue", "default", "do",
      "double", "else", "enum", "extern", "float", "for", "goto", "if",
      "inline", "int", "long", "register", "restrict", "return", "short",
      "signed", "sizeof", "static", "struct", "switch", "typedef", "union",
      "unsigned", "void", "volatile", "while", "_Alignas", "_Alignof",
      "_Atomic", "_Bool", "_Complex", "_Generic", "_Imaginary", "_Noreturn",
      "_Static_assert", "_Thread_local", "bool", "true", "false"};
  for (const char* k : kws)
    if (w == k) return true;
  return false;
}

}  // namespace cstar
