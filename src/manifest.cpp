// manifest.cpp — see manifest.h; the rules and messages are SPEC §16.2, §16.3.
#include "manifest.h"

#include <cstddef>
#include <cstdint>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "frontend.h"  // is_reserved_builtin

namespace cstar {
namespace {

constexpr std::size_t kMaxSize = 1024 * 1024;

struct Value {
  enum class Kind { Text, Bool, Table };
  Kind kind = Kind::Text;
  std::string text;
  bool boolean = false;
  SourceLoc loc;
  std::size_t begin = 0;  // offsets in the file
  std::size_t end = 0;
};

struct Entry {
  std::string key;
  SourceLoc loc;
  Value value;
  std::vector<Entry> table;  // the entries of a Kind::Table value
};

struct Section {
  std::vector<std::string> path;
  SourceLoc loc;
  std::vector<Entry> entries;
  std::size_t end = 0;  // offset after the line of the last entry or the header
};

bool is_key_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '_' || c == '-';
}

bool is_control(char c) {
  const unsigned char u = static_cast<unsigned char>(c);
  return (u < 0x20 && c != '\t') || u == 0x7f;
}

// The offset of the first byte that is not valid UTF-8, or npos.
std::size_t invalid_utf8(const std::string& s) {
  std::size_t i = 0;
  while (i < s.size()) {
    const unsigned char c = static_cast<unsigned char>(s[i]);
    std::size_t n = 0;
    unsigned lo = 0x80, hi = 0xBF;  // allowed range of the second byte
    if (c < 0x80) {
      ++i;
      continue;
    } else if (c >= 0xC2 && c <= 0xDF) {
      n = 1;
    } else if (c >= 0xE0 && c <= 0xEF) {
      n = 2;
      if (c == 0xE0) lo = 0xA0;
      if (c == 0xED) hi = 0x9F;  // no surrogates
    } else if (c >= 0xF0 && c <= 0xF4) {
      n = 3;
      if (c == 0xF0) lo = 0x90;
      if (c == 0xF4) hi = 0x8F;
    } else {
      return i;
    }
    if (i + n >= s.size()) return i;
    for (std::size_t k = 1; k <= n; ++k) {
      const unsigned char d = static_cast<unsigned char>(s[i + k]);
      if (d < lo || d > hi) return i;
      lo = 0x80;
      hi = 0xBF;
    }
    i += n + 1;
  }
  return std::string::npos;
}

void append_utf8(std::string& out, std::uint32_t cp) {
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

// ---- syntax -----------------------------------------------------------------

// Reads one line after another into sections. Stops at the first error, which
// is kept (not reported) so that the `cstar` key can be checked before it.
class Reader {
 public:
  Reader(const std::string& file, const std::string& src)
      : file_(file), src_(src) {}

  std::vector<Section> sections;  // [0]: keys before any section
  SourceLoc error_loc;
  std::string error;

  bool read() {
    sections.emplace_back();
    while (pos_ < src_.size()) {
      if (!read_line()) return false;
    }
    return true;
  }

  SourceLoc loc_at(std::size_t pos) const {
    SourceLoc loc;
    loc.file = file_;
    std::size_t start = 0;
    for (std::size_t i = 0; i < pos && i < src_.size(); ++i) {
      if (src_[i] == '\n') {
        ++loc.line;
        start = i + 1;
      }
    }
    loc.col = static_cast<int>(pos - start) + 1;
    return loc;
  }

 private:
  const std::string& file_;
  const std::string& src_;
  std::size_t pos_ = 0;
  int line_ = 1;
  std::size_t line_start_ = 0;

  SourceLoc here() const {
    SourceLoc loc;
    loc.file = file_;
    loc.line = line_;
    loc.col = static_cast<int>(pos_ - line_start_) + 1;
    return loc;
  }

  bool fail(const std::string& message) {
    error_loc = here();
    error = message;
    return false;
  }

  char peek() const { return pos_ < src_.size() ? src_[pos_] : '\n'; }

  bool at_eol() const {
    return pos_ >= src_.size() || src_[pos_] == '\n' ||
           (src_[pos_] == '\r' && pos_ + 1 < src_.size() &&
            src_[pos_ + 1] == '\n');
  }

  void skip_blanks() {
    while (pos_ < src_.size() && (src_[pos_] == ' ' || src_[pos_] == '\t'))
      ++pos_;
  }

  // An unexpected character: a control character gets its own message.
  bool unexpected(const std::string& message) {
    if (!at_eol() && is_control(peek()))
      return fail("control characters are not allowed");
    return fail(message);
  }

  std::string read_key() {
    const std::size_t start = pos_;
    while (pos_ < src_.size() && is_key_char(src_[pos_])) ++pos_;
    return src_.substr(start, pos_ - start);
  }

  bool end_line() {
    skip_blanks();
    if (peek() == '#' && !at_eol()) {
      while (!at_eol()) {
        if (is_control(src_[pos_]))
          return fail("control characters are not allowed");
        ++pos_;
      }
    }
    if (!at_eol()) return unexpected("expected the end of the line");
    if (pos_ < src_.size() && src_[pos_] == '\r') ++pos_;
    if (pos_ < src_.size()) ++pos_;
    ++line_;
    line_start_ = pos_;
    return true;
  }

  bool read_line() {
    skip_blanks();
    if (at_eol() || peek() == '#') return end_line();
    if (peek() == '[') return read_section();
    Entry e;
    e.loc = here();
    e.key = read_key();
    if (e.key.empty()) return unexpected("expected '[section]' or 'key = value'");
    if (!read_assignment(e, /*in_table=*/false)) return false;
    e.value.end = pos_;
    sections.back().entries.push_back(std::move(e));
    if (!end_line()) return false;
    sections.back().end = pos_;
    return true;
  }

  bool read_section() {
    Section s;
    s.loc = here();
    ++pos_;
    for (;;) {
      skip_blanks();
      std::string key = read_key();
      if (key.empty()) return unexpected("expected '[section]' or 'key = value'");
      s.path.push_back(std::move(key));
      skip_blanks();
      if (peek() != '.') break;
      ++pos_;
    }
    if (peek() != ']') return unexpected("expected ']' after the section name");
    ++pos_;
    sections.push_back(std::move(s));
    if (!end_line()) return false;
    sections.back().end = pos_;
    return true;
  }

  // The rest of `key = value`, after the key.
  bool read_assignment(Entry& e, bool in_table) {
    skip_blanks();
    if (peek() != '=') return unexpected("expected '=' after key '" + e.key + "'");
    ++pos_;
    skip_blanks();
    e.value.loc = here();
    e.value.begin = pos_;
    const char c = peek();
    if (c == '"' || c == '\'') return read_text(e.value.text);
    if (c == '{') {
      if (in_table) return fail("a table inside a table is not supported");
      e.value.kind = Value::Kind::Table;
      return read_table(e.table);
    }
    const std::string word = read_key();
    if (word == "true" || word == "false") {
      e.value.kind = Value::Kind::Bool;
      e.value.boolean = word == "true";
      return true;
    }
    pos_ -= word.size();
    return unexpected("expected text in quotes, true, false or { ... }");
  }

  bool read_table(std::vector<Entry>& table) {
    ++pos_;
    skip_blanks();
    if (peek() == '}') {
      ++pos_;
      return true;
    }
    for (;;) {
      skip_blanks();
      Entry e;
      e.loc = here();
      e.key = read_key();
      if (e.key.empty()) return unexpected("expected a key");
      if (!read_assignment(e, /*in_table=*/true)) return false;
      table.push_back(std::move(e));
      skip_blanks();
      if (peek() == '}') {
        ++pos_;
        return true;
      }
      if (peek() != ',') return unexpected("expected ',' or '}'");
      ++pos_;
    }
  }

  bool read_text(std::string& out) {
    const char quote = src_[pos_];
    if (src_.compare(pos_, 3, std::string(3, quote)) == 0)
      return fail("multi-line text is not supported");
    const std::size_t open = pos_;
    ++pos_;
    for (;;) {
      if (at_eol()) {
        pos_ = open;
        return fail("text is not closed on this line");
      }
      const char c = src_[pos_];
      if (is_control(c)) return fail("control characters are not allowed");
      if (c == quote) {
        ++pos_;
        return true;
      }
      if (c == '\\' && quote == '"') {
        if (!read_escape(out)) return fail("invalid escape in text");
        continue;
      }
      out.push_back(c);
      ++pos_;
    }
  }

  // Leaves pos_ at the backslash when it fails.
  bool read_escape(std::string& out) {
    const char c = pos_ + 1 < src_.size() ? src_[pos_ + 1] : '\n';
    std::size_t digits = 0;
    switch (c) {
      case 'b': out.push_back('\b'); break;
      case 't': out.push_back('\t'); break;
      case 'n': out.push_back('\n'); break;
      case 'f': out.push_back('\f'); break;
      case 'r': out.push_back('\r'); break;
      case '"': out.push_back('"'); break;
      case '\\': out.push_back('\\'); break;
      case 'u': digits = 4; break;
      case 'U': digits = 8; break;
      default: return false;
    }
    if (digits == 0) {
      pos_ += 2;
      return true;
    }
    if (pos_ + 2 + digits > src_.size()) return false;
    std::uint32_t cp = 0;
    for (std::size_t i = 0; i < digits; ++i) {
      const char h = src_[pos_ + 2 + i];
      std::uint32_t v = 0;
      if (h >= '0' && h <= '9') v = static_cast<std::uint32_t>(h - '0');
      else if (h >= 'a' && h <= 'f') v = static_cast<std::uint32_t>(h - 'a' + 10);
      else if (h >= 'A' && h <= 'F') v = static_cast<std::uint32_t>(h - 'A' + 10);
      else return false;
      cp = cp << 4 | v;
    }
    if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) return false;
    append_utf8(out, cp);
    pos_ += 2 + digits;
    return true;
  }
};

// ---- values -----------------------------------------------------------------

}  // namespace

