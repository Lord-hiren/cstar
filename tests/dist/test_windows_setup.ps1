# tests/dist/test_windows_setup.ps1 -Setup <setup.exe> -Sdk <folder> -Zip <zip>
#                                   [-OldSetup <older setup.exe>]
#                                   [-ExpectSigner <subject>|*|unsigned]
#
# Install-tests the cstar setup program for Windows (tools/dist/windows/cstar.nsi).
# It really installs cstar for the current user, edits the user PATH and
# uninstalls cstar again, so run it only on a throwaway machine without cstar
# installed. CI runs it on fresh Windows Server runners (.github/workflows/ci.yml,
# job windows-install). The user PATH is snapshotted first; if it differs at
# the end, the snapshot is written back and the check fails.
#
# -Sdk is the SDK folder the setup was built from (build-win/sdk) and -Zip the
# portable zip built with it. -OldSetup is the same setup built under a lower
# version (make dist-windows VERSION=... DIST=dist-old; CI passes it): the
# upgrade checks run first and leave the machine as they found it. Without it
# they print SKIP, which counts as a failure when CI=true. Each check prints PASS <name> or FAIL <name>
# followed by indented detail lines; the last line is a summary. Exit code 0
# when every check passed, 1 otherwise, 2 when the machine is not suitable.
#
#   upgrade_other_folder
#                  the older setup in folder A, then this one in B: A is gone
#                  (files and PATH entry), B is on PATH once, InstallDir and
#                  the Apps entry name B and this version
#   upgrade_same_folder
#                  the older setup, plus a stray file in bin\ and toolchain\,
#                  then this one in the same folder: the files equal the SDK,
#                  PATH holds the folder once, the version is this one
#   upgrade_while_running
#                  with cstar.exe running from the folder the setup exits with
#                  3 and changes nothing; once it has ended the setup succeeds
#   upgrade_cleanup
#                  the uninstaller leaves no folder and the user PATH as before
#   install        the setup runs silently into a new folder whose name has a
#                  space and an e-acute, and exits with 0
#   signatures     (with -ExpectSigner) the setup, the installed bin\cstar.exe
#                  and the zip's bin\cstar.exe carry an Authenticode signature
#                  whose signer's subject contains <subject>; '*' accepts any
#                  signer. Unless the signer is the test certificate ("cstar
#                  test signing") or '*', the status must also be Valid.
#                  'unsigned' (a release tag built before SignPath is set
#                  up) instead requires all three to have status NotSigned.
#                  Without -ExpectSigner: SKIP (a failure when CI=true)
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
#   apps_at_logon  cstar enable writes the Run value cstar-apps; its command, run
#                  as Windows does at logon, starts the stopped app; disable
#                  removes the value and leaves the app running
#   uninstall      the uninstaller removes the folder, both HKCU keys, the
#                  Run value and the run cache, but not the apps' data
#   path_restored  the user PATH value and its registry kind equal the snapshot
#   zip            the zip holds the SDK's files, byte-identical, under one top
#                  folder named like the zip
#
# Windows PowerShell 5.1 compatible and ASCII-only: 5.1 reads a script without
# a BOM in the ANSI code page, so the e-acute is built with [char].

