; Installer of Arela for Windows (Inno Setup 6.7).
;   ISCC.exe arela.iss                      installer from D:\ArelaInstaller\package, that prepare.ps1 makes: the
;                                           same content as the portable (rules of tools/release/release.py)
;   ISCC.exe /DPackage=<folder> arela.iss   from another package
;   ISCC.exe /DSpan arela.iss               a small .exe and .bin files, if one file goes over 2 GiB
; Beside it: arela.ico (assets/logo) and Galician.isl (the translation of Inno Setup, from its site).
; Per user, without administrator. Saves and settings are never deleted: Setup only removes what it installed.

#define Version "0.1.0"
#ifndef Package
  #define Package "D:\ArelaInstaller\package"
#endif
; Microsoft's runtime beside the program, the copy that Unreal brings for that: no vc_redist, no administrator.
#ifndef Crt
  #define Crt "D:\Epic Games\UE_5.9\Engine\Binaries\ThirdParty\AppLocalDependencies\Win64\x64\Microsoft.VC.CRT"
#endif
; The game itself, not the launcher Arela.exe of the root: that one looks for Visual C++ in the registry and offers its
; installer, that asks for an administrator.
#if FileExists(Package + "\Arela\Binaries\Win64\Arela-Win64-Shipping.exe")
  #define Game "Arela\Binaries\Win64\Arela-Win64-Shipping.exe"
#else
  #define Game "Arela\Binaries\Win64\Arela.exe"
#endif
#define Icon AddBackslash(SourcePath) + "arela.ico"

[Setup]
AppId={{6E0B7C52-3B0E-4B1C-9E57-A2E1A0F0C010}
AppName=Arela
AppVersion={#Version}
AppVerName=Arela {#Version}
AppPublisher=Toxolabs
VersionInfoVersion={#Version}
VersionInfoProductName=Arela
VersionInfoDescription=Arela {#Version}
PrivilegesRequired=lowest
DefaultDirName={localappdata}\Programs\Arela
DisableDirPage=no
DisableProgramGroupPage=yes
UsePreviousAppDir=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
WizardStyle=modern
ShowLanguageDialog=auto
CloseApplications=yes
UninstallDisplayName=Arela
UninstallDisplayIcon={app}\{#Game}
#if FileExists(Icon)
SetupIconFile={#Icon}
#else
  #pragma warning "arela.ico is missing: default icon"
#endif
OutputDir=out
OutputBaseFilename=Arela-{#Version}-windows-setup
; 128 MB of dictionary: about 1.5 GB of RAM to make it and 128 MB to install it.
Compression=lzma2/ultra64
SolidCompression=yes
LZMADictionarySize=131072
LZMAUseSeparateProcess=yes
; The game compares the dates of the ground files: exact, and the same in every time zone.
TimeStampRounding=0
TimeStampsInUTC=yes
#ifdef Span
DiskSpanning=yes
DiskSliceSize=2100000000
#endif

[Languages]
Name: "gl"; MessagesFile: "Galician.isl"
Name: "es"; MessagesFile: "compiler:Languages\Spanish.isl"
Name: "en"; MessagesFile: "compiler:Default.isl"

[Messages]
; What the Galician translation of Inno Setup lacks.
gl.DownloadingLabel2=Descargando ficheiros...
gl.ExtractingLabel=Extraendo ficheiros...
gl.ArchiveIncorrectPassword=O contrasinal non é correcto
gl.ArchiveIsCorrupted=O arquivo está danado
gl.ArchiveUnsupportedFormat=O formato do arquivo non é compatible
gl.RetryCancelSelectAction=Seleccione unha acción
gl.RetryCancelRetry=&Tentar de novo
gl.RetryCancelCancel=Cancelar
gl.StatusDownloadFiles=Descargando ficheiros...
gl.SourceVerificationFailed=Fallou a verificación do ficheiro de orixe: %1
gl.VerificationSignatureDoesntExist=O ficheiro de sinatura "%1" non existe
gl.VerificationSignatureInvalid=O ficheiro de sinatura "%1" non é válido
gl.VerificationKeyNotFound=O ficheiro de sinatura "%1" usa unha clave descoñecida
gl.VerificationFileNameIncorrect=O nome do ficheiro non é correcto
gl.VerificationFileTagIncorrect=A etiqueta do ficheiro non é correcta
gl.VerificationFileSizeIncorrect=O tamaño do ficheiro non é correcto
gl.VerificationFileHashIncorrect=A suma do ficheiro non é correcta
gl.ErrorDownloading=Produciuse un erro ao descargar un ficheiro:
gl.ErrorExtracting=Produciuse un erro ao extraer un arquivo:

[CustomMessages]
gl.Kept=Arela desinstalouse. As túas partidas e axustes seguen gardados en:%n%1
es.Kept=Arela se ha desinstalado. Tus partidas y ajustes siguen guardados en:%n%1
en.Kept=Arela has been uninstalled. Your saves and settings are still kept in:%n%1

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

; The launcher of the root and its redistributables stay out; prepare.ps1 already took out the rest.
[Files]
Source: "{#Package}\*"; DestDir: "{app}"; Excludes: "\Arela.exe,\Engine\Extras\Redist"; Flags: recursesubdirs ignoreversion
Source: "{#Crt}\*.dll"; DestDir: "{app}\Arela\Binaries\Win64"; Flags: ignoreversion
#if FileExists(Icon)
Source: "{#Icon}"; DestDir: "{app}"; Flags: ignoreversion
#endif

[Icons]
#if FileExists(Icon)
Name: "{autoprograms}\Arela"; Filename: "{app}\{#Game}"; WorkingDir: "{app}\Arela\Binaries\Win64"; IconFilename: "{app}\arela.ico"
Name: "{autodesktop}\Arela"; Filename: "{app}\{#Game}"; WorkingDir: "{app}\Arela\Binaries\Win64"; IconFilename: "{app}\arela.ico"; Tasks: desktopicon
#else
Name: "{autoprograms}\Arela"; Filename: "{app}\{#Game}"; WorkingDir: "{app}\Arela\Binaries\Win64"
Name: "{autodesktop}\Arela"; Filename: "{app}\{#Game}"; WorkingDir: "{app}\Arela\Binaries\Win64"; Tasks: desktopicon
#endif

[Run]
Filename: "{app}\{#Game}"; Description: "{cm:LaunchProgram,Arela}"; Flags: nowait postinstall skipifsilent

[Code]
procedure CurUninstallStepChanged(Step: TUninstallStep);
var
  Saves: String;
begin
  Saves := ExpandConstant('{localappdata}\Arela');
  if (Step = usPostUninstall) and not UninstallSilent and DirExists(Saves) then
    MsgBox(FmtMessage(CustomMessage('Kept'), [Saves]), mbInformation, MB_OK);
end;