std::vector<long> version_numbers(const std::string& s, std::size_t min) {
  std::vector<long> out;
  std::size_t i = 0;
  for (;;) {
    const std::size_t start = i;
    long n = 0;
    while (i < s.size() && s[i] >= '0' && s[i] <= '9' && i - start < 9)
      n = n * 10 + (s[i++] - '0');
    if (i == start || (s[start] == '0' && i - start > 1)) return {};
    out.push_back(n);
    if (i == s.size()) break;
    if (s[i] != '.' || out.size() == 3) return {};
    ++i;
  }
  if (out.size() < min) return {};
  return out;
}

static bool is_keyword(const std::string& s) {
  static const std::set<std::string> kWords = {
      "function", "main",   "return",  "if",       "elif",  "else",
      "for",      "while",  "break",   "continue", "switch", "case",
      "pass",     "and",    "or",      "not",      "global", "nonlocal",
      "try",      "except", "finally", "raise",    "as",     "class",
      "is",       "in",     "import",  "from"};
  return kWords.count(s) != 0;
}

bool is_device_name(const std::string& name) {
  std::string base = name.substr(0, name.find('.'));
  while (!base.empty() && base.back() == ' ') base.pop_back();
  static const std::set<std::string> kDevices = {"con",    "prn",     "aux",
                                                 "nul",    "conin$",  "conout$",
                                                 "clock$"};
  if (kDevices.count(base) != 0) return true;
  if (base.compare(0, 3, "com") != 0 && base.compare(0, 3, "lpt") != 0)
    return false;
  const std::string n = base.substr(3);
  return (n.size() == 1 && n[0] >= '0' && n[0] <= '9') || n == "\u00b9" ||
         n == "\u00b2" || n == "\u00b3";
}

