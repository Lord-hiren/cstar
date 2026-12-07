/* tools/dist/windows/pathedit.c — adds or removes one folder in the user PATH,
 * for the cstar setup program (tools/dist/windows/cstar.nsi).
 *
 *   pathedit add    <dir> [--key <HKCU subkey>]
 *   pathedit remove <dir> [--key <HKCU subkey>]
 *
 * The value edited is "Path" under HKCU\Environment (or under the given test
 * key). Neither NSIS nor PowerShell is used for this: NSIS strings stop at 1024
 * characters, so a long PATH would be cut short, and PowerShell's
 * SetEnvironmentVariable rewrites the value as REG_SZ, so %VAR% entries stop
 * expanding. This helper keeps the value's type and every other entry byte for
 * byte, with no length limit:
 *   - add appends ";<dir>" (or "<dir>;" when the value already ends in ";"),
 *     only when no entry names the folder yet; a missing value is created as
 *     REG_EXPAND_SZ;
 *   - remove deletes each entry naming the folder together with one
 *     neighbouring ";", so remove undoes add exactly; a value left empty is
 *     deleted.
 * Entries are compared case-insensitively after expanding %VAR%, dropping
 * surrounding quotes and spaces, and ignoring trailing slashes.
 * Changing HKCU\Environment broadcasts WM_SETTINGCHANGE, so new terminals see
 * the new PATH.
 *
 * The folder must be an absolute path (X:\... or \\server\...) without a
 * character Windows forbids in paths, without ";" (PATH's separator) and
 * without ":" after the drive. Anything else is refused before any key is
 * opened, so a mangled command line (for example a quote swallowed by a
 * trailing backslash, which also swallows "--key ...") can never reach the
 * real PATH.
 *
 * Exit codes: 0 changed, 3 nothing to do, 1 error (message on stderr),
 * 2 usage error (including a refused folder).
 */
#ifndef UNICODE
#define UNICODE
#endif
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

enum { EXIT_CHANGED = 0, EXIT_ERROR = 1, EXIT_USAGE = 2, EXIT_NOTHING = 3 };

static int fail(const char *what, LONG code) {
  fprintf(stderr, "pathedit: %s (error %ld)\n", what, (long)code);
  return EXIT_ERROR;
}

/* A copy of s[0..n) normalised for comparison: %VAR% expanded, surrounding
 * spaces and quotes dropped, trailing \ and / dropped. Caller frees. */
static wchar_t *normalise(const wchar_t *s, size_t n) {
  wchar_t *raw = malloc((n + 1) * sizeof *raw);
  if (!raw) return NULL;
  memcpy(raw, s, n * sizeof *raw);
  raw[n] = L'\0';
  DWORD need = ExpandEnvironmentStringsW(raw, NULL, 0);
  wchar_t *out = need ? malloc((size_t)need * sizeof *out) : NULL;
  if (out && ExpandEnvironmentStringsW(raw, out, need) == 0) {
    free(out);
    out = NULL;
  }
  if (!out) {
    out = raw; /* expansion failed: compare the text as written */
  } else {
    free(raw);
  }
  size_t len = wcslen(out), b = 0;
  while (b < len && (out[b] == L' ' || out[b] == L'"')) b++;
  while (len > b && (out[len - 1] == L' ' || out[len - 1] == L'"' ||
                     out[len - 1] == L'\\' || out[len - 1] == L'/'))
    len--;
  memmove(out, out + b, (len - b) * sizeof *out);
  out[len - b] = L'\0';
  return out;
}

/* Whether s[0..n) is an absolute folder path this tool may write into PATH. */
static int valid_folder(const wchar_t *s, size_t n) {
  int drive = n >= 3 &&
              ((s[0] >= L'A' && s[0] <= L'Z') || (s[0] >= L'a' && s[0] <= L'z')) &&
              s[1] == L':' && (s[2] == L'\\' || s[2] == L'/');
  int unc = n >= 3 && s[0] == L'\\' && s[1] == L'\\';
  if (!drive && !unc) return 0;
  for (size_t i = 0; i < n; i++) {
    if (s[i] < 32 || wcschr(L"\"<>|?*;", s[i]) != NULL) return 0;
    if (s[i] == L':' && !(drive && i == 1)) return 0;
  }
  return 1;
}

/* Whether the entry s[0..n) names the folder whose normalised form is want. */
static int same_folder(const wchar_t *s, size_t n, const wchar_t *want) {
  wchar_t *e = normalise(s, n);
  if (!e) return 0;
  int same = e[0] != L'\0' &&
             CompareStringOrdinal(e, -1, want, -1, TRUE) == CSTR_EQUAL;
  free(e);
  return same;
}

/* Finds the first entry of v naming want. On a match, sets [*from, *to) to the
 * span to delete for remove: the entry and one neighbouring ";" (the following
 * one, or the preceding one for the last entry). Returns whether it matched. */
static int find_entry(const wchar_t *v, const wchar_t *want, size_t *from,
                      size_t *to) {
  size_t len = wcslen(v), start = 0, prev_end = 0;
  int first = 1;
  for (;;) {
    const wchar_t *semi = wcschr(v + start, L';');
    size_t end = semi ? (size_t)(semi - v) : len;
    if (same_folder(v + start, end - start, want)) {
      if (semi) {
        *from = start;
        *to = end + 1;
      } else {
        *from = first ? start : prev_end;
        *to = end;
      }
      return 1;
    }
    if (!semi) return 0;
    prev_end = end;
    start = end + 1;
    first = 0;
  }
}

