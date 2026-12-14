; Installateur Windows d'Imagine (NSIS 3), sur le modèle de celui de DollyDbg.
; (makensis travaille depuis le dossier de ce script : chemins relatifs à packaging/windows ; SRCDIR et FILELIST
; absolus.)
; Installation pour l'utilisateur seul, dans %LOCALAPPDATA%\Programs\Imagine : aucune élévation. Raccourcis sur le
; bureau et dans le menu Démarrer ; entrée dans « Applications installées » pour la désinstallation.
;
; filelist.sh <dossier Imagine de l'archive> files.nsh
; makensis -DVERSION=0.4.0 -DSRCDIR=<dossier Imagine> -DFILELIST=files.nsh -DOUTFILE=<setup.exe> imagine.nsi

!ifndef VERSION | SRCDIR | OUTFILE | FILELIST
  !error "Définir VERSION, SRCDIR, FILELIST et OUTFILE (-DVERSION=… -DSRCDIR=… -DFILELIST=… -DOUTFILE=…)"
!endif
!include "${FILELIST}"

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel user
ManifestDPIAware true

!define APP "Imagine"
!define EXE "imagine.exe"
!define REGKEY "Software\${APP}"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\${APP}"

Name "${APP} ${VERSION}"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\${APP}"
; Mise à jour : même dossier que l'installation précédente.
InstallDirRegKey HKCU "${REGKEY}" "InstallDir"
BrandingText "${APP} ${VERSION}"

VIProductVersion "${VERSION}.0"
VIAddVersionKey /LANG=0 "ProductName" "${APP}"
VIAddVersionKey /LANG=0 "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=0 "FileVersion" "${VERSION}"
VIAddVersionKey /LANG=0 "FileDescription" "${APP} Setup"
VIAddVersionKey /LANG=0 "LegalCopyright" "MIT OR Apache-2.0"

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "LogicLib.nsh"

!define MUI_ICON "./../../resources/imagine.ico"
!define MUI_UNICON "./../../resources/imagine.ico"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\${EXE}"

!insertmacro MUI_PAGE_LICENSE "./../../LICENSE-MIT"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
; Français si Windows est en français, anglais sinon.
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "French"

LangString WaitClose ${LANG_ENGLISH} "Imagine is still running. Close it, then click Retry."
LangString WaitClose ${LANG_FRENCH} "Imagine est encore ouvert. Fermez-le, puis cliquez sur Réessayer."
LangString SecApp ${LANG_ENGLISH} "Imagine (required)"
LangString SecApp ${LANG_FRENCH} "Imagine (obligatoire)"
LangString SecStart ${LANG_ENGLISH} "Start menu shortcut"
LangString SecStart ${LANG_FRENCH} "Raccourci dans le menu Démarrer"
LangString SecDesktop ${LANG_ENGLISH} "Desktop shortcut"
LangString SecDesktop ${LANG_FRENCH} "Raccourci sur le bureau"
LangString Description ${LANG_ENGLISH} "Layered image editor"
LangString Description ${LANG_FRENCH} "Éditeur d'images à calques"

; Attend que imagine.exe ne soit plus utilisé (fichier ouvrable en écriture), puis demande à l'utilisateur.
!macro WaitForExitBody
  IfFileExists "$INSTDIR\${EXE}" 0 done
  loop:
    ClearErrors
    FileOpen $0 "$INSTDIR\${EXE}" a
    ${IfNot} ${Errors}
      FileClose $0
      Goto done
    ${EndIf}
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "$(WaitClose)" /SD IDCANCEL IDRETRY loop
    Abort
  done:
!macroend
Function WaitForExit
  !insertmacro WaitForExitBody
FunctionEnd
Function un.WaitForExit
  !insertmacro WaitForExitBody
FunctionEnd

Section "!$(SecApp)" SecApp
  SectionIn RO
  SetShellVarContext current
  Call WaitForExit
  ; Version précédente : ses DLL (leurs noms changent avec Qt) et les fichiers qu'elle avait installés.
  Delete "$INSTDIR\*.dll"
  !insertmacro RemoveInstalledFiles

  SetOutPath "$INSTDIR"
  ; makensis de Windows veut « \ » après un chemin Windows, celui de Linux « / ».
  !ifdef NSIS_WIN32_MAKENSIS
    File /r "${SRCDIR}\*.*"
  !else
    File /r "${SRCDIR}/*.*"
  !endif
  WriteUninstaller "$INSTDIR\uninstall.exe"

  WriteRegStr HKCU "${REGKEY}" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayName" "${APP}"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTKEY}" "Publisher" "Antidote1911"
  WriteRegStr HKCU "${UNINSTKEY}" "URLInfoAbout" "https://github.com/Antidote1911/imagine"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\${EXE}"
  WriteRegStr HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKCU "${UNINSTKEY}" "EstimatedSize" "$0"
SectionEnd

Section "$(SecStart)" SecStart
  SetShellVarContext current
  CreateShortcut "$SMPROGRAMS\${APP}.lnk" "$INSTDIR\${EXE}" "" "$INSTDIR\${EXE}" 0 SW_SHOWNORMAL "" "$(Description)"
SectionEnd

Section "$(SecDesktop)" SecDesktop
  SetShellVarContext current
  CreateShortcut "$DESKTOP\${APP}.lnk" "$INSTDIR\${EXE}" "" "$INSTDIR\${EXE}" 0 SW_SHOWNORMAL "" "$(Description)"
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  Call un.WaitForExit
  Delete "$SMPROGRAMS\${APP}.lnk"
  Delete "$DESKTOP\${APP}.lnk"
  ; Seulement ce que l'installateur a mis : le dossier n'est supprimé que s'il est vide ensuite.
  !insertmacro RemoveInstalledFiles
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  DeleteRegKey HKCU "${UNINSTKEY}"
  DeleteRegKey HKCU "${REGKEY}"
SectionEnd