bool is_package_name(const std::string& s) {
  if (s.empty() || s.size() > 64 || s[0] < 'a' || s[0] > 'z') return false;
  for (char c : s) {
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'))
      return false;
  }
  return !is_keyword(s) && !is_reserved_builtin(s) && !is_device_name(s);
}

bool is_commit(const std::string& s) {
  if (s.size() != 40 && s.size() != 64) return false;
  for (char c : s)
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  return true;
}

std::string check_git_url(const std::string& url) {
  const std::string bad = "invalid git URL '" + shown(url) + "'";
  for (char c : url)
    if (is_control(c) || c == ' ' || c == '\t') return bad;
  auto starts = [&](const char* s) { return url.rfind(s, 0) == 0; };
  if (starts("file://")) {
    return url.size() > 8 && url[7] == '/' ? std::string() : bad;
  }
  const bool https = starts("https://");
  if (https || starts("ssh://")) {
    std::string host = url.substr(https ? 8 : 6);
    const std::size_t slash = host.find('/');
    if (slash == std::string::npos || slash + 1 == host.size()) return bad;
    host.resize(slash);
    const std::size_t at = host.rfind('@');
    if (at != std::string::npos) {
      if (https) return "a git URL can't contain a user name or password";
      if (at == 0 || host[0] == '-' || host.find(':') < at) return bad;
      host.erase(0, at + 1);
    }
    return host.empty() || host[0] == '-' || host[0] == ':' ? bad
                                                            : std::string();
  }
  // user@host:path
  const std::size_t at = url.find('@');
  const std::size_t colon = url.find(':');
  if (at == std::string::npos || colon == std::string::npos || at == 0 ||
      colon < at + 2 || colon + 1 == url.size() || url[0] == '-' ||
      url[at + 1] == '-' || url[colon + 1] == '-' ||
      url.find('/') < colon || url.find("::") != std::string::npos)
    return bad;
  return std::string();
}

