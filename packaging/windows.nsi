Unicode true
RequestExecutionLevel user
Name "Rivulo"
OutFile "@OUTPUT@"
Icon "@ICON@"
InstallDir "$LOCALAPPDATA\Programs\Rivulo"
SetCompressor /SOLID lzma
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Rivulo"
Page instfiles
UninstPage uninstConfirm
UninstPage instfiles
Section
  SetOutPath "$INSTDIR"
  File /r "@SOURCE@\*"
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  CreateShortcut "$SMPROGRAMS\Rivulo.lnk" "$INSTDIR\rivulo.exe"
  WriteRegStr HKCU "${KEY}" "DisplayName" "Rivulo"
  WriteRegStr HKCU "${KEY}" "DisplayVersion" "@VERSION@"
  WriteRegStr HKCU "${KEY}" "Publisher" "FarnaHerry"
  WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\rivulo.exe"
  WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
SectionEnd
Section "Uninstall"
  DeleteRegKey HKCU "${KEY}"
  Delete "$SMPROGRAMS\Rivulo.lnk"
@REMOVE@
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
