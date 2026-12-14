# tests/dist/test_windows_setup.ps1 -Setup <setup.exe> -Sdk <folder> -Zip <zip>
#
# Install-tests the cstar setup program for Windows (tools/dist/windows/cstar.nsi).
# It really installs cstar for the current user, edits the user PATH and
# uninstalls cstar again, so run it only on a throwaway machine without cstar
# installed. CI runs it on fresh Windows Server runners (.github/workflows/ci.yml,
# job windows-install). The user PATH is snapshotted first; if it differs at
# the end, the snapshot is written back and the check fails.
#
# -Sdk is the SDK folder the setup was built from (build-win/sdk) and -Zip the
# portable zip built with it. Each check prints PASS <name> or FAIL <name>
# followed by indented detail lines; the last line is a summary. Exit code 0
# when every check passed, 1 otherwise, 2 when the machine is not suitable.
#
#   install        the setup runs silently into a new folder whose name has a
#                  space and an e-acute, and exits with 0
#   files          the installed files are byte-identical to the SDK, plus
#                  uninstall.exe
#   apps_entry     the Apps entry names the version and the folder
#   path_added     the user PATH holds <folder>\bin exactly once
#   new_terminal   a new process that takes PATH from the registry finds this
#                  cstar first, and --version, run, build and the built .exe work
#   extension_finds_cli
#                  the VS Code extension's CLI lookup (editors/vscode/src/cli.js),
#                  run by node with this process's PATH (from before the install,
#                  like a VS Code started earlier), picks <folder>\bin\cstar.exe
#                  through the folder the setup recorded in HKCU\Software\cstar
#   reinstall      the setup run again into the same folder exits with 0 and
#                  leaves one PATH entry
#   uninstall      the uninstaller removes the folder, both HKCU keys and the
#                  run cache
#   path_restored  the user PATH value and its registry kind equal the snapshot
#   zip            the zip holds the SDK's files, byte-identical, under one top
#                  folder named like the zip
#
# Windows PowerShell 5.1 compatible and ASCII-only: 5.1 reads a script without
# a BOM in the ANSI code page, so the e-acute is built with [char].

param(
    [Parameter(Mandatory = $true)][string]$Setup,
    [Parameter(Mandatory = $true)][string]$Sdk,
    [Parameter(Mandatory = $true)][string]$Zip
)
$ErrorActionPreference = 'Stop'

$leaf = Split-Path -Leaf $Setup
if ($leaf -notmatch '^cstar-(.+)-windows-x64-setup\.exe$') {
    Write-Output "error: cannot read the version from the setup's name: $leaf"
    exit 2
}
$version = $Matches[1]
$Setup = (Resolve-Path -LiteralPath $Setup).Path
$Sdk = (Resolve-Path -LiteralPath $Sdk).Path
$Zip = (Resolve-Path -LiteralPath $Zip).Path

