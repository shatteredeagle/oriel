# SPDX-License-Identifier: MIT
; Per-user installer: no admin rights, installs to %LOCALAPPDATA%\Programs\oriel.
; makensis /DVERSION=0.2.0 /DSRCDIR=<deployed folder> /DOUTFILE=<setup.exe> [/DLICENSEFILE=<text shown on the licence page>] installer.nsi
!include "MUI2.nsh"
!include "FileFunc.nsh"
!insertmacro GetSize
!ifndef VERSION
  !define VERSION "0.0.0"
!endif
!ifndef OUTFILE
  !define OUTFILE "oriel-${VERSION}-windows-x64-setup.exe"
!endif
!ifndef SRCDIR
  !error "pass /DSRCDIR=<folder produced by windeployqt>"
!endif

Name "Oriel ${VERSION}"
OutFile "${OUTFILE}"
Unicode true
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\oriel"
InstallDirRegKey HKCU "Software\oriel" "InstallDir"
SetCompressor /SOLID lzma

!define MUI_ICON "..\icons\oriel.ico"
!define MUI_UNICON "..\icons\oriel.ico"
!define MUI_ABORTWARNING
!ifdef LICENSEFILE
  !define MUI_LICENSEPAGE_TEXT_TOP "Oriel is free software under the MIT License. Third-party notices are installed in the licenses folder."
  !insertmacro MUI_PAGE_LICENSE "${LICENSEFILE}"
!endif
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\oriel.exe"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Install"
  SetOutPath "$INSTDIR"
  File /r "${SRCDIR}\*.*"
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortcut "$SMPROGRAMS\Oriel.lnk" "$INSTDIR\oriel.exe"
  WriteRegStr HKCU "Software\oriel" "InstallDir" "$INSTDIR"
  !define UNKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\oriel"
  WriteRegStr HKCU "${UNKEY}" "DisplayName" "Oriel"
  WriteRegStr HKCU "${UNKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNKEY}" "Publisher" "oriel"
  WriteRegStr HKCU "${UNKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNKEY}" "DisplayIcon" "$INSTDIR\oriel.exe"
  WriteRegStr HKCU "${UNKEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegDWORD HKCU "${UNKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNKEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  WriteRegDWORD HKCU "${UNKEY}" "EstimatedSize" "$0"
SectionEnd

Section "Uninstall"
  Delete "$SMPROGRAMS\Oriel.lnk"
  RMDir /r "$INSTDIR"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\oriel"
  DeleteRegKey HKCU "Software\oriel"
SectionEnd