std::string shown(const std::string& s) {
  std::string out = s;
  for (char& c : out)
    if (is_control(c) || c == '\t') c = '?';
  return out;
}

bool is_valid_utf8(const std::string& s) {
  return invalid_utf8(s) == std::string::npos;
}

namespace {

// ---- meaning ----------------------------------------------------------------

std::string join(const std::vector<std::string>& parts) {
  std::string out;
  for (const std::string& p : parts) out += (out.empty() ? "" : ".") + p;
  return out;
}

class Checker {
 public:
  Checker(Manifest& out, Diagnostics& diags) : out_(out), diags_(diags) {}

  bool check(const std::vector<Section>& sections) {
    for (const Section& s : sections) {
      const std::string name = join(s.path);
      if (s.path.empty()) {
        if (!s.entries.empty())
          return fail(s.entries[0].loc,
                      "key '" + s.entries[0].key + "' is outside a section");
        continue;
      }
      const bool tool = s.path.size() > 1 && s.path[0] == "tool";
      if (!tool && name != "package" && name != "dependencies")
        return fail(s.loc, "unknown section '[" + name + "]'");
      if (!add_section(s, name)) return false;
      if (!no_repeats(s.entries, name)) return false;
      if (name == "package" && !package(s)) return false;
      if (name == "dependencies") deps_ = &s;
    }
    // After [package], whatever the order in the file: a dependency can't be
    // the package itself.
    if (deps_ == nullptr) return true;
    for (const Entry& e : deps_->entries)
      if (!dependency(e)) return false;
    return true;
  }

 private:
  Manifest& out_;
  Diagnostics& diags_;
  const Section* deps_ = nullptr;
  // Full names seen, as TOML counts them: a name is a section or a key, once.
  std::set<std::string> sections_;  // sections and the ones around them
  std::set<std::string> headers_;   // sections with a header of their own
  std::set<std::string> keys_;

  bool fail(const SourceLoc& loc, const std::string& message) {
    diags_.error(loc, message);
    return false;
  }

  bool add_section(const Section& s, const std::string& name) {
    bool repeated = !headers_.insert(name).second;
    std::string part;
    for (const std::string& p : s.path) {
      part += (part.empty() ? "" : ".") + p;
      repeated = repeated || keys_.count(part) != 0;
      sections_.insert(part);
    }
    return !repeated || fail(s.loc, "section '[" + name + "]' appears twice");
  }

  bool no_repeats(const std::vector<Entry>& entries, const std::string& name) {
    for (const Entry& e : entries) {
      const std::string full = name + "." + e.key;
      if (sections_.count(full) != 0 || !keys_.insert(full).second)
        return fail(e.loc, "key '" + e.key + "' appears twice");
      std::set<std::string> inner;
      for (const Entry& t : e.table)
        if (!inner.insert(t.key).second)
          return fail(t.loc, "key '" + t.key + "' appears twice");
    }
    return true;
  }

