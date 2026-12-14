#!/usr/bin/env python3
"""Write the winget manifests for the cstar setup program.

usage: make-manifests.py <setup.exe> <version> <url base> <out dir>

Writes <out dir>/manifests/c/cstar/cstar/<version>/ in winget's multi-file
format (ManifestVersion 1.9.0): the version, defaultLocale and installer
manifests that a pull request to microsoft/winget-pkgs adds. The installer's
URL is <url base>/<setup file name>, and its SHA256 is the given file's, so
the manifests describe exactly that file as it will be published.

`make winget` runs this after `make dist` and then checks the result with
tests/dist/check_winget_manifests.py (docs/development/building-and-testing.md,
"Building the packages"). The values that tie the manifests to the setup come
from tools/dist/windows/cstar.nsi: a per-user NSIS install (Scope user,
silent switch /S, folder /D=), the Apps entry under the uninstall key "cstar"
(ProductCode) named "cstar <version>", and the exit codes 2 (the folder can't
be used) and 3 (cstar is running).

Python standard library only; the YAML is written by hand, with every string
double-quoted (JSON string syntax is valid YAML), so no value can change type.
"""

import datetime
import hashlib
import json
import os
import re
import sys

MANIFEST_VERSION = "1.9.0"
IDENTIFIER = "cstar.cstar"
REPO = "https://github.com/Lord-hiren/cstar"
PRODUCT_CODE = "cstar"  # the NSIS UNINST_KEY name (cstar.nsi)
SCHEMA = "https://aka.ms/winget-manifest.{}.{}.schema.json"


def q(value):
    return json.dumps(value, ensure_ascii=False)


def header(kind):
    return (
        "# Created by tools/dist/winget/make-manifests.py\n"
        f"# yaml-language-server: $schema={SCHEMA.format(kind, MANIFEST_VERSION)}\n"
        "\n"
    )


def license_id(repo_root):
    try:
        with open(os.path.join(repo_root, "LICENSE"), encoding="utf-8") as f:
            first = f.readline().strip()
    except OSError:
        first = ""
    return "MIT" if first == "MIT License" else "Proprietary"


def release_date():
    epoch = os.environ.get("SOURCE_DATE_EPOCH")
    if epoch:
        day = datetime.datetime.fromtimestamp(int(epoch), datetime.timezone.utc).date()
    else:
        day = datetime.date.today()
    return day.isoformat()


def main(argv):
    if len(argv) != 5:
        print("usage: make-manifests.py <setup.exe> <version> <url base> <out dir>", file=sys.stderr)
        return 2
    setup, version, url_base, out = argv[1:]
    name = os.path.basename(setup)
    if name != f"cstar-{version}-windows-x64-setup.exe":
        print(f"make-manifests: '{name}' is not the setup of version {version}", file=sys.stderr)
        return 2
    if not re.fullmatch(r"https://\S+", url_base):
        print(f"make-manifests: the URL base must start with https://: '{url_base}'", file=sys.stderr)
        return 2
    with open(setup, "rb") as f:
        sha = hashlib.sha256(f.read()).hexdigest().upper()
    url = url_base.rstrip("/") + "/" + name
    repo_root = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", ".."))

    folder = os.path.join(out, "manifests", "c", "cstar", "cstar", version)
    os.makedirs(folder, exist_ok=True)
    common = (
        f"PackageIdentifier: {q(IDENTIFIER)}\n"
        f"PackageVersion: {q(version)}\n"
    )

    files = {}
    files[f"{IDENTIFIER}.yaml"] = (
        header("version")
        + common
        + 'DefaultLocale: "en-US"\n'
        + 'ManifestType: "version"\n'
        + f"ManifestVersion: {q(MANIFEST_VERSION)}\n"
    )
    files[f"{IDENTIFIER}.locale.en-US.yaml"] = (
        header("defaultLocale")
        + common
        + 'PackageLocale: "en-US"\n'
        + 'Publisher: "cstar project"\n'
        + f"PublisherUrl: {q(REPO)}\n"
        + f"PublisherSupportUrl: {q(REPO + '/issues')}\n"
        + 'PackageName: "cstar"\n'
        + f"PackageUrl: {q(REPO)}\n"
        + f"License: {q(license_id(repo_root))}\n"
        + f"LicenseUrl: {q(REPO + '/blob/main/LICENSE')}\n"
        + 'ShortDescription: "A Python-like language compiled to native code through C, with its C compiler included."\n'
        + 'Description: "cstar is a Python-like language for security tooling and fast scripts. The cstar command compiles a .cst program to a native executable with the bundled clang, so nothing else needs to be installed."\n'
        + 'Moniker: "cstar"\n'
        + "Tags:\n"
        + '- "programming-language"\n'
        + '- "compiler"\n'
        + '- "cli"\n'
        + f"ReleaseNotesUrl: {q(REPO + '/releases/tag/v' + version)}\n"
        + 'ManifestType: "defaultLocale"\n'
        + f"ManifestVersion: {q(MANIFEST_VERSION)}\n"
    )
    files[f"{IDENTIFIER}.installer.yaml"] = (
        header("installer")
        + common
        + 'Platform:\n- "Windows.Desktop"\n'
        + 'MinimumOSVersion: "10.0.0.0"\n'
        + 'InstallerType: "nullsoft"\n'
        + 'Scope: "user"\n'
        + 'InstallModes:\n- "interactive"\n- "silent"\n- "silentWithProgress"\n'
        + "InstallerSwitches:\n"
        + '  Silent: "/S"\n'
        + '  SilentWithProgress: "/S"\n'
        + '  InstallLocation: "/D=<INSTALLPATH>"\n'
        + "ExpectedReturnCodes:\n"
        + "- InstallerReturnCode: 2\n"
        + '  ReturnResponse: "invalidParameter"\n'
        + "- InstallerReturnCode: 3\n"
        + '  ReturnResponse: "packageInUse"\n'
        + 'UpgradeBehavior: "install"\n'
        + "Commands:\n"
        + '- "cstar"\n'
        + f"ProductCode: {q(PRODUCT_CODE)}\n"
        + f"ReleaseDate: {q(release_date())}\n"
        + "AppsAndFeaturesEntries:\n"
        + f"- DisplayName: {q('cstar ' + version)}\n"
        + '  Publisher: "cstar project"\n'
        + f"  DisplayVersion: {q(version)}\n"
        + f"  ProductCode: {q(PRODUCT_CODE)}\n"
        + "Installers:\n"
        + '- Architecture: "x64"\n'
        + f"  InstallerUrl: {q(url)}\n"
        + f"  InstallerSha256: {q(sha)}\n"
        + 'ManifestType: "installer"\n'
        + f"ManifestVersion: {q(MANIFEST_VERSION)}\n"
    )

    for fname, text in files.items():
        with open(os.path.join(folder, fname), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    print(folder)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
