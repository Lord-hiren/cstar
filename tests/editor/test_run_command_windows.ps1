# tests/editor/test_run_command_windows.ps1 -Cstar <path to cstar.exe>
#
# Runs the command the VS Code extension's Run button types into a terminal
# (editors/vscode/src/shell.js, printed by editors/vscode/test/run_command.js)
# in each real Windows shell, and checks the program's output. The program sits
# in a folder whose name has a space, an apostrophe and an ampersand, the
# characters each shell treats specially.
#
#   pwsh        PowerShell 7           (pwsh -EncodedCommand <command>)
#   powershell  Windows PowerShell 5.1 (powershell -EncodedCommand <command>)
#   cmd         Command Prompt         (cmd /d /s /c "<command>", the line as typed)
#   gitbash     Git Bash               (bash <file holding the command line>)
#
# Touches only a scratch folder under %TEMP%. Prints PASS/FAIL/SKIP <shell> and
# a summary line. A shell that is not installed is SKIP, and under CI=true a
# skip fails the run (as tests/run_tests_windows.sh does). Exit 0 when nothing
# failed, 1 otherwise. CI: job windows-test (.github/workflows/ci.yml).
#
# Windows PowerShell 5.1 compatible and ASCII-only.

param([Parameter(Mandatory = $true)][string]$Cstar)
$ErrorActionPreference = 'Stop'

$Cstar = (Resolve-Path -LiteralPath $Cstar).Path
$repo = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$printer = Join-Path $repo 'editors\vscode\test\run_command.js'
$node = Get-Command node -ErrorAction SilentlyContinue
if (-not $node) {
    Write-Output 'FAIL node'
    Write-Output '  node is not on PATH (needed to print the Run command)'
    exit 1
}

$work = Join-Path ([IO.Path]::GetTempPath()) ('cstar-run-cmd-' + [guid]::NewGuid().ToString('N').Substring(0, 8))
$folder = Join-Path $work "it's a test & co"
New-Item -ItemType Directory -Path $folder | Out-Null
$utf8 = New-Object System.Text.UTF8Encoding($false)
$file = Join-Path $folder 'hello.cst'
[IO.File]::WriteAllText($file, "print(`"hello from Run`")`n", $utf8)
$expected = "hello from Run`n"

# The Run command for a shell, as the extension builds it. The arguments go
# through a raw command line so no PowerShell version reinterprets them.
function Get-RunCommand([string]$shellPath) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $node.Source
    $q = { param($s) '"' + ($s -replace '"', '\"') + '"' }
    $psi.Arguments = (& $q $printer) + ' ' + (& $q $shellPath) + ' ' + (& $q $Cstar) + ' ' + (& $q $file)
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.StandardOutputEncoding = $utf8
    $proc = [Diagnostics.Process]::Start($psi)
    $out = $proc.StandardOutput.ReadToEnd()
    $proc.WaitForExit()
    if ($proc.ExitCode -ne 0) { throw "run_command.js exited $($proc.ExitCode)" }
    return $out
}

function Invoke-Raw([string]$exe, [string]$arguments) {
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $exe
    $psi.Arguments = $arguments
    $psi.WorkingDirectory = $work
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.StandardOutputEncoding = $utf8
    $proc = [Diagnostics.Process]::Start($psi)
    $out = $proc.StandardOutput.ReadToEndAsync()
    $err = $proc.StandardError.ReadToEndAsync()
    $proc.WaitForExit()
    return [pscustomobject]@{ Code = $proc.ExitCode; Out = ($out.Result -replace "`r", ''); Err = $err.Result }
}

function Encoded([string]$command) {
    return [Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($command))
}

$gitBash = $null
foreach ($root in @($env:ProgramFiles, ${env:ProgramFiles(x86)})) {
    if (-not $root) { continue }
    $c = $root + '\Git\bin\bash.exe'
    if (Test-Path -LiteralPath $c) { $gitBash = $c; break }
}
$pwsh = Get-Command pwsh -ErrorAction SilentlyContinue
$shells = @(
    @{ Name = 'pwsh'; Path = $(if ($pwsh) { $pwsh.Source } else { $null }) },
    @{ Name = 'powershell'; Path = (Join-Path $env:SystemRoot 'System32\WindowsPowerShell\v1.0\powershell.exe') },
    @{ Name = 'cmd'; Path = (Join-Path $env:SystemRoot 'System32\cmd.exe') },
    @{ Name = 'gitbash'; Path = $gitBash }
)

$passed = 0; $failed = 0; $skipped = 0
foreach ($s in $shells) {
    if (-not $s.Path -or -not (Test-Path -LiteralPath $s.Path)) {
        $skipped++
        Write-Output "SKIP $($s.Name) (not installed)"
        continue
    }
    $problems = @()
    try {
        $cmd = Get-RunCommand $s.Path
        switch ($s.Name) {
            'cmd' { $r = Invoke-Raw $s.Path ('/d /s /c "' + $cmd + '"') }
            'gitbash' {
                $script = Join-Path $work 'run.sh'
                [IO.File]::WriteAllText($script, $cmd + "`n", $utf8)
                $r = Invoke-Raw $s.Path ('"' + $script + '"')
            }
            default { $r = Invoke-Raw $s.Path ('-NoProfile -NonInteractive -EncodedCommand ' + (Encoded $cmd)) }
        }
        if ($r.Code -ne 0 -or $r.Out -ne $expected) {
            $problems += "exit $($r.Code), output '$($r.Out.Trim())'"
            if ($r.Err.Trim()) { $problems += "stderr: $($r.Err.Trim())" }
        }
    } catch {
        $problems += 'error: ' + $_.Exception.Message
    }
    if ($problems.Count -eq 0) {
        $passed++
        Write-Output "PASS $($s.Name)"
    } else {
        $failed++
        Write-Output "FAIL $($s.Name)"
        Write-Output "  command: $cmd"
        foreach ($line in $problems) { Write-Output ('  ' + $line) }
    }
}

Remove-Item -LiteralPath $work -Recurse -Force -ErrorAction SilentlyContinue
if ($env:CI -eq 'true' -and $skipped -gt 0) {
    Write-Output "FAIL skipped shells (CI=true needs every shell)"
    $failed++
}
Write-Output "run-command: $passed passed, $failed failed, $skipped skipped"
if ($failed -gt 0) { exit 1 }
exit 0