  bool text(const Entry& e, std::string& out) {
    if (e.value.kind != Value::Kind::Text)
      return fail(e.value.loc, "'" + e.key + "' must be text");
    out = e.value.text;
    return true;
  }

  bool version(const Entry& e, std::string& out) {
    if (!text(e, out)) return false;
    if (!version_numbers(out, 3).empty()) return true;
    return fail(e.value.loc, "invalid version '" + shown(out) +
                                 "'; write it as 1.2.0");
  }

  bool package(const Section& s) {
    for (const Entry& e : s.entries) {
      bool ok = true;
      if (e.key == "name") {
        ok = text(e, out_.name);
        if (ok && !is_package_name(out_.name))
          return fail(e.value.loc,
                      "invalid package name '" + shown(out_.name) + "'");
      } else if (e.key == "version") {
        ok = version(e, out_.version);
      } else if (e.key == "description") {
        ok = text(e, out_.description);
      } else if (e.key == "license") {
        ok = text(e, out_.license);
      } else if (e.key != "cstar") {  // checked before everything else
        return fail(e.loc, "unknown key '" + e.key + "'");
      }
      if (!ok) return false;
    }
    return true;
  }

  bool dependency(const Entry& e) {
    Dependency d;
    d.name = e.key;
    d.loc = e.loc;
    if (!is_package_name(e.key))
      return fail(e.loc, "invalid package name '" + e.key + "'");
    if (e.key == out_.name)
      return fail(e.loc, "a package can't depend on itself");
    if (e.value.kind != Value::Kind::Table)
      return fail(e.value.loc,
                  "dependency '" + e.key +
                      "' must be { path = \"...\" } or { git = \"...\", "
                      "version = \"...\" }");
    const Entry* path = nullptr;
    const Entry* git = nullptr;
    const Entry* ver = nullptr;
    const Entry* rev = nullptr;
    for (const Entry& t : e.table) {
      if (t.key == "path") path = &t;
      else if (t.key == "git") git = &t;
      else if (t.key == "version") ver = &t;
      else if (t.key == "rev") rev = &t;
      else return fail(t.loc, "unknown key '" + t.key + "'");
    }
    if ((path == nullptr) == (git == nullptr))
      return fail(e.value.loc, "dependency '" + e.key +
                                   "' needs either 'path' or 'git'");
    if (path != nullptr) {
      const Entry* extra = ver != nullptr ? ver : rev;
      if (extra != nullptr)
        return fail(extra->loc,
                    "'" + extra->key + "' can't be used with 'path'");
      if (!text(*path, d.path)) return false;
      bool bad = d.path.empty();
      for (char c : d.path) bad = bad || c == '\\' || is_control(c);
      if (bad)
        return fail(path->value.loc, "invalid path '" + shown(d.path) +
                                         "'; use '/' between folders");
    } else {
      if (!text(*git, d.git)) return false;
      const std::string why = check_git_url(d.git);
      if (!why.empty()) return fail(git->value.loc, why);
      if ((ver == nullptr) == (rev == nullptr))
        return fail(e.value.loc, "dependency '" + e.key +
                                     "' needs either 'version' or 'rev'");
      if (ver != nullptr && !version(*ver, d.version)) return false;
      if (rev != nullptr) {
        if (!text(*rev, d.rev)) return false;
        if (!is_commit(d.rev))
          return fail(rev->value.loc, "invalid commit '" + shown(d.rev) +
                                          "'; write the full id");
      }
    }
    out_.dependencies.push_back(std::move(d));
    return true;
  }
};

// The key `cstar` of [package]: false after reporting that this one is too old
// or that the version is malformed.
bool check_cstar(const std::vector<Section>& sections,
                 const std::string& cstar_version, Diagnostics& diags) {
  for (const Section& s : sections) {
    if (join(s.path) != "package") continue;
    for (const Entry& e : s.entries) {
      if (e.key != "cstar") continue;
      if (e.value.kind != Value::Kind::Text) {
        diags.error(e.value.loc, "'cstar' must be text");
        return false;
      }
      std::vector<long> need = version_numbers(e.value.text, 2);
      if (need.empty()) {
        diags.error(e.value.loc, "invalid version '" + shown(e.value.text) +
                                     "'; write it as 1.2.0");
        return false;
      }
      need.resize(3);
      // A pre-release cstar ("0.7.0-preview.1") counts as its release.
      const std::vector<long> have = version_numbers(
          cstar_version.substr(0, cstar_version.find('-')), 3);
      if (have < need) {
        diags.error(e.value.loc, "this package needs cstar " + e.value.text +
                                     " or newer; this is cstar " +
                                     cstar_version);
        return false;
      }
      return true;
    }
  }
  return true;
}

}  // namespace