$eAcute = [string][char]0x00E9
$dir = Join-Path $env:LOCALAPPDATA ('Programs\cstar test ' + $eAcute)
$bin = Join-Path $dir 'bin'
$appKey = 'HKCU:\Software\cstar'
$uninstKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\cstar'
$cache = Join-Path $env:LOCALAPPDATA 'cstar'
$work = Join-Path ([IO.Path]::GetTempPath()) ('cstar-setup-test-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
$utf8 = New-Object System.Text.UTF8Encoding($false)

if ((Test-Path $uninstKey) -or (Test-Path -LiteralPath $dir)) {
    Write-Output "error: cstar is already installed here (or $dir exists); run this on a throwaway machine"
    exit 2
}
New-Item -ItemType Directory -Path $work | Out-Null

$script:passed = 0
$script:failed = 0
$script:timing = ''

# Check <name> { param($p) ... $p.Add('problem') ... }: PASS when the block
# adds no problem and throws nothing, else FAIL with the problems.
function Check([string]$name, [scriptblock]$body) {
    $problems = New-Object System.Collections.Generic.List[string]
    try { & $body $problems | Out-Null } catch { $problems.Add('error: ' + $_.Exception.Message) }
    if ($problems.Count -eq 0) {
        $script:passed++
        Write-Output "PASS $name"
    } else {
        $script:failed++
        Write-Output "FAIL $name"
        foreach ($line in $problems) { Write-Output ('  ' + $line) }
    }
}

# The user PATH as stored: value (unexpanded) and registry kind, or absent.
function Get-UserPath {
    $k = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment')
    try {
        if (@($k.GetValueNames()) -notcontains 'Path') {
            return [pscustomobject]@{ Exists = $false; Value = $null; Kind = 'absent' }
        }
        $v = $k.GetValue('Path', $null, [Microsoft.Win32.RegistryValueOptions]::DoNotExpandEnvironmentNames)
        return [pscustomobject]@{ Exists = $true; Value = [string]$v; Kind = [string]$k.GetValueKind('Path') }
    } finally { $k.Close() }
}

# How many entries of a PATH value name <folder> (quotes, spaces and a
# trailing backslash ignored, case-insensitive).
function Count-Entry([string]$value, [string]$folder) {
    $n = 0
    if ($value) {
        foreach ($entry in $value -split ';') {
            $e = $entry.Trim().Trim('"').TrimEnd('\')
            if ($e -ieq $folder.TrimEnd('\')) { $n++ }
        }
    }
    return $n
}

# Relative path -> SHA-256 of every file under <root>.
function Get-TreeHashes([string]$root) {
    $root = (Get-Item -LiteralPath $root).FullName.TrimEnd('\')
    $map = @{}
    foreach ($f in Get-ChildItem -LiteralPath $root -Recurse -File -Force) {
        $map[$f.FullName.Substring($root.Length + 1)] = (Get-FileHash -LiteralPath $f.FullName -Algorithm SHA256).Hash
    }
    return $map
}

# Adds a problem for each file missing, different or extra (at most 10 lines).
function Compare-Trees($expected, $actual, $p, [string[]]$extraAllowed) {
    $lines = New-Object System.Collections.Generic.List[string]
    foreach ($k in $expected.Keys) {
        if (-not $actual.ContainsKey($k)) { $lines.Add("missing: $k") }
        elseif ($actual[$k] -ne $expected[$k]) { $lines.Add("differs: $k") }
    }
    foreach ($k in $actual.Keys) {
        if (-not $expected.ContainsKey($k) -and $extraAllowed -notcontains $k) { $lines.Add("extra: $k") }
    }
    if ($lines.Count -gt 0) {
        foreach ($l in ($lines | Select-Object -First 10)) { $p.Add($l) }
        if ($lines.Count -gt 10) { $p.Add("... and $($lines.Count - 10) more") }
    }
}

# Runs <command> in cmd.exe with PATH = machine PATH + user PATH from the
# registry, as a terminal opened after the install would have it.
function Invoke-NewTerminal([string]$command) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = Join-Path $env:SystemRoot 'System32\cmd.exe'
    $psi.Arguments = '/d /s /c "' + $command + '"'
    $psi.WorkingDirectory = $work
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.EnvironmentVariables['PATH'] = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' +
        [Environment]::GetEnvironmentVariable('Path', 'User')
    $sw = [Diagnostics.Stopwatch]::StartNew()
    $proc = [Diagnostics.Process]::Start($psi)
    $out = $proc.StandardOutput.ReadToEndAsync()
    $err = $proc.StandardError.ReadToEndAsync()
    $proc.WaitForExit()
    $sw.Stop()
    return [pscustomobject]@{
        Code = $proc.ExitCode; Out = ($out.Result -replace "`r", ''); Err = $err.Result; Ms = $sw.ElapsedMilliseconds
    }
}

function Run-Setup {
    $proc = Start-Process -FilePath $Setup -ArgumentList ('/S /D=' + $dir) -Wait -PassThru
    return $proc.ExitCode
}

$snapshot = Get-UserPath
Write-Output "cstar $version setup test; user PATH before: $($snapshot.Kind), $(if ($snapshot.Exists) { $snapshot.Value.Length } else { 0 }) characters"
$sdkHashes = Get-TreeHashes $Sdk

Check 'install' {
    param($p)
    $code = Run-Setup
    if ($code -ne 0) { $p.Add("the setup exited with $code") }
    if (-not (Test-Path -LiteralPath (Join-Path $bin 'cstar.exe'))) { $p.Add("no $bin\cstar.exe") }
}

Check 'files' {
    param($p)
    Compare-Trees $sdkHashes (Get-TreeHashes $dir) $p @('uninstall.exe')
}

Check 'apps_entry' {
    param($p)
    $entry = Get-ItemProperty -Path $uninstKey
    if ($entry.DisplayVersion -ne $version) { $p.Add("DisplayVersion is '$($entry.DisplayVersion)', expected '$version'") }
    if ($entry.InstallLocation -ne $dir) { $p.Add("InstallLocation is '$($entry.InstallLocation)'") }
}

Check 'path_added' {
    param($p)
    $now = Get-UserPath
    $n = Count-Entry $now.Value $bin
    if ($n -ne 1) { $p.Add("the user PATH names $bin $n times") }
    $kind = if ($snapshot.Exists) { $snapshot.Kind } else { 'ExpandString' }
    if ($now.Kind -ne $kind) { $p.Add("the user PATH's kind is $($now.Kind), expected $kind") }
}

Check 'new_terminal' {
    param($p)
    $first = $null
    $full = [Environment]::GetEnvironmentVariable('Path', 'Machine') + ';' + [Environment]::GetEnvironmentVariable('Path', 'User')
    foreach ($entry in $full -split ';') {
        # .NET, not Join-Path: Join-Path throws on a drive that does not exist.
        $d = [Environment]::ExpandEnvironmentVariables($entry.Trim().Trim('"'))
        $found = $false
        if ($d) { try { $found = [IO.File]::Exists([IO.Path]::Combine($d, 'cstar.exe')) } catch { } }
        if ($found) { $first = $d.TrimEnd('\'); break }
    }
    if ($first -ne $bin) { $p.Add("the first cstar.exe on the new PATH is in '$first', expected '$bin'") }

    [IO.File]::WriteAllText((Join-Path $work 'hello.cst'), "print(`"hello from the setup`")`n", $utf8)
    $r = Invoke-NewTerminal 'cstar --version'
    if ($r.Code -ne 0 -or $r.Out -ne "cstar $version`n") { $p.Add("cstar --version: exit $($r.Code), output '$($r.Out.Trim())' $($r.Err.Trim())") }
    $r = Invoke-NewTerminal 'cstar run hello.cst'
    $firstRun = $r.Ms
    if ($r.Code -ne 0 -or $r.Out -ne "hello from the setup`n") { $p.Add("cstar run: exit $($r.Code), output '$($r.Out.Trim())' $($r.Err.Trim())") }
    $r = Invoke-NewTerminal 'cstar run hello.cst'
    $script:timing = "first run $([math]::Round($firstRun / 1000.0, 2)) s, cached $([math]::Round($r.Ms / 1000.0, 2)) s"
    $r = Invoke-NewTerminal 'cstar build hello.cst -o hello.exe'
    if ($r.Code -ne 0) { $p.Add("cstar build: exit $($r.Code) $($r.Err.Trim())") }
    $r = Invoke-NewTerminal '.\hello.exe'
    if ($r.Code -ne 0 -or $r.Out -ne "hello from the setup`n") { $p.Add("hello.exe: exit $($r.Code), output '$($r.Out.Trim())' $($r.Err.Trim())") }
}

Check 'extension_finds_cli' {
    param($p)
    $node = Get-Command node -ErrorAction SilentlyContinue
    if (-not $node) { $p.Add('node is not on PATH'); return }
    $cliJs = Join-Path $PSScriptRoot '..\..\editors\vscode\src\cli.js'
    $cliJs = (Resolve-Path -LiteralPath $cliJs).Path
    # The expected path goes in through the environment (UTF-16 to node), and
    # node answers in ASCII, so the e-acute in the folder name survives.
    $js = Join-Path $work 'finds_cli.js'
    $code = @(
        "const fs = require('fs');",
        "const cli = require(process.env.CSTAR_TEST_CLIJS);",
        "const list = cli.cliLocations('cstar');",
        "const found = list.slice(1).find((c) => fs.existsSync(c)) || '';",
        "const want = process.env.CSTAR_TEST_EXPECT;",
        "if (found.toLowerCase() === want.toLowerCase()) { console.log('ok'); }",
        "else { console.log('found ' + JSON.stringify(found) + ' in ' + JSON.stringify(list)); }"
    ) -join "`n"
    [IO.File]::WriteAllText($js, $code + "`n", $utf8)
    $env:CSTAR_TEST_CLIJS = $cliJs
    $env:CSTAR_TEST_EXPECT = Join-Path $bin 'cstar.exe'
    try {
        $out = (& $node.Source $js 2>&1 | Out-String).Trim()
    } finally {
        Remove-Item Env:CSTAR_TEST_CLIJS, Env:CSTAR_TEST_EXPECT -ErrorAction SilentlyContinue
    }
    if ($out -ne 'ok') { $p.Add("cliLocations: $out") }
}

Check 'reinstall' {
    param($p)
    $code = Run-Setup
    if ($code -ne 0) { $p.Add("the setup exited with $code") }
    $n = Count-Entry (Get-UserPath).Value $bin
    if ($n -ne 1) { $p.Add("after reinstalling, the user PATH names $bin $n times") }
    $entry = Get-ItemProperty -Path $uninstKey
    if ($entry.DisplayVersion -ne $version) { $p.Add("DisplayVersion is '$($entry.DisplayVersion)'") }
}

Check 'uninstall' {
    param($p)
    # The NSIS uninstaller copies itself to %TEMP% and returns at once; the
    # copy does the work, deleting the registry keys last.
    Start-Process -FilePath (Join-Path $dir 'uninstall.exe') -ArgumentList '/S' -Wait | Out-Null
    $deadline = (Get-Date).AddSeconds(120)
    while ((Get-Date) -lt $deadline) {
        if (-not (Test-Path -LiteralPath $dir) -and -not (Test-Path $uninstKey) -and -not (Test-Path $appKey)) { break }
        Start-Sleep -Milliseconds 500
    }
    if (Test-Path -LiteralPath $dir) {
        $left = @(Get-ChildItem -LiteralPath $dir -Recurse -Force | Select-Object -First 5 | ForEach-Object { $_.FullName })
        $p.Add("$dir is still there: $($left -join ', ')")
    }
    if (Test-Path $uninstKey) { $p.Add("the Apps entry $uninstKey is still there") }
    if (Test-Path $appKey) { $p.Add("$appKey is still there") }
    if (Test-Path -LiteralPath $cache) { $p.Add("the run cache $cache is still there") }
}

Check 'path_restored' {
    param($p)
    $now = Get-UserPath
    if ($now.Exists -ne $snapshot.Exists -or $now.Kind -ne $snapshot.Kind -or -not ($now.Value -ceq $snapshot.Value)) {
        $p.Add("before: $($snapshot.Kind), $($snapshot.Value)")
        $p.Add("after:  $($now.Kind), $($now.Value)")
        $k = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey('Environment', $true)
        try {
            if ($snapshot.Exists) {
                $k.SetValue('Path', $snapshot.Value, [Microsoft.Win32.RegistryValueKind]$snapshot.Kind)
            } else {
                $k.DeleteValue('Path', $false)
            }
        } finally { $k.Close() }
        $p.Add('the snapshot has been written back')
    }
}

Check 'zip' {
    param($p)
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $unzipped = Join-Path $work 'zip'
    [IO.Compression.ZipFile]::ExtractToDirectory($Zip, $unzipped)
    $tops = @(Get-ChildItem -LiteralPath $unzipped -Force)
    $want = [IO.Path]::GetFileNameWithoutExtension($Zip)
    if ($tops.Count -ne 1 -or $tops[0].Name -ne $want -or -not $tops[0].PSIsContainer) {
        $p.Add("the zip's top level is '$(($tops | ForEach-Object { $_.Name }) -join ', ')', expected one folder '$want'")
    } else {
        Compare-Trees $sdkHashes (Get-TreeHashes $tops[0].FullName) $p @()
    }
}

Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
Write-Output "install: $script:passed passed, $script:failed failed ($script:timing; $([Environment]::OSVersion.VersionString))"
if ($script:failed -gt 0) { exit 1 }
exit 0
