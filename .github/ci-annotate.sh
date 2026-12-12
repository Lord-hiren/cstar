#!/usr/bin/env bash
# .github/ci-annotate.sh LOG TITLE SUMMARY_REGEX
#
# Turns a test log into GitHub Actions annotations. The run page shows
# annotations to anyone, while the raw job logs need signing in:
#   - one ::notice:: titled TITLE with the log's summary lines (the lines
#     matching the extended regex SUMMARY_REGEX), joined by spaces;
#   - one ::error:: per line starting with FAIL, SKIP or error, carrying the
#     indented detail lines below it (at most 20 errors, 3000 characters each).
# It always exits 0: the calling step exits with the test's own status.
set -u

if [ $# -ne 3 ]; then
  echo "usage: ci-annotate.sh LOG TITLE SUMMARY_REGEX" >&2
  exit 0
fi
log=$1 title=$2 summary=$3

echo "::notice title=$title::$(grep -E "$summary" "$log" | tr '\n' ' ')"
awk '
  function flush() { if (msg != "") { print "::error title=" t "::" msg; n++ } msg = "" }
  /^(FAIL|SKIP|error)/ { flush(); if (n < 20) { t = $0; msg = $0 } next }
  /^ / && msg != "" { if (length(msg) < 3000) msg = msg "%0A" $0; next }
  { flush() }
  END { flush() }
' "$log"
exit 0
