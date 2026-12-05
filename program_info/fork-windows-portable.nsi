; SPDX-License-Identifier: GPL-3.0-only
!include "MUI2.nsh"

Name "Prismium"
OutFile "Prismium-Windows11-x64.exe"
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
    File /r /x icons /x themes /x fonts "portable\*"
    SetOverwrite off
    File /nonfatal /r "portable\icons"
    File /nonfatal /r "portable\themes"
    File /nonfatal /r "portable\fonts"
    File /oname=launcher-icon.ico "program_info\prismlauncher.ico"
    CreateShortcut "$SMPROGRAMS\Prismium.lnk" "$INSTDIR\prismlauncher.exe" "" "$INSTDIR\launcher-icon.ico"
SectionEnd
