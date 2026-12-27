# `cstar install` (SPEC §16.9) with git repositories made on the spot; read by
# run.sh, whose helpers it uses. Nothing here needs a network.

# A folder for repositories and what git needs to run there. False when this
# computer has no git that cstar can start; only the Windows suite run from WSL
# may do without.
git_ready() {
  export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1
  if [ -n "$windows" ]; then
    if [ "$CSTAR_MODE" = native ]; then
      # As on a user's PATH: Git's cmd folder. The git.exe that Git Bash finds
      # itself (mingw64/bin) needs `sh` on PATH for file:// repositories.
      local git_folder=/cmd
      [ -x /cmd/git.exe ] || git_folder="$(dirname "$(command -v git)"):/usr/bin"
      CSTAR_WIN_PATH="$CSTAR_WIN_PATH:$git_folder"
      base="$(cygpath -m "$PWD")"
    elif [ -x "/mnt/c/Program Files/Git/cmd/git.exe" ]; then
      CSTAR_WIN_PATH="$CSTAR_WIN_PATH:/mnt/c/Program Files/Git/cmd"
      base="$(wslpath -m "$PWD")"
    else
      echo "needs Git for Windows" >"$work/$1.skip"
      return 1
    fi
    base="file:///${base#/}"
  else
    base="file://$PWD"
  fi
  command -v git >/dev/null || { note "git is not installed"; return 1; }
  cache="$PWD/cache"
  mkdir -p cache repos src
}
in_repo() { git -C "repos/$1" -c user.name=t -c user.email=t@t -c core.autocrlf=false "${@:2}"; }
# release NAME VERSION [DEPENDENCY...]: src/NAME as a commit with that tag.
release() {
  local name=$1 version=$2
  [ -d "repos/$name" ] || { mkdir -p "repos/$name" "src/$name" && in_repo "$name" init -q; }
  shift 2
  [ -e "src/$name/__init__.cst" ] || printf 'import v\nn():\n    return v.V\n' >"src/$name/__init__.cst"
  printf 'V = "%s"\n' "$version" >"src/$name/v.cst"
  package "src/$name" "$name" "$@"
  sed -i "3s/1\\.0\\.0/$version/" "src/$name/cstar.toml"
  (cd "repos/$name" && find . -mindepth 1 -maxdepth 1 ! -name .git -exec rm -r {} +)
  cp -r "src/$name/." "repos/$name/"
  in_repo "$name" add -A && in_repo "$name" commit -q --allow-empty -m "$version" &&
    in_repo "$name" tag -f "v$version" >/dev/null || note "no release $name $version"
}
commit_of() { in_repo "$1" rev-parse "$2^{commit}"; }
dep() { printf '%s = { git = "%s/repos/%s", version = "%s" }' "$1" "$base" "$1" "$2"; }
versions() { sed -n 's/^name = "\(.*\)"/\1/p;s/^version = "\(.*\)"/\1/p' app/cstar.lock | tr '\n' ' '; }
# same_lock [NAME VERSION COMMIT]...: app/cstar.lock is what install.py writes.
same_lock() {
  local args=() name
  while [ $# -gt 0 ]; do
    name=$1
    rm -rf "want/$name"
    mkdir -p "want/$name"
    in_repo "$name" -c core.attributesFile=/dev/null archive "$3" | tar -x -C "want/$name"
    args+=("$name" "want/$name" "$2" "$base/repos/$name" "$3")
    shift 3
  done
  "$python" -B "$tools/install.py" want/cache want/lock "${args[@]}"
  cmp want/lock app/cstar.lock >/dev/null || note "cstar.lock is: $(cat app/cstar.lock)"
}

pkg_install() {
  git_ready pkg_install || return
  release deep 1.0.0
  release deep 1.4.0
  # An annotated tag, and a path over 260 characters.
  local a=aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa
  mkdir -p src/ports/$a/$a
  printf 'far():\n    return "far"\n' >src/ports/$a/$a/m.cst
  if [ -n "$windows" ]; then in_repo deep config core.longpaths true; export GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=core.longpaths GIT_CONFIG_VALUE_0=true; fi
  release ports 1.2.0 "$(dep deep 1.0.0)"
  in_repo ports tag -f -a -m x v1.2.0 >/dev/null
  release scan 0.3.0
  local rev; rev="$(commit_of scan HEAD)"
  release scan 0.4.0
  package app app "$(dep ports 1.2.0)" "scan = { git = \"$base/repos/scan/\", rev = \"$rev\" }"
  mkdir -p app/src
  printf 'import ports\nimport scan\nfrom ports.%s.%s.m import far\nprint(ports.n(), scan.n(), far())\n' $a $a >app/src/main.cst

  fails "cstar.lock does not match cstar.toml; run 'cstar install'" run app/src/main.cst
  (cd app/src && says 0 $'installed deep 1.0.0\ninstalled ports 1.2.0\ninstalled scan 0.3.0' install
    says 0 '1.2.0 0.3.0 far' run main.cst
    printf %s "$detail" >../../d1)
  detail+="$(cat d1)"
  # The URL is written as in cstar.toml.
  sed "s#/repos/scan/\"#/repos/scan\"#" app/cstar.lock >lock2
  mv app/cstar.lock lock1; mv lock2 app/cstar.lock
  same_lock deep 1.0.0 "$(commit_of deep v1.0.0)" ports 1.2.0 "$(commit_of ports v1.2.0)" scan 0.3.0 "$rev"
  mv lock1 app/cstar.lock

  # Again: nothing changes, and git is not needed.
  local path=$PATH
  if [ -z "$windows" ]; then
    mkdir bin
    printf '#!/bin/sh\ntouch "%s/git-ran"\nexit 1\n' "$PWD" >bin/git
    chmod +x bin/git
    PATH="$PWD/bin:$PATH"
  fi
  cp app/cstar.lock before
  (cd app && says 0 'everything is installed' install; printf %s "$detail" >../d2)
  detail+="$(cat d2)"
  cmp before app/cstar.lock || note "the second install changed cstar.lock"
  sed -i 's/$/\r/' app/cstar.lock; cp app/cstar.lock before
  (cd app && says 0 'everything is installed' install; printf %s "$detail" >../d3)
  detail+="$(cat d3)"
  cmp before app/cstar.lock || note "install changed the line ends of cstar.lock"
  [ ! -e git-ran ] || note "git was started"
  PATH=$path

  # A changed package is repaired; what an interrupted install left is no harm.
  local place; place=cache/cstar/packages/deep/$(commit_of deep v1.0.0)
  echo x >>"$place/v.cst"
  : >"$place/new"
  mkdir -p cache/cstar/packages/.new/package/x
  echo x >cache/cstar/packages/.new/package/x/y
  chmod 444 cache/cstar/packages/.new/package/x/y
  (cd app && GIT_DIR=/nowhere says 0 'installed deep 1.0.0' install; printf %s "$detail" >../d4)
  detail+="$(cat d4)"
  [ ! -e cache/cstar/packages/.new ] || note "the temporary folder is still there"
  says 0 '1.2.0 0.3.0 far' run app/src/main.cst

  # Another account: the same commits, though a tag was moved. Two at a time.
  release ports 1.2.0 "$(dep deep 1.4.0)"
  cache="$PWD/cache2"
  mkdir cache2
  (cd app; cstar install >../o1 2>&1; echo $? >>../o1) &
  (cd app; cstar install >../o2 2>&1; echo $? >>../o2) &
  wait
  [ "$(cat o1 o2 | grep -v 'waiting for' | sort | tr '\n' ' ')" = "0 0 everything is installed installed deep 1.0.0 installed ports 1.2.0 installed scan 0.3.0 " ] ||
    note "two installs: $(cat o1 o2)"
  cmp before app/cstar.lock || note "cstar.lock changed on the other account"
  # A new package does not move the others either.
  release extra 1.0.0
  dep extra 1.0.0 >>app/cstar.toml
  (cd app && says 0 'installed extra 1.0.0' install; printf %s "$detail" >../d5)
  detail+="$(cat d5)"
  [ "$(versions)" = "deep 1.0.0 extra 1.0.0 ports 1.2.0 scan 0.3.0 " ] || note "after extra: $(versions)"
  # Without cstar.lock the moved tag counts.
  rm app/cstar.lock
  (cd app && says 0 $'installed deep 1.4.0\ninstalled ports 1.2.0' install; printf %s "$detail" >../d6)
  detail+="$(cat d6)"
  # What nothing names any more goes.
  package app app "$(dep extra 1.0.0)"
  (cd app && says 0 'everything is installed' install; printf %s "$detail" >../d7)
  detail+="$(cat d7)"
  same_lock extra 1.0.0 "$(commit_of extra v1.0.0)"
}

pkg_versions() {
  git_ready pkg_versions || return
  local v
  for v in 1.0.0 1.2.0 1.4.0 1.9.0 1.10.0 2.0.0; do release ports $v; done
  release scan 1.0.0 "$(dep ports 1.2.0)"
  release report 2.1.0 "$(dep ports 1.4.0)"
  release report 2.2.0 "$(dep ports 2.0.0)"
  # wants TEXT DEPENDENCY...: the versions in cstar.lock, or the error.
  wants() {
    local want=$1
    shift
    rm -f app/cstar.lock
    package app app "$@"
    cstar install >out 2>&1
    [ "$(versions 2>/dev/null; grep '^error: no\|needed as' out)" = "$want" ] || note "$*: $(cat out; versions)"
  }
  export CSTAR_PROJECT=app # as if in app/
  wants 'ports 1.4.0 report 2.1.0 scan 1.0.0 ' "$(dep scan 1.0.0)" "$(dep report 2.1.0)"
  wants 'ports 1.4.0 report 2.1.0 scan 1.0.0 ' "$(dep report 2.1.0)" "$(dep scan 1.0.0)"
  wants 'ports 1.10.0 scan 1.0.0 ' "$(dep scan 1.0.0)" "$(dep ports 1.10.0)"
  wants "error: no version of 'ports' suits everyone: 'scan' needs 1.2.0, 'report' needs 2.0.0" \
    "$(dep scan 1.0.0)" "$(dep report 2.2.0)"
  local rev; rev="$(commit_of ports v1.9.0)"
  local by_rev="ports = { git = \"$base/repos/ports\", rev = \"$rev\" }"
  wants 'ports 1.9.0 report 2.1.0 ' "$by_rev" "$(dep report 2.1.0)"
  wants "error: no version of 'ports' suits everyone: this project needs commit $rev (version 1.9.0), 'report' needs 2.0.0" \
    "$by_rev" "$(dep report 2.2.0)"
  local other; other="$(commit_of ports v1.4.0)"
  release net 1.0.0 "ports = { git = \"$base/repos/ports\", rev = \"$other\" }"
  wants "error: package 'ports' is needed as two commits: 'net' needs commit $other, this project needs commit $rev" \
    "$by_rev" "$(dep net 1.0.0)"
  # A server that gives no single commits by their id.
  if [ -z "$windows" ]; then
    in_repo ports commit -q --allow-empty -m untagged # no tag or branch has it for itself
    rev="$(commit_of ports HEAD)"
    by_rev="ports = { git = \"$base/repos/ports\", rev = \"$rev\" }"
    in_repo ports commit -q --allow-empty -m last
    GIT_CONFIG_COUNT=1 GIT_CONFIG_KEY_0=protocol.version GIT_CONFIG_VALUE_0=0 \
      wants 'ports 2.0.0 ' "$by_rev"
  fi
  # A package in a local folder needs one from git.
  package local local "$(dep ports 1.0.0)"
  wants 'ports 1.0.0 ' 'local = { path = "../local" }'
}

pkg_hostile() {
  git_ready pkg_hostile || return
  rmdir repos
  mkdir repos
  "$python" -B "$tools/hostile.py" repos || note "hostile.py failed"
  export CSTAR_PROJECT=app
  local name text n=0
  while IFS=$'\t' read -r name text; do
    n=$((n + 1))
    package app app "bad = { git = \"$base/repos/$name\", version = \"1.0.0\" }"
    fails "error: $text" install
    [ -z "$(ls -A cache/cstar/packages | grep -v '^\.lock$')" ] || note "$name left: $(ls -A cache/cstar/packages)"
  done <repos/cases
  [ $n -ge 26 ] || note "only $n cases"
  [ ! -e app/cstar.lock ] || note "there is a cstar.lock"
  [ -z "$(find . /tmp/cstar-escaped -name '*escaped*' 2>/dev/null)" ] || note "a file was written outside"

  # Exactly the bytes of the commit, whatever its attributes say.
  package app app "bad = { git = \"$base/repos/good\", version = \"1.0.0\" }"
  says 0 'installed bad 1.0.0' install
  "$python" -B "$tools/install.py" want lock bad repos/good.files 1.0.0 "$base/repos/good" \
    "$(cat repos/good/refs/tags/v1.0.0)"
  cmp lock app/cstar.lock || note "not the bytes of the commit"

  # A cloned project can contain links with the names of the files that cstar
  # writes before it replaces cstar.toml and cstar.lock.
  [ -z "$windows" ] || return
  echo mine >mine
  rm app/cstar.lock
  ln -s ../mine app/cstar.lock.new
  says 0 'everything is installed' install
  [ "$(cat mine)" = mine ] && [ ! -L app/cstar.lock ] || note "install wrote through a link"
  package app app
  ln -sf ../mine app/cstar.lock.new
  ln -s ../mine app/cstar.toml.new
  says 0 'added bad 1.0.0' add "$base/repos/good"
  [ "$(cat mine)" = mine ] && [ ! -L app/cstar.toml ] && [ ! -L app/cstar.lock ] ||
    note "add wrote through a link"
}

pkg_install_errors() {
  git_ready pkg_install_errors || return
  mkdir empty
  (cd empty && fails "error: no cstar.toml in this folder or above it" install; printf %s "$detail" >../d1)
  detail+="$(cat d1)"
  export CSTAR_PROJECT=app
  release ports 1.0.0
  package app app "$(dep ports 1.0.0)"
  says 0 'installed ports 1.0.0' install
  cp app/cstar.lock good
  # refused TEXT DEPENDENCY...: the message, and cstar.lock stays.
  refused() {
    local text=$1
    shift
    package app app "$@"
    fails "$text" install
    cmp good app/cstar.lock || note "cstar.lock changed: $text"
  }
  local at="/app/cstar.toml:5:1: error: " url="$base/repos"
  refused "${at}package 'ports' has no version 1.1.0: there is no tag 'v1.1.0' in '$url/ports'" "$(dep ports 1.1.0)"
  refused "${at}package 'ports' has no commit '$c1' in '$url/ports'" "ports = { git = \"$url/ports\", rev = \"$c1\" }"
  refused "${at}cannot download package 'none' from '$url/none'" "$(dep none 1.0.0)"
  refused "${at}cannot download package 'web' from 'https://127.0.0.1:1/x'" 'web = { git = "https://127.0.0.1:1/x", version = "1.0.0" }'
  in_repo ports tag v1.3.0
  refused "${at}the tag 'v1.3.0' of package 'ports' has version '1.0.0' in its cstar.toml" "$(dep ports 1.3.0)"
  refused "${at}the package in '$url/ports' is named 'ports', not 'other'" "other = { git = \"$url/ports\", version = \"1.0.0\" }"
  release paths 1.0.0 'x = { path = "../x" }'
  refused "paths@1.0.0/cstar.toml:5:1: error: a package from git can't have 'path' dependencies" "$(dep paths 1.0.0)"
  in_repo ports rm -q cstar.toml; in_repo ports commit -qm x; in_repo ports tag v1.4.0
  refused "${at}no package 'ports' in '$url/ports': there is no cstar.toml" "$(dep ports 1.4.0)"
  refused "no package 'gone' in '../gone': there is no cstar.toml" 'gone = { path = "../gone" }'

  # Files that are not those of cstar.lock; a damaged cstar.lock.
  package app app "$(dep ports 1.0.0)"
  sed 's/^sha256 = "......../sha256 = "00000000/' good >app/cstar.lock
  fails "error: package 'ports' does not have the files that cstar.lock names; if you trust it, delete cstar.lock" install
  echo '<<<<<<< HEAD' >>app/cstar.lock
  fails "error: cstar.lock is damaged; restore it, or delete it" install
  cp good app/cstar.lock
  says 0 'everything is installed' install

  cstar install now >out 2>&1
  [ $? -eq 2 ] && grep -q "'install' takes no arguments" out || note "an argument: $(cat out)"
  if [ -z "$windows" ]; then
    mkdir nogit
    rm -r cache/cstar/packages/ports
    PATH="$PWD/nogit" fails_plain "'git' was not found on PATH; cstar downloads packages with it"
  fi
}
# Without the programs that `fails` needs.
fails_plain() {
  local got
  got="$(XDG_CACHE_HOME="$cache" "$CSTAR_BIN" install 2>&1)"
  [[ $? -eq 1 && "$got" == *"$1"* ]] || note "no git: $got"
}

pkg_add() {
  git_ready pkg_add || return
  # In an empty folder; the highest version as numbers, no pre-release.
  local t url="$base/repos/report"
  release report 1.2.0
  release report 1.10.0
  local rev; rev="$(commit_of report v1.10.0)"
  for t in v2.0.0-rc1 v3 v01.20.0 1.30.0 x/v9.0.0; do in_repo report tag $t; done
  in_repo report branch refs/tags/v9.0.0 # git lists it with the tags
  mkdir -p app/src
  printf 'import report\nprint(report.n())\n' >app/src/main.cst
  adds() { # adds FOLDER WANT ARGS...
    local folder=$1 want=$2
    shift 2
    (detail=""; cd "$folder" && says 0 "$want" add "$@"; printf %s "$detail" >"$OLDPWD/dd")
    detail+="$(cat dd)"
  }
  toml() { printf "$@" | cmp -s - app/cstar.toml || note "cstar.toml is: $(cat app/cstar.toml)"; }
  adds app $'installed report 1.10.0\nadded report 1.10.0' "$url"
  toml '[dependencies]\nreport = { git = "%s", version = "1.10.0" }\n' "$url"
  same_lock report 1.10.0 "$rev"
  says 0 1.10.0 run app/src/main.cst

  # The rest of the file stays; a lower version, a commit, from a folder below.
  printf '\xef\xbb\xbf# mine\r\n[dependencies] # deps\r\n  report  =  { version="1.10.0",git = "%s" }   # keep\r\n\r\n# end\r\n[package]\r\nname = "app"' "$url" >app/cstar.toml
  chmod 640 app/cstar.toml
  adds app/src $'installed report 1.2.0\nreport 1.10.0 -> 1.2.0' report 1.2.0
  [ -n "$windows" ] || [ "$(stat -c %a app/cstar.toml)" = 640 ] || note "cstar.toml has other permissions"
  toml '\xef\xbb\xbf# mine\r\n[dependencies] # deps\r\n  report  =  { git = "%s", version = "1.2.0" }   # keep\r\n\r\n# end\r\n[package]\r\nname = "app"' "$url"
  says 0 1.2.0 run app/src/main.cst
  adds app "report 1.2.0 -> $rev" report "$rev"
  toml '\xef\xbb\xbf# mine\r\n[dependencies] # deps\r\n  report  =  { git = "%s", rev = "%s" }   # keep\r\n\r\n# end\r\n[package]\r\nname = "app"' "$url" "$rev"
  says 0 1.10.0 run app/src/main.cst
  release other 0.1.0
  adds app $'installed other 0.1.0\nadded other 0.1.0' "$base/repos/other"
  toml '\xef\xbb\xbf# mine\r\n[dependencies] # deps\r\n  report  =  { git = "%s", rev = "%s" }   # keep\r\nother = { git = "%s", version = "0.1.0" }\r\n\r\n# end\r\n[package]\r\nname = "app"' "$url" "$rev" "$base/repos/other"

  # A new major version; the other package keeps its commit, though its tag moved.
  release report 2.1.0
  release other 0.1.0
  local before; before="$(grep -A4 '"other"' app/cstar.lock)"
  adds app "$(printf 'installed report 2.1.0\nreport %s -> 2.1.0' "$rev")" report
  adds app 'report 2.1.0 is in cstar.toml already' report
  adds app 'report 2.1.0 is in cstar.toml already' "$url/" # the same repository
  [ "$(grep -A4 '"other"' app/cstar.lock)" = "$before" ] || note "other changed: $(cat app/cstar.lock)"
  says 0 2.1.0 run app/src/main.cst
  (cd app && says 0 'everything is installed' install; printf %s "$detail" >../dd)
  detail="$(cat dd)"

  # Another package needs a higher one than asked for.
  release top 1.0.0 "$(dep report 2.1.0)"
  release report 2.0.0
  package app app "$(dep top 1.0.0)"
  adds app $'installed top 1.0.0\nadded report 2.0.0' "$url" 2.0.0
  [ "$(versions)" = "report 2.1.0 top 1.0.0 " ] || note "with top: $(versions)"

  # Several at a time in one project: none loses what another one wrote.
  for t in a b c; do release $t 1.0.0; done
  package app app "$(dep top 1.0.0)"
  rm app/cstar.lock
  (cd app
    for t in a b c; do { cstar add "$base/repos/$t" 2>&1 || echo failed; } >"../at.$t" & done
    { cstar install 2>&1 || echo failed; } >../at.install &
    wait)
  [ "$(versions)" = "a 1.0.0 b 1.0.0 c 1.0.0 report 2.1.0 top 1.0.0 " ] &&
    [ "$(grep -c '^[abc] = ' app/cstar.toml)" = 3 ] && ! grep -q failed at.* ||
    note "at the same time: $(cat app/cstar.toml at.*; versions)"
}

pkg_add_errors() {
  git_ready pkg_add_errors || return
  export CSTAR_PROJECT=app
  local url="$base/repos"
  release ports 1.0.0
  release ports 2.0.0
  release scan 1.0.0 "$(dep ports 1.0.0)"
  mkdir -p local app
  package local local
  package app app "$(dep ports 1.0.0)" "$(dep scan 1.0.0)" 'local = { path = "../local" }'
  says 0 $'installed ports 1.0.0\ninstalled scan 1.0.0' install
  cp -r app app.good
  # refused STATUS TEXT ARGS...: the message, and nothing changes.
  refused() {
    local want=$1 text=$2 got rc
    shift 2
    got="$(cstar add "$@" 2>&1)"
    rc=$?
    [ $rc -eq "$want" ] && printf '%s\n' "$got" | tr '\\' / | grep -qF -- "error: $text" ||
      note "add $*: exit $rc, '$got'; expected exit $want, '$text'"
    diff -r app.good app >/dev/null || { note "add $* changed the project: $(diff -r app.good app)"; rm -r app; cp -r app.good app; }
  }
  local usage="'add' needs a git URL or the name of a package in cstar.toml"
  refused 2 "$usage"
  refused 2 "$usage" a b c
  refused 2 "'../local' is neither a git URL nor the name of a package" ../local
  refused 2 "invalid git URL '--upload-pack=x:y'" --upload-pack=x:y
  refused 2 "invalid git URL 'http://h/p'" http://h/p
  refused 2 "a git URL can't contain a user name or password" https://me:pw@h/p
  refused 2 "'v1.0.0' is neither a version such as 1.2.0 nor the full id of a commit" ports v1.0.0
  refused 1 "cstar.toml names no package 'report'; add it with its git URL" report
  refused 1 "package 'local' is used from the folder '../local'; delete that line of cstar.toml first" local
  refused 1 "cannot read '$url/none'" "$url/none"
  refused 1 "package 'ports' has no version 1.5.0: there is no tag 'v1.5.0' in '$url/ports'" ports 1.5.0
  refused 1 "package 'ports' has no commit '$c1' in '$url/ports'" "$url/ports" $c1
  # Others can't work with it.
  refused 1 "no version of 'ports' suits everyone: 'scan' needs 1.0.0, this project needs 2.0.0" ports
  # Repositories that are not what is needed.
  mkdir -p repos/plain
  in_repo plain init -q
  in_repo plain commit -q --allow-empty -m x
  refused 1 "there is no version in '$url/plain' (a tag such as 'v1.0.0'); give the full id of a commit" "$url/plain"
  in_repo plain tag v1.0.0
  refused 1 "no package 'plain' in '$url/plain/': there is no cstar.toml" "$url/plain/"
  release app 1.0.0
  refused 1 "a package can't depend on itself" "$url/app"
  release local 1.0.0
  refused 1 "package 'local' is used from the folder '../local'; delete that line of cstar.toml first" "$url/local"
  release fork 1.0.0
  sed -i 's/"fork"/"ports"/' src/fork/cstar.toml
  cp src/fork/cstar.toml repos/fork/
  in_repo fork commit -qam x; in_repo fork tag -f v1.0.0 >/dev/null
  # It calls itself `ports`: that must not take the place of the one we use.
  refused 1 "package 'ports' is used from '$url/ports'; delete that line of cstar.toml first" "$url/fork"
  package app app "$(dep scan 1.0.0)"
  says 0 'everything is installed' install
  rm -r app.good; cp -r app app.good
  refused 1 "package 'ports' is used from two places: '$url/fork' and '$url/ports'" "$url/fork"
  # cstar.lock can't be written: cstar.toml stays as well.
  release scan 1.1.0 "$(dep ports 1.0.0)"
  mkdir app/cstar.lock.new app.good/cstar.lock.new
  refused 1 "cannot write '" scan
  rmdir app/cstar.lock.new app.good/cstar.lock.new
  [ -z "$windows" ] || return

  # A cstar.toml that this user may not change (root may change every file).
  chmod 444 app/cstar.toml
  [ -w app/cstar.toml ] || refused 1 "cannot write '$PWD/app/cstar.toml': Permission denied" scan
  chmod 644 app/cstar.toml
  # Something happens while git works: the file `then` is run before each git.
  mkdir bin
  printf '#!/bin/sh\n. "%s/then"\nexec "%s" "$@"\n' "$PWD" "$(command -v git)" >bin/git
  chmod +x bin/git
  local path=$PATH
  PATH="$PWD/bin:$PATH"
  # An editor saves cstar.toml.
  { cat app.good/cstar.toml; echo '# saved'; } >saved
  echo 'cp saved app/cstar.toml' >then
  cp saved app.good/cstar.toml
  refused 1 "'$PWD/app/cstar.toml' was changed in the meantime; run the command again" scan
  # cstar.toml is replaced first, and then cstar.lock can't be.
  echo 'rm -f app/cstar.lock; mkdir -p app/cstar.lock/x' >then
  rm app.good/cstar.lock; mkdir -p app.good/cstar.lock/x
  refused 1 "cannot write '$PWD/app/cstar.lock': " scan
  # The same where there was no cstar.toml.
  rm -r app app.good; mkdir -p app app.good/cstar.lock/x
  refused 1 "cannot write '$PWD/app/cstar.lock': " "$url/scan"
  PATH=$path
  rm -r app; mkdir app
  # A long list of names that only look like versions is read in time.
  in_repo plain tag -d v1.0.0 >/dev/null
  local head; head="$(commit_of plain HEAD)"
  { echo '# pack-refs with: peeled fully-peeled sorted '
    seq -f "$head refs/heads/refs/tags/v%06.0f" 200000; } >repos/plain/.git/packed-refs
  timeout 30 env XDG_CACHE_HOME="$cache" "$CSTAR_BIN" add "$url/plain" >out 2>&1
  [ $? -eq 1 ] && grep -q "there is no version in" out || note "200000 names: $(head -c 300 out)"
}
