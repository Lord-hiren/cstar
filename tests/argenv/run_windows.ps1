# tests/argenv/run_windows.ps1 - runs the argenv probe natively on Windows for
# tests/run_tests_windows.sh (the argenv_utf8 check).
#
# The variables are set here, inside Windows, not passed through WSLENV: WSL
# drops a variable whose value is empty, so CSTAR_T2="" would never arrive.
#   CSTAR_T1    = "h<e-acute>llo w<o-umlaut>rld"
#   CSTAR_T2    = "" (present and empty)
#   CSTAR_UNSET   absent
# The command line is built here too, as a terminal would pass it:
#   a "b c" "" -x --help h<e-acute>llo
# This file is ASCII only, because Windows PowerShell 5.1 reads a script
# without a byte-order mark as ANSI; the accented letters are built with [char].
#
#   -Exe <cstar.exe> -Mode run -Probe <probe.cst>   cstar.exe run <probe> <args>
#   -Exe <argenv.exe> -Mode exe                     argenv.exe <args>
# Standard output and error go to -Out and -Err (UTF-8, no byte-order mark);
# the exit code is the program's.
param(
  [Parameter(Mandatory = $true)][string]$Exe,
  [Parameter(Mandatory = $true)][ValidateSet('run', 'exe')][string]$Mode,
  [string]$Probe = '',
  [Parameter(Mandatory = $true)][string]$WorkDir,
  [Parameter(Mandatory = $true)][string]$Cache,
  [Parameter(Mandatory = $true)][string]$Temp,
  [Parameter(Mandatory = $true)][string]$Out,
  [Parameter(Mandatory = $true)][string]$Err
)
$ErrorActionPreference = 'Stop'
Add-Type -Namespace CstarTest -Name Kernel32 -MemberDefinition @'
[DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
public static extern bool SetEnvironmentVariableW(string name, string value);
'@
function Set-Var([string]$name, [string]$value) {
  if (-not [CstarTest.Kernel32]::SetEnvironmentVariableW($name, $value)) {
    throw "cannot set $name"
  }
}

$e = [char]0xE9
$o = [char]0xF6
Set-Var 'PATH' "$env:SystemRoot\System32;$env:SystemRoot"
Set-Var 'XDG_CACHE_HOME' $Cache
Set-Var 'TEMP' $Temp
Set-Var 'TMP' $Temp
Set-Var 'CSTAR_T1' "h${e}llo w${o}rld"
Set-Var 'CSTAR_T2' ''
Remove-Item Env:CSTAR_UNSET -ErrorAction SilentlyContinue

$argLine = "a `"b c`" `"`" -x --help h${e}llo"
$arguments = if ($Mode -eq 'run') { "run `"$Probe`" $argLine" } else { $argLine }

$psi = New-Object Diagnostics.ProcessStartInfo
$psi.FileName = $Exe
$psi.Arguments = $arguments
$psi.WorkingDirectory = $WorkDir
$psi.UseShellExecute = $false
$psi.RedirectStandardOutput = $true
$psi.RedirectStandardError = $true
$psi.StandardOutputEncoding = New-Object Text.UTF8Encoding $false
$psi.StandardErrorEncoding = New-Object Text.UTF8Encoding $false
$p = [Diagnostics.Process]::Start($psi)
$stderrTask = $p.StandardError.ReadToEndAsync()
$stdout = $p.StandardOutput.ReadToEnd()
$p.WaitForExit()
$noBom = New-Object Text.UTF8Encoding $false
[IO.File]::WriteAllText($Out, $stdout, $noBom)
[IO.File]::WriteAllText($Err, $stderrTask.Result, $noBom)
exit $p.ExitCode
