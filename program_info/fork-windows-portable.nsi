; SPDX-License-Identifier: GPL-3.0-only
!include "MUI2.nsh"

Name "Prismium"
OutFile "PrismLauncher-Fork-Windows11-x64.exe"
InstallDir "$LOCALAPPDATA\Programs\PrismLauncherFork"
RequestExecutionLevel user
Unicode true
SetCompressor /SOLID lzma

!define MUI_ICON "program_info\prismlauncher.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\prismlauncher.exe"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "Russian"

Section
    SetOutPath "$INSTDIR"
    File /r "portable\*"
    CreateShortcut "$SMPROGRAMS\Prismium.lnk" "$INSTDIR\prismlauncher.exe"
SectionEnd
