#!/usr/bin/env bash
# tools/dist/windows/sign-test.sh — Authenticode signing with a throwaway test
# certificate, so the release's signing order is exercised without the real
# one (docs/development/code-signing.md).
#
#   sign-test.sh key    <dir>           create a test CA and a code-signing
#                                       certificate in <dir> (once per run)
#   sign-test.sh sign   <dir> <file>... sign each PE file in place
#   sign-test.sh verify <dir> <file>... verify each against the test CA
#   sign-test.sh subject                print the test certificate's subject CN
#
# The release order (Makefile, "Signing"; CI job dist):
#   1. sign build-win/sdk/bin/cstar.exe and build-win/pathedit.exe;
#   2. make dist (the setup and the zip pack the signed files);
#   3. sign the setup;
#   4. make sums, then make winget (both hash the signed setup).
# CI uses this script when the repository has no SignPath secret, and
# SignPath Foundation (same order, same files) when it has one.
#
# <dir> holds the key, so keep it outside the repository: a temp folder that
# is thrown away after the run. Nothing here is a real or trusted
# certificate. A signed file keeps its modification time, so make does not
# rebuild what depends on it. RFC 3161 timestamps are added only when
# SIGN_TIMESTAMP_URL is set (offline by default). Needs openssl and
# osslsigncode (apt: osslsigncode).
set -euo pipefail

SUBJECT_CN="cstar test signing (not trusted)"
REPO_URL="https://github.com/Lord-hiren/cstar"

usage() {
  echo "usage: sign-test.sh key <dir> | sign <dir> <file>... | verify <dir> <file>... | subject" >&2
  exit 2
}

# is_pe <file>: an MZ header whose e_lfanew points at "PE\0\0"
is_pe() {
  local f=$1 off
  [ -f "$f" ] || return 1
  [ "$(head -c 2 "$f")" = "MZ" ] || return 1
  off=$(od -An -tu4 -j 60 -N 4 "$f" | tr -d ' ')
  [ -n "$off" ] || return 1
  [ "$(od -An -c -j "$off" -N 4 "$f" | tr -d ' ')" = 'PE\0\0' ]
}

[ $# -ge 1 ] || usage
cmd=$1
shift

case "$cmd" in
  subject)
    echo "$SUBJECT_CN"
    ;;

  key)
    [ $# -eq 1 ] || usage
    dir=$1
    mkdir -p "$dir"
    chmod 700 "$dir"
    cd "$dir"
    cat > openssl.cnf <<'EOF'
[req]
distinguished_name = dn
prompt = no
[dn]
[cstar_ca]
basicConstraints = critical, CA:TRUE
keyUsage = critical, keyCertSign, cRLSign
subjectKeyIdentifier = hash
[cstar_leaf]
basicConstraints = critical, CA:FALSE
keyUsage = critical, digitalSignature
extendedKeyUsage = codeSigning
subjectKeyIdentifier = hash
authorityKeyIdentifier = keyid
EOF
    openssl req -x509 -newkey rsa:3072 -nodes -days 7 -sha256 -config openssl.cnf \
      -subj "/CN=cstar test CA (not trusted)" -extensions cstar_ca \
      -keyout ca.key -out ca.crt 2> openssl.log
    openssl req -new -newkey rsa:3072 -nodes -sha256 -config openssl.cnf \
      -subj "/CN=$SUBJECT_CN" -keyout sign.key -out sign.csr 2>> openssl.log
    openssl x509 -req -in sign.csr -CA ca.crt -CAkey ca.key -CAcreateserial \
      -days 7 -sha256 -extfile openssl.cnf -extensions cstar_leaf -out sign.crt 2>> openssl.log
    rm -f sign.csr ca.srl ca.key openssl.log
    echo "test signing key: $dir/sign.crt ($SUBJECT_CN)"
    ;;

  sign)
    [ $# -ge 2 ] || usage
    dir=$1
    shift
    [ -f "$dir/sign.key" ] && [ -f "$dir/sign.crt" ] || { echo "sign-test: no key in $dir (run: sign-test.sh key $dir)" >&2; exit 1; }
    for f in "$@"; do
      is_pe "$f" || { echo "sign-test: not a PE file: $f" >&2; exit 1; }
    done
    for f in "$@"; do
      ts=()
      [ -n "${SIGN_TIMESTAMP_URL:-}" ] && ts=(-ts "$SIGN_TIMESTAMP_URL")
      osslsigncode sign -h sha256 -certs "$dir/sign.crt" -key "$dir/sign.key" \
        -n cstar -i "$REPO_URL" "${ts[@]}" -in "$f" -out "$f.signed" > /dev/null
      touch -r "$f" "$f.signed"
      mv -f "$f.signed" "$f"
      echo "signed (test certificate): $f"
    done
    ;;

  verify)
    [ $# -ge 2 ] || usage
    dir=$1
    shift
    status=0
    for f in "$@"; do
      if out=$(osslsigncode verify -CAfile "$dir/ca.crt" -in "$f" 2>&1) &&
         grep -q "Signature verification: ok" <<< "$out"; then
        echo "verified: $f"
      else
        echo "NOT verified: $f" >&2
        grep -iE "error|fail|mismatch|no signature" <<< "$out" | head -n 5 | sed 's/^/  /' >&2
        status=1
      fi
    done
    exit "$status"
    ;;

  *) usage ;;
esac