bool parse_manifest(const std::string& file, const std::string& source,
                    const std::string& cstar_version, Manifest& out,
                    Diagnostics& diags) {
  out = Manifest();
  out.file = file;
  SourceLoc top;
  top.file = file;
  if (source.size() > kMaxSize) {
    diags.error(top, "the file is larger than 1 MiB");
    return false;
  }
  const std::string text =
      source.compare(0, 3, "\xEF\xBB\xBF") == 0 ? source.substr(3) : source;
  Reader reader(file, text);
  const std::size_t bad = invalid_utf8(text);
  if (bad != std::string::npos) {
    diags.error(reader.loc_at(bad), "the file is not valid UTF-8");
    return false;
  }
  diags.set_source(file, text);
  const bool syntax_ok = reader.read();
  if (!check_cstar(reader.sections, cstar_version, diags)) return false;
  if (!syntax_ok) {
    diags.error(reader.error_loc, reader.error);
    return false;
  }
  return Checker(out, diags).check(reader.sections);
}

std::string quoted_text(const std::string& s) {
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out.push_back('\\');
    out.push_back(c);
  }
  return out + "\"";
}

namespace {

bool same_dependency(const Dependency& a, const Dependency& b) {
  return a.name == b.name && a.path == b.path && a.git == b.git &&
         a.version == b.version && a.rev == b.rev;
}

}  // namespace

bool edit_manifest(const std::string& source, const std::string& cstar_version,
                   const Dependency& dep, std::string& out) {
  Diagnostics unused;
  unused.hold();
  Manifest before, after;
  if (!parse_manifest("", source, cstar_version, before, unused)) return false;

  const std::size_t bom =
      source.compare(0, 3, "\xEF\xBB\xBF") == 0 ? 3 : 0;
  const std::string text = source.substr(bom);
  const std::string file;
  Reader reader(file, text);
  if (!reader.read()) return false;
  const std::size_t line_end = text.find('\n');
  const bool crlf = line_end != std::string::npos && line_end > 0 &&
                    text[line_end - 1] == '\r';
  const std::string eol = crlf ? "\r\n" : "\n";
  const std::string value =
      "{ git = " + quoted_text(dep.git) +
      (dep.rev.empty() ? ", version = " + quoted_text(dep.version)
                       : ", rev = " + quoted_text(dep.rev)) +
      " }";

  std::size_t begin = text.size(), end = text.size();
  std::string added = dep.name + " = " + value + eol;
  bool section = false;
  for (const Section& s : reader.sections) {
    if (join(s.path) != "dependencies") continue;
    section = true;
    begin = end = s.end;
    for (const Entry& e : s.entries) {
      if (e.key != dep.name) continue;
      begin = e.value.begin;
      end = e.value.end;
      added = value;
    }
  }
  if (!section)
    added = (text.empty() ? "" : eol) + ("[dependencies]" + eol) + added;
  // The last line may have no end.
  if (begin == text.size() && begin > 0 && text.back() != '\n')
    added = eol + added;
  out = source.substr(0, bom) + text.substr(0, begin) + added + text.substr(end);

  // It has to mean the same as before, with this one change.
  if (!parse_manifest("", out, cstar_version, after, unused)) return false;
  bool found = false;
  for (Dependency& d : before.dependencies) {
    if (d.name != dep.name) continue;
    d = dep;
    found = true;
  }
  if (!found) before.dependencies.push_back(dep);
  bool same = before.name == after.name && before.version == after.version &&
              before.description == after.description &&
              before.license == after.license &&
              before.dependencies.size() == after.dependencies.size();
  for (std::size_t i = 0; same && i < before.dependencies.size(); ++i)
    same = same_dependency(before.dependencies[i], after.dependencies[i]);
  return same;
}

}  // namespace cstar
