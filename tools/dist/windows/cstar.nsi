; tools/dist/windows/cstar.nsi — the cstar setup program for Windows.
;
; Built in WSL by `make dist-windows` (makensis -WX), which defines:
;   VERSION     the version string, e.g. 0.4.0
;   VI_VERSION  its numeric X.X.X.X form for the file properties, e.g. 0.4.0.0
;   SDK         the folder to install: build-win/sdk (make sdk)
;   PATHEDIT    build-win/pathedit.exe (tools/dist/windows/pathedit.c)
;   OUTFILE     the setup program to write
;
; A per-user install: no administrator rights, and nothing written outside the
; user's profile and HKCU. The default folder is %LOCALAPPDATA%\Programs\cstar
; (where VS Code's user installer goes too). "Add cstar to PATH" (on by default)
; puts <folder>\bin in the user PATH through pathedit.exe, which keeps the rest
; of PATH byte for byte. The uninstaller removes exactly what was installed:
; bin\, toolchain\, the three top-level files, the PATH entry it added, its two
; registry keys and the run cache %LOCALAPPDATA%\cstar. A folder that already
; holds other files is refused, so removing bin\ and toolchain\ can never touch
; anyone else's files.
;
;
; An upgrade runs the new setup over the old install: in the same folder bin\
; and toolchain\ are replaced whole, and an install in another folder is
; uninstalled first. Neither starts while cstar.exe or its compiler is running
; from the folder (a running program can't be replaced, and a half-replaced
; install must never happen): interactively Retry/Cancel, silently exit code 3.
;
; Silent use: setup.exe /S [/D=<folder>]   (/D last, unquoted)
;             uninstall.exe /S
; Exit codes: 0 installed, 2 the folder can't be used, 3 cstar is running.

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user
ManifestDPIAware true

!include "MUI2.nsh"
!include "LogicLib.nsh"

!define APP_KEY "Software\cstar"
!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\cstar"
!define REPO_URL "https://github.com/Lord-hiren/cstar"
; The SDK's longest relative path is 80 characters; a folder of at most 150
; keeps every installed file under Windows' 260-character path limit.
!define MAX_DIR_LEN 150

Name "cstar ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\cstar"
InstallDirRegKey HKCU "${APP_KEY}" "InstallDir"
BrandingText "cstar ${VERSION}"
ShowInstDetails show
ShowUninstDetails show
Var BootValue  ; what starts the enabled apps at logon, "" without one

VIProductVersion "${VI_VERSION}"
VIAddVersionKey "ProductName" "cstar"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "FileDescription" "cstar ${VERSION} setup"
VIAddVersionKey "CompanyName" "cstar project"
VIAddVersionKey "LegalCopyright" "MIT License"

!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TEXT "This installs cstar ${VERSION} for Windows: the cstar command and the C compiler it uses.$\r$\n$\r$\nNothing else needs to be installed, and no administrator rights are needed: cstar is installed for your account only."
!define MUI_COMPONENTSPAGE_SMALLDESC
!define MUI_FINISHPAGE_TEXT "cstar ${VERSION} is installed.$\r$\n$\r$\nOpen a new terminal (Command Prompt or PowerShell) and run:$\r$\n$\r$\n    cstar --version$\r$\n    cstar run hello.cst$\r$\n$\r$\nThe first program compiles cstar's runtime for your CPU, which takes a second or two."
!define MUI_FINISHPAGE_LINK "Documentation: ${REPO_URL}"
!define MUI_FINISHPAGE_LINK_LOCATION "${REPO_URL}"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SDK}/LICENSE.txt"
!insertmacro MUI_PAGE_COMPONENTS
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE DirectoryLeave
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

; Sets $R9 to "ok" when $INSTDIR may be used: a new or empty folder, or an
; earlier cstar install (it has bin\cstar.exe). Otherwise "full", or "long"
; when the path is too long.
Function CheckInstallDir
  StrCpy $R9 "ok"
  StrLen $R8 "$INSTDIR"
  ${If} $R8 > ${MAX_DIR_LEN}
    StrCpy $R9 "long"
    Return
  ${EndIf}
  ${IfNot} ${FileExists} "$INSTDIR\*.*"
    Return
  ${EndIf}
  ${If} ${FileExists} "$INSTDIR\bin\cstar.exe"
    Return
  ${EndIf}
  FindFirst $R7 $R6 "$INSTDIR\*.*"
  ${DoUntil} $R6 == ""
    ${If} $R6 != "."
    ${AndIf} $R6 != ".."
      StrCpy $R9 "full"
      ${Break}
    ${EndIf}
    FindNext $R7 $R6
  ${Loop}
  FindClose $R7
FunctionEnd

; Sets $R1 to the first of cstar's programs in folder $R0 that is running, or
; to "". A running .exe can't be opened for writing, so that is the test; a file
; that isn't there is skipped (FileOpen would create it).
Function FindRunning
  StrCpy $R1 ""
  ${ForEach} $R3 0 2 + 1
    ${If} $R3 == 0
      StrCpy $R4 "$R0\bin\cstar.exe"
    ${ElseIf} $R3 == 1
      StrCpy $R4 "$R0\toolchain\bin\clang.exe"
    ${Else}
      StrCpy $R4 "$R0\toolchain\bin\ld.lld.exe"
    ${EndIf}
    ${If} ${FileExists} "$R4"
      ClearErrors
      FileOpen $R2 "$R4" a
      ${If} ${Errors}
        StrCpy $R1 "$R4"
        ${Break}
      ${EndIf}
      FileClose $R2
    ${EndIf}
  ${Next}
FunctionEnd