int wmain(int argc, wchar_t **argv) {
  const wchar_t *subkey = L"Environment";
  int is_test_key = 0;
  if (argc == 5 && wcscmp(argv[3], L"--key") == 0) {
    subkey = argv[4];
    is_test_key = 1;
  } else if (argc != 3) {
    fprintf(stderr, "usage: pathedit add|remove <dir> [--key <HKCU subkey>]\n");
    return EXIT_USAGE;
  }
  int adding = wcscmp(argv[1], L"add") == 0;
  if (!adding && wcscmp(argv[1], L"remove") != 0) {
    fprintf(stderr, "usage: pathedit add|remove <dir> [--key <HKCU subkey>]\n");
    return EXIT_USAGE;
  }

  /* The folder as it will be written: without trailing slashes. */
  size_t dlen = wcslen(argv[2]);
  while (dlen > 0 && (argv[2][dlen - 1] == L'\\' || argv[2][dlen - 1] == L'/'))
    dlen--;
  if (!valid_folder(argv[2], dlen)) {
    fprintf(stderr, "pathedit: not an absolute folder path, or it holds a"
                    " character PATH cannot take\n");
    return EXIT_USAGE;
  }
  wchar_t *want = normalise(argv[2], dlen);
  if (!want) return fail("out of memory", 0);

  HKEY key;
  LONG rc;
  if (adding) {
    rc = RegCreateKeyExW(HKEY_CURRENT_USER, subkey, 0, NULL, 0,
                         KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &key, NULL);
  } else {
    rc = RegOpenKeyExW(HKEY_CURRENT_USER, subkey, 0,
                       KEY_QUERY_VALUE | KEY_SET_VALUE, &key);
    if (rc == ERROR_FILE_NOT_FOUND) {
      puts("pathedit: the folder is not in PATH");
      return EXIT_NOTHING;
    }
  }
  if (rc != ERROR_SUCCESS) return fail("cannot open the registry key", rc);

  /* Read the value, however long it is. */
  DWORD type = REG_EXPAND_SZ, bytes = 0;
  wchar_t *value = NULL;
  for (;;) {
    rc = RegQueryValueExW(key, L"Path", NULL, &type, NULL, &bytes);
    if (rc == ERROR_FILE_NOT_FOUND) {
      type = REG_EXPAND_SZ;
      value = calloc(1, sizeof *value);
      break;
    }
    if (rc != ERROR_SUCCESS) return fail("cannot read Path", rc);
    if (type != REG_SZ && type != REG_EXPAND_SZ)
      return fail("Path is not a text value", (LONG)type);
    value = calloc((size_t)bytes / sizeof *value + 2, sizeof *value);
    if (!value) return fail("out of memory", 0);
    DWORD got = bytes;
    rc = RegQueryValueExW(key, L"Path", NULL, &type, (BYTE *)value, &got);
    if (rc == ERROR_MORE_DATA) { /* it grew in between: try again */
      free(value);
      continue;
    }
    if (rc != ERROR_SUCCESS) return fail("cannot read Path", rc);
    value[got / sizeof *value] = L'\0';
    break;
  }
  if (!value) return fail("out of memory", 0);

  size_t vlen = wcslen(value), from, to;
  wchar_t *result;
  if (adding) {
    if (find_entry(value, want, &from, &to)) {
      puts("pathedit: the folder is already in PATH");
      return EXIT_NOTHING;
    }
    result = calloc(vlen + dlen + 2, sizeof *result);
    if (!result) return fail("out of memory", 0);
    memcpy(result, value, vlen * sizeof *result);
    size_t at = vlen;
    if (vlen == 0) {
      memcpy(result, argv[2], dlen * sizeof *result);
      at = dlen;
    } else if (value[vlen - 1] == L';') {
      memcpy(result + at, argv[2], dlen * sizeof *result);
      at += dlen;
      result[at++] = L';';
    } else {
      result[at++] = L';';
      memcpy(result + at, argv[2], dlen * sizeof *result);
      at += dlen;
    }
    result[at] = L'\0';
  } else {
    int removed = 0;
    while (find_entry(value, want, &from, &to)) {
      memmove(value + from, value + to,
              (wcslen(value + to) + 1) * sizeof *value);
      removed = 1;
    }
    if (!removed) {
      puts("pathedit: the folder is not in PATH");
      return EXIT_NOTHING;
    }
    result = value;
  }

  size_t rlen = wcslen(result);
  if (rlen == 0) {
    rc = RegDeleteValueW(key, L"Path");
  } else {
    rc = RegSetValueExW(key, L"Path", 0, type, (const BYTE *)result,
                        (DWORD)((rlen + 1) * sizeof *result));
  }
  if (rc != ERROR_SUCCESS) return fail("cannot write Path", rc);
  RegCloseKey(key);

  if (!is_test_key) {
    DWORD_PTR ignored;
    SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0,
                        (LPARAM)L"Environment", SMTO_ABORTIFHUNG, 5000,
                        &ignored);
  }
  puts(adding ? "pathedit: added the folder to PATH"
              : "pathedit: removed the folder from PATH");
  return EXIT_CHANGED;
}
