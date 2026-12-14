#!/usr/bin/env python3
"""Check the winget manifests `make winget` writes against the setup they describe.

usage: check_winget_manifests.py <dir> <setup.exe>
       check_winget_manifests.py --self-test <dir> <setup.exe>

<dir> is the output folder of tools/dist/winget/make-manifests.py (it holds
manifests/c/cstar/cstar/<version>/). The checks:
  - exactly the three files of winget's multi-file format, each with the
    $schema comment of its ManifestType and ManifestVersion 1.9.0;
  - every key winget-pkgs requires is present, and no value is empty;
  - PackageIdentifier and PackageVersion agree across the files and with the
    folder; the version is the one in the setup's file name;
  - one x64 installer whose URL is https and ends in the setup's file name,
    and whose InstallerSha256 is that file's SHA-256;
  - the values that tie the manifests to tools/dist/windows/cstar.nsi:
    nullsoft, Scope user, /S, ProductCode "cstar" (the uninstall key), the
    Apps entry "cstar <version>" with DisplayVersion <version>, and the exit
    codes 2 and 3.
Prints "winget: ok (<folder>)" or each problem, and exits 0 or 1.

--self-test also corrupts copies (wrong hash, wrong version, a missing key,
a missing file) and expects each to fail. Needs PyYAML (python3-yaml).
"""

import hashlib
import os
import re
import shutil
import sys
import tempfile

try:
    import yaml
except ImportError:
    print("check_winget_manifests: needs PyYAML (apt: python3-yaml)", file=sys.stderr)
    sys.exit(2)

IDENTIFIER = "cstar.cstar"
MANIFEST_VERSION = "1.9.0"
FILES = {
    "version": f"{IDENTIFIER}.yaml",
    "defaultLocale": f"{IDENTIFIER}.locale.en-US.yaml",
    "installer": f"{IDENTIFIER}.installer.yaml",
}
REQUIRED = {
    "version": ["PackageIdentifier", "PackageVersion", "DefaultLocale", "ManifestType", "ManifestVersion"],
    "defaultLocale": ["PackageIdentifier", "PackageVersion", "PackageLocale", "Publisher", "PackageName",
                      "License", "ShortDescription", "ManifestType", "ManifestVersion"],
    "installer": ["PackageIdentifier", "PackageVersion", "InstallerType", "Scope", "InstallerSwitches",
                  "ProductCode", "AppsAndFeaturesEntries", "Installers", "ManifestType", "ManifestVersion"],
}


def check(root, setup):
    problems = []
    name = os.path.basename(setup)
    m = re.fullmatch(r"cstar-(.+)-windows-x64-setup\.exe", name)
    if not m:
        return [f"'{name}' is not a setup file name"], None
    version = m.group(1)
    folder = os.path.join(root, "manifests", "c", "cstar", "cstar", version)
    if not os.path.isdir(folder):
        return [f"no folder {folder}"], folder
    present = sorted(os.listdir(folder))
    if present != sorted(FILES.values()):
        problems.append(f"{folder} holds {present}, expected {sorted(FILES.values())}")

    docs = {}
    for kind, fname in FILES.items():
        path = os.path.join(folder, fname)
        if not os.path.isfile(path):
            continue
        with open(path, encoding="utf-8") as f:
            text = f.read()
        schema = f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.{kind}.{MANIFEST_VERSION}.schema.json"
        if schema not in text.splitlines():
            problems.append(f"{fname}: no '{schema}' line")
        try:
            doc = yaml.safe_load(text)
        except yaml.YAMLError as e:
            problems.append(f"{fname}: not YAML: {e}")
            continue
        if not isinstance(doc, dict):
            problems.append(f"{fname}: not a mapping")
            continue
        docs[kind] = doc
        for key in REQUIRED[kind]:
            if key not in doc or doc[key] in (None, "", [], {}):
                problems.append(f"{fname}: {key} is missing or empty")
        if doc.get("ManifestType") != kind:
            problems.append(f"{fname}: ManifestType is {doc.get('ManifestType')!r}, expected {kind!r}")
        if doc.get("ManifestVersion") != MANIFEST_VERSION:
            problems.append(f"{fname}: ManifestVersion is {doc.get('ManifestVersion')!r}")
        if doc.get("PackageIdentifier") != IDENTIFIER:
            problems.append(f"{fname}: PackageIdentifier is {doc.get('PackageIdentifier')!r}")
        if doc.get("PackageVersion") != version:
            problems.append(f"{fname}: PackageVersion is {doc.get('PackageVersion')!r}, expected {version!r}")

    inst = docs.get("installer")
    if inst:
        if inst.get("InstallerType") != "nullsoft":
            problems.append(f"InstallerType is {inst.get('InstallerType')!r}, expected 'nullsoft'")
        if inst.get("Scope") != "user":
            problems.append(f"Scope is {inst.get('Scope')!r}, expected 'user'")
        switches = inst.get("InstallerSwitches") or {}
        if switches.get("Silent") != "/S" or switches.get("SilentWithProgress") != "/S":
            problems.append(f"InstallerSwitches are {switches!r}, expected Silent and SilentWithProgress '/S'")
        if inst.get("ProductCode") != "cstar":
            problems.append(f"ProductCode is {inst.get('ProductCode')!r}, expected 'cstar' (cstar.nsi's uninstall key)")
        codes = {c.get("InstallerReturnCode"): c.get("ReturnResponse") for c in inst.get("ExpectedReturnCodes") or []}
        if codes != {2: "invalidParameter", 3: "packageInUse"}:
            problems.append(f"ExpectedReturnCodes are {codes!r}, expected 2 invalidParameter and 3 packageInUse")
        entries = inst.get("AppsAndFeaturesEntries") or []
        if len(entries) != 1 or entries[0].get("DisplayName") != f"cstar {version}" \
                or entries[0].get("DisplayVersion") != version or entries[0].get("ProductCode") != "cstar":
            problems.append(f"AppsAndFeaturesEntries are {entries!r}, expected one 'cstar {version}' entry")
        installers = inst.get("Installers") or []
        if len(installers) != 1:
            problems.append(f"{len(installers)} installers, expected 1")
        else:
            i = installers[0]
            if i.get("Architecture") != "x64":
                problems.append(f"Architecture is {i.get('Architecture')!r}, expected 'x64'")
            url = str(i.get("InstallerUrl", ""))
            if not url.startswith("https://") or not url.endswith("/" + name):
                problems.append(f"InstallerUrl {url!r} is not an https URL ending in /{name}")
            with open(setup, "rb") as f:
                sha = hashlib.sha256(f.read()).hexdigest().upper()
            if i.get("InstallerSha256") != sha:
                problems.append(f"InstallerSha256 is {i.get('InstallerSha256')!r}, the setup's is {sha}")
    return problems, folder