; Stops the install while FindRunning finds something in folder $R0:
; Retry/Cancel interactively, exit code 3 when silent.
Function EnsureNotRunning
  ${Do}
    Call FindRunning
    ${If} $R1 == ""
      Return
    ${EndIf}
    ${If} ${Silent}
      DetailPrint "Cannot upgrade: $R1 is running. Close every cstar program and command, then run the setup again."
      SetErrorLevel 3
      Abort
    ${EndIf}
    MessageBox MB_ICONEXCLAMATION|MB_RETRYCANCEL "$R1 is running, so it can't be replaced.$\r$\n$\r$\nClose every cstar program and terminal command that uses it, then choose Retry." IDRETRY retry
    SetErrorLevel 3
    Abort
    retry:
  ${Loop}
FunctionEnd

Function DirectoryLeave
  Call CheckInstallDir
  ${If} $R9 == "long"
    MessageBox MB_ICONEXCLAMATION|MB_OK "This folder path is too long. Choose a folder of at most ${MAX_DIR_LEN} characters."
    Abort
  ${ElseIf} $R9 == "full"
    MessageBox MB_ICONEXCLAMATION|MB_OK "This folder already contains other files. Choose a new or empty folder, for example one ending in \cstar."
    Abort
  ${EndIf}
FunctionEnd

Section "cstar (required)" SecMain
  SectionIn RO

  ; Silent installs skip the folder page, so check the folder here as well.
  Call CheckInstallDir
  ${If} $R9 != "ok"
    DetailPrint "Cannot install into $INSTDIR (the folder is too long or holds other files)."
    SetErrorLevel 2
    Abort
  ${EndIf}

  ; Nothing is removed while cstar runs from this folder or the earlier one.
  StrCpy $R0 "$INSTDIR"
  Call EnsureNotRunning

  ; Set while an app is enabled (cstar enable); the uninstaller of an earlier
  ; install removes it.
  ReadRegStr $BootValue HKCU "${RUN_KEY}" "cstar-apps"

  ; An earlier install in another folder is uninstalled first, so an old
  ; cstar can never stay on PATH ahead of this one.
  ReadRegStr $0 HKCU "${APP_KEY}" "InstallDir"
  ${If} $0 != ""
  ${AndIf} $0 != "$INSTDIR"
  ${AndIf} ${FileExists} "$0\uninstall.exe"
    StrCpy $R0 "$0"
    Call EnsureNotRunning
    DetailPrint "Removing the earlier install in $0"
    ExecWait '"$0\uninstall.exe" /S _?=$0'
    Delete "$0\uninstall.exe"
    RMDir "$0"
  ${EndIf}

  SetOutPath "$INSTDIR"
  ; Upgrading in place: no file of an older version may linger.
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\toolchain"
  File /r "${SDK}/*"
  WriteUninstaller "$INSTDIR\uninstall.exe"

  ; The apps go on starting at logon, now with this cstar.
  ${If} $BootValue != ""
    WriteRegStr HKCU "${RUN_KEY}" "cstar-apps" '"$INSTDIR\bin\cstar.exe" "--start-enabled"'
  ${EndIf}

  WriteRegStr HKCU "${APP_KEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayName" "cstar ${VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINST_KEY}" "Publisher" "cstar project"
  WriteRegStr HKCU "${UNINST_KEY}" "URLInfoAbout" "${REPO_URL}"
  WriteRegStr HKCU "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\uninstall.exe"
  WriteRegStr HKCU "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  SectionGetSize ${SecMain} $1
  WriteRegDWORD HKCU "${UNINST_KEY}" "EstimatedSize" $1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINST_KEY}" "NoRepair" 1
SectionEnd

Section "Add cstar to PATH" SecPath
  InitPluginsDir
  File "/oname=$PLUGINSDIR\pathedit.exe" "${PATHEDIT}"
  nsExec::ExecToLog '"$PLUGINSDIR\pathedit.exe" add "$INSTDIR\bin"'
  Pop $0
  ${If} $0 == 0
    ; Recorded only when this install added the entry, so the uninstaller
    ; never removes one the user (or an earlier install) put there.
    WriteRegDWORD HKCU "${APP_KEY}" "PathAdded" 1
  ${ElseIf} $0 != 3
    DetailPrint "Adding cstar to PATH failed (pathedit exit code $0)."
    MessageBox MB_ICONEXCLAMATION|MB_OK "cstar is installed, but adding it to PATH failed. You can run $INSTDIR\bin\cstar.exe directly." /SD IDOK
  ${EndIf}
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} "The cstar command (bin\cstar.exe) and its C compiler (toolchain\)."
  !insertmacro MUI_DESCRIPTION_TEXT ${SecPath} "Lets you type cstar in any new terminal. Your other PATH entries are kept as they are."
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  ReadRegDWORD $0 HKCU "${APP_KEY}" "PathAdded"
  ${If} $0 == 1
    InitPluginsDir
    File "/oname=$PLUGINSDIR\pathedit.exe" "${PATHEDIT}"
    nsExec::ExecToLog '"$PLUGINSDIR\pathedit.exe" remove "$INSTDIR\bin"'
    Pop $0
  ${EndIf}

  ; Without cstar.exe the apps can't start at logon (cstar enable).
  DeleteRegValue HKCU "${RUN_KEY}" "cstar-apps"

  ; Only what the setup installed, by name; the folder itself only if empty.
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\toolchain"
  Delete "$INSTDIR\README.txt"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"

  ; The run cache: compiled programs only, all of them re-creatable.
  RMDir /r "$LOCALAPPDATA\cstar"

  DeleteRegKey HKCU "${UNINST_KEY}"
  DeleteRegKey HKCU "${APP_KEY}"
SectionEnd