param(
    [Parameter(Mandatory = $true)][string]$Setup,
    [Parameter(Mandatory = $true)][string]$Sdk,
    [Parameter(Mandatory = $true)][string]$Zip,
    [string]$OldSetup = '',
    [string]$ExpectSigner = ''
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
$oldVersion = ''
if ($OldSetup) {
    $oldLeaf = Split-Path -Leaf $OldSetup
    if ($oldLeaf -notmatch '^cstar-(.+)-windows-x64-setup\.exe$') {
        Write-Output "error: cannot read the version from the older setup's name: $oldLeaf"
        exit 2
    }
    $oldVersion = $Matches[1]
    $OldSetup = (Resolve-Path -LiteralPath $OldSetup).Path
}

$eAcute = [string][char]0x00E9
$dir = Join-Path $env:LOCALAPPDATA ('Programs\cstar test ' + $eAcute)
$bin = Join-Path $dir 'bin'
$dirOld = Join-Path $env:LOCALAPPDATA ('Programs\cstar old ' + $eAcute)
$appKey = 'HKCU:\Software\cstar'
$uninstKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\cstar'
$cache = Join-Path $env:LOCALAPPDATA 'cstar'
$appData = Join-Path $env:LOCALAPPDATA 'cstar-state'
$runKey = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$work = Join-Path ([IO.Path]::GetTempPath()) ('cstar-setup-test-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
$utf8 = New-Object System.Text.UTF8Encoding($false)

if ((Test-Path $uninstKey) -or (Test-Path -LiteralPath $appData) -or (Test-Path -LiteralPath $dir) -or (Test-Path -LiteralPath $dirOld)) {
    Write-Output "error: cstar is already installed here (or $dir, $dirOld or $appData exists); run this on a throwaway machine"
    exit 2
}
New-Item -ItemType Directory -Path $work | Out-Null

$script:passed = 0
$script:failed = 0
$script:timing = ''

# Check <name> { param($p) ... $p.Add('problem') ... }: PASS when the block
# adds no problem and throws nothing, else FAIL with the problems.
# Skip <name> <reason>: SKIP, which CI=true counts as a failure.
function Skip([string]$name, [string]$reason) {
    if ($env:CI -eq 'true') {
        $script:failed++
        Write-Output "FAIL $name"
        Write-Output "  skipped under CI=true: $reason"
    } else {
        Write-Output "SKIP $name ($reason)"
    }
}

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

# The Run value that starts the enabled apps at logon; '' without one.
function Get-RunValue {
    $k = Get-Item -Path $runKey -ErrorAction SilentlyContinue
    if ($k) { return [string]$k.GetValue('cstar-apps', '') }
    return ''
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

function Run-SetupAt([string]$exe, [string]$folder) {
    $proc = Start-Process -FilePath $exe -ArgumentList ('/S /D=' + $folder) -Wait -PassThru
    return $proc.ExitCode
}

function Run-Setup { return Run-SetupAt $Setup $dir }

# Runs <folder>\uninstall.exe /S and waits until it has finished; returns
# the problems (what is left).
function Uninstall-At([string]$folder) {
    $left = New-Object System.Collections.Generic.List[string]
    # The NSIS uninstaller copies itself to %TEMP% and returns at once; the
    # copy does the work, deleting the registry keys last.
    Start-Process -FilePath (Join-Path $folder 'uninstall.exe') -ArgumentList '/S' -Wait | Out-Null
    $deadline = (Get-Date).AddSeconds(120)
    while ((Get-Date) -lt $deadline) {
        if (-not (Test-Path -LiteralPath $folder) -and -not (Test-Path $uninstKey) -and -not (Test-Path $appKey)) { break }
        Start-Sleep -Milliseconds 500
    }
    if (Test-Path -LiteralPath $folder) {
        $files = @(Get-ChildItem -LiteralPath $folder -Recurse -Force | Select-Object -First 5 | ForEach-Object { $_.FullName })
        $left.Add("$folder is still there: $($files -join ', ')")
    }
    if (Test-Path $uninstKey) { $left.Add("the Apps entry $uninstKey is still there") }
    if (Test-Path $appKey) { $left.Add("$appKey is still there") }
    return ,$left
}

# Apps entries whose DisplayName starts with cstar (there must be one at most).
function Count-AppsEntries {
    $n = 0
    foreach ($k in Get-ChildItem 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall' -ErrorAction SilentlyContinue) {
        $name = (Get-ItemProperty -Path $k.PSPath -ErrorAction SilentlyContinue).DisplayName
        if ($name -and $name -like 'cstar*') { $n++ }
    }
    return $n
}

# Problems when the install in <folder> isn't this version, alone on PATH.
function Check-Installed($p, [string]$folder) {
    $entry = Get-ItemProperty -Path $uninstKey
    if ($entry.DisplayVersion -ne $version) { $p.Add("DisplayVersion is '$($entry.DisplayVersion)', expected '$version'") }
    if ($entry.InstallLocation -ne $folder) { $p.Add("InstallLocation is '$($entry.InstallLocation)', expected '$folder'") }
    $recorded = (Get-ItemProperty -Path $appKey).InstallDir
    if ($recorded -ne $folder) { $p.Add("HKCU\Software\cstar InstallDir is '$recorded', expected '$folder'") }
    $n = Count-Entry (Get-UserPath).Value (Join-Path $folder 'bin')
    if ($n -ne 1) { $p.Add("the user PATH names $folder\bin $n times") }
    $n = Count-AppsEntries
    if ($n -ne 1) { $p.Add("$n Apps entries start with cstar") }
    $out = (& (Join-Path $folder 'bin\cstar.exe') --version) -join "`n"
    if ($out -ne "cstar $version") { $p.Add("cstar --version says '$out'") }
}

$snapshot = Get-UserPath
Write-Output "cstar $version setup test; user PATH before: $($snapshot.Kind), $(if ($snapshot.Exists) { $snapshot.Value.Length } else { 0 }) characters"
$sdkHashes = Get-TreeHashes $Sdk

if (-not $OldSetup) {
    foreach ($n in 'upgrade_other_folder', 'upgrade_same_folder', 'upgrade_while_running', 'upgrade_cleanup') {
        Skip $n 'no -OldSetup'
    }
} else {
    Check 'upgrade_other_folder' {
        param($p)
        $code = Run-SetupAt $OldSetup $dirOld
        if ($code -ne 0) { $p.Add("the older setup exited with $code"); return }
        $old = (Get-ItemProperty -Path $uninstKey).DisplayVersion
        if ($old -ne $oldVersion) { $p.Add("the older setup's DisplayVersion is '$old', expected '$oldVersion'") }
        # As if an app had been enabled with the older install.
        if (-not (Test-Path $runKey)) { New-Item -Path $runKey | Out-Null }
        Set-ItemProperty -Path $runKey -Name 'cstar-apps' -Value ('"' + $dirOld + '\bin\cstar.exe" "--start-enabled"')
        $code = Run-Setup
        if ($code -ne 0) { $p.Add("the setup exited with $code"); return }
        $want = '"' + $bin + '\cstar.exe" "--start-enabled"'
        if ((Get-RunValue) -ne $want) { $p.Add("the Run value is '$(Get-RunValue)', expected '$want'") }
        if (Test-Path -LiteralPath $dirOld) { $p.Add("the older folder $dirOld is still there") }
        $n = Count-Entry (Get-UserPath).Value (Join-Path $dirOld 'bin')
        if ($n -ne 0) { $p.Add("the user PATH still names $dirOld\bin $n times") }
        Check-Installed $p $dir
    }

    Check 'upgrade_same_folder' {
        param($p)
        foreach ($l in (Uninstall-At $dir)) { $p.Add("before the older install: $l") }
        $code = Run-SetupAt $OldSetup $dir
        if ($code -ne 0) { $p.Add("the older setup exited with $code"); return }
        [IO.File]::WriteAllText((Join-Path $bin 'stale.dll'), "left by an older version`n", $utf8)
        [IO.File]::WriteAllText((Join-Path $dir 'toolchain\stale.txt'), "left by an older version`n", $utf8)
        $code = Run-Setup
        if ($code -ne 0) { $p.Add("the setup exited with $code"); return }
        Compare-Trees $sdkHashes (Get-TreeHashes $dir) $p @('uninstall.exe')
        Check-Installed $p $dir
    }

    Check 'upgrade_while_running' {
        param($p)
        [IO.File]::WriteAllText((Join-Path $work 'hold.cst'), "line = input()`nprint(`"got `" + line)`n", $utf8)
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = Join-Path $bin 'cstar.exe'
        $psi.Arguments = 'run hold.cst'
        $psi.WorkingDirectory = $work
        $psi.UseShellExecute = $false
        $psi.RedirectStandardInput = $true
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        $proc = [Diagnostics.Process]::Start($psi)
        $out = $proc.StandardOutput.ReadToEndAsync()
        $err = $proc.StandardError.ReadToEndAsync()
        try {
            Start-Sleep -Seconds 2
            if ($proc.HasExited) { $p.Add("cstar run ended early: exit $($proc.ExitCode) $($err.Result)"); return }
            $before = Get-TreeHashes $dir
            $code = Run-Setup
            if ($code -ne 3) { $p.Add("with cstar.exe running the setup exited with $code, expected 3") }
            $after = Get-TreeHashes $dir
            Compare-Trees $before $after $p @()
        } finally {
            $proc.StandardInput.WriteLine('done')
            $proc.StandardInput.Close()
            if (-not $proc.WaitForExit(120000)) { $proc.Kill(); $p.Add('cstar run did not end') }
        }
        $text = $out.Result -replace "`r", ''
        if ($proc.ExitCode -ne 0 -or $text -ne "got done`n") { $p.Add("cstar run: exit $($proc.ExitCode), output '$($text.Trim())' $($err.Result.Trim())") }
        $code = Run-Setup
        if ($code -ne 0) { $p.Add("once cstar had ended the setup exited with $code") }
        Check-Installed $p $dir
    }

    Check 'upgrade_cleanup' {
        param($p)
        foreach ($l in (Uninstall-At $dir)) { $p.Add($l) }
        $now = Get-UserPath
        if ($now.Exists -ne $snapshot.Exists -or $now.Kind -ne $snapshot.Kind -or -not ($now.Value -ceq $snapshot.Value)) {
            $p.Add("the user PATH differs from the snapshot: $($now.Kind), $($now.Value)")
        }
    }
}

Check 'install' {
    param($p)
    $code = Run-Setup
    if ($code -ne 0) { $p.Add("the setup exited with $code") }
    if (-not (Test-Path -LiteralPath (Join-Path $bin 'cstar.exe'))) { $p.Add("no $bin\cstar.exe") }
}

if (-not $ExpectSigner) {
    Skip 'signatures' 'no -ExpectSigner'
} else {
    Check 'signatures' {
        param($p)
        $zipExe = Join-Path $work 'zip-cstar.exe'
        Add-Type -AssemblyName System.IO.Compression.FileSystem
        $archive = [IO.Compression.ZipFile]::OpenRead($Zip)
        try {
            $entry = $archive.Entries | Where-Object { $_.FullName -match '^[^/]+/bin/cstar\.exe$' } | Select-Object -First 1
            if ($entry) { [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $zipExe, $true) }
            else { $p.Add('the zip has no <top>/bin/cstar.exe') }
        } finally { $archive.Dispose() }
        $strict = ($ExpectSigner -ne '*') -and -not $ExpectSigner.StartsWith('cstar test signing')
        foreach ($f in @($Setup, (Join-Path $bin 'cstar.exe'), $zipExe)) {
            if (-not (Test-Path -LiteralPath $f)) { continue }
            $sig = Get-AuthenticodeSignature -LiteralPath $f
            $subject = if ($sig.SignerCertificate) { $sig.SignerCertificate.Subject } else { '' }
            $label = Split-Path -Leaf $f
            if ($ExpectSigner -eq 'unsigned') {
                if ($sig.Status -ne 'NotSigned') {
                    $p.Add("$label should be unsigned, but its status is $($sig.Status) (signer '$subject')")
                } else {
                    Write-Host "  $label is unsigned (NotSigned), as expected"
                }
            } elseif (-not $sig.SignerCertificate) {
                $p.Add("$label is not signed (status $($sig.Status))")
            } elseif ($ExpectSigner -ne '*' -and $subject -notlike ('*' + $ExpectSigner + '*')) {
                $p.Add("$label is signed by '$subject', expected '$ExpectSigner'")
            } elseif ($strict -and $sig.Status -ne 'Valid') {
                $p.Add("$label signature status is $($sig.Status): $($sig.StatusMessage)")
            } else {
                Write-Host "  $label signed by '$subject' ($($sig.Status))"
            }
        }
    }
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

Check 'apps_at_logon' {
    param($p)
    $exe = Join-Path $bin 'cstar.exe'
    # Its output goes to files: a pipe here would hide a supervisor that keeps it open.
    function Cstar([string]$arguments, [int]$want) {
        $r = Start-Process -FilePath $exe -ArgumentList $arguments -WorkingDirectory $work -PassThru -WindowStyle Hidden `
            -RedirectStandardOutput (Join-Path $work 'pm.out') -RedirectStandardError (Join-Path $work 'pm.err')
        $null = $r.Handle  # without it ExitCode stays empty in Windows PowerShell
        if (-not $r.WaitForExit(120000)) { $r.Kill(); $p.Add("cstar $arguments did not end"); return '' }
        $text = [IO.File]::ReadAllText((Join-Path $work 'pm.out')) + [IO.File]::ReadAllText((Join-Path $work 'pm.err'))
        if ($r.ExitCode -ne $want) { $p.Add("cstar ${arguments}: exit $($r.ExitCode), expected ${want}: $text") }
        return $text
    }
    [IO.File]::WriteAllText((Join-Path $work 'tick.cst'), "tick():`n    print(`"tick`")`n`nevery(0.2, tick)`nrun_loop()`n", $utf8)
    if ((Get-RunValue) -ne '') { $p.Add("before enable the Run value is '$(Get-RunValue)'") }
    try {
        $null = Cstar 'start tick.cst' 0
        $null = Cstar 'enable tick' 0
        $value = Get-RunValue
        if ($value -notlike ('"' + $exe + '"*--start-enabled*')) { $p.Add("after enable the Run value is '$value'") }
        $null = Cstar 'stop tick' 0
        $list = Cstar 'list' 0
        if ($list -notmatch 'tick\s+stopped') { $p.Add("after stop: $list") }
        if ($value) {
            $psi = New-Object System.Diagnostics.ProcessStartInfo
            $psi.FileName = $exe
            $psi.Arguments = $value.Substring($exe.Length + 2).Trim()
            $psi.WorkingDirectory = $env:SystemRoot
            $psi.UseShellExecute = $false
            $boot = [Diagnostics.Process]::Start($psi)
            if (-not $boot.WaitForExit(60000)) { $boot.Kill(); $p.Add('the Run command did not end') }
            elseif ($boot.ExitCode -ne 0) { $p.Add("the Run command exited with $($boot.ExitCode)") }
        }
        $list = Cstar 'list' 0
        if ($list -notmatch 'tick\s+running') { $p.Add("after the Run command: $list") }
        $null = Cstar 'disable tick' 0
        if ((Get-RunValue) -ne '') { $p.Add("after disable the Run value is '$(Get-RunValue)'") }
        $list = Cstar 'list' 0
        if ($list -notmatch 'tick\s+running') { $p.Add("after disable: $list") }
        $null = Cstar 'enable tick' 0  # for the uninstaller to remove
    } finally {
        $null = Cstar 'stop tick' 0
    }
}

Check 'uninstall' {
    param($p)
    foreach ($l in (Uninstall-At $dir)) { $p.Add($l) }
    if ((Get-RunValue) -ne '') { $p.Add("the Run value is still there: '$(Get-RunValue)'") }
    if (-not (Test-Path -LiteralPath (Join-Path $appData 'apps\tick\settings'))) { $p.Add("the apps' data in $appData is gone") }
    Remove-Item -LiteralPath $appData -Recurse -Force -ErrorAction SilentlyContinue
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