def self_test(root, setup):
    """Each corruption must be caught; returns the corruptions that weren't."""
    version = re.fullmatch(r"cstar-(.+)-windows-x64-setup\.exe", os.path.basename(setup)).group(1)
    rel = os.path.join("manifests", "c", "cstar", "cstar", version)
    inst = FILES["installer"]
    loc = FILES["defaultLocale"]

    def edit(fname, old, new):
        def f(folder):
            path = os.path.join(folder, fname)
            with open(path, encoding="utf-8") as fh:
                text = fh.read()
            if old not in text:
                raise AssertionError(f"self-test: '{old}' not in {fname}")
            with open(path, "w", encoding="utf-8") as fh:
                fh.write(text.replace(old, new, 1))
        return f

    def drop_line(fname, prefix):
        def f(folder):
            path = os.path.join(folder, fname)
            with open(path, encoding="utf-8") as fh:
                lines = fh.read().splitlines(keepends=True)
            kept = [l for l in lines if not l.startswith(prefix)]
            if len(kept) == len(lines):
                raise AssertionError(f"self-test: no line '{prefix}' in {fname}")
            with open(path, "w", encoding="utf-8") as fh:
                fh.write("".join(kept))
        return f

    def remove(fname):
        return lambda folder: os.remove(os.path.join(folder, fname))

    def wrong_hash(folder):
        path = os.path.join(folder, inst)
        with open(path, encoding="utf-8") as fh:
            text = fh.read()
        text = re.sub(r'InstallerSha256: "([0-9A-F])', lambda m: 'InstallerSha256: "' + ("0" if m.group(1) != "0" else "1"), text)
        with open(path, "w", encoding="utf-8") as fh:
            fh.write(text)

    corruptions = {
        "wrong hash": wrong_hash,
        "wrong version": edit(loc, f'PackageVersion: "{version}"', 'PackageVersion: "9.9.9"'),
        "missing License": drop_line(loc, "License:"),
        "missing installer file": remove(inst),
        "wrong ProductCode": edit(inst, 'ProductCode: "cstar"\n', 'ProductCode: "cstar-x"\n'),
    }
    missed = []
    for label, corrupt in corruptions.items():
        tmp = tempfile.mkdtemp(prefix="winget-selftest-")
        try:
            shutil.copytree(os.path.join(root, rel), os.path.join(tmp, rel))
            corrupt(os.path.join(tmp, rel))
            problems, _ = check(tmp, setup)
            print(f"self-test: {label}: {'caught' if problems else 'MISSED'}")
            if not problems:
                missed.append(label)
        finally:
            shutil.rmtree(tmp)
    return missed


def main(argv):
    args = argv[1:]
    selftest = bool(args) and args[0] == "--self-test"
    if selftest:
        args = args[1:]
    if len(args) != 2:
        print("usage: check_winget_manifests.py [--self-test] <dir> <setup.exe>", file=sys.stderr)
        return 2
    root, setup = args
    problems, folder = check(root, setup)
    if problems:
        for p in problems:
            print(f"winget: {p}")
        return 1
    print(f"winget: ok ({folder})")
    if selftest:
        missed = self_test(root, setup)
        if missed:
            print(f"winget: the self-test missed: {', '.join(missed)}")
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
