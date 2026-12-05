; Inno Setup 6 script for the Sens Lab installer (SensLab-Setup.exe).
; Build:  ISCC.exe /DExePath="C:\path\to\senslab.exe" installer\senslab.iss
; Output: dist\SensLab-Setup.exe

#define AppName "Sens Lab"
#define AppVersion "1.0.0"
#ifndef ExePath
  #define ExePath "..\build\Release\senslab.exe"
#endif

[Setup]
AppId={{8D4C2F6A-5B1E-4C7A-9E3D-2A6F1B0C7E55}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Sens Lab
DefaultDirName={autopf}\Sens Lab
DefaultGroupName=Sens Lab
DisableProgramGroupPage=yes
; Installs for the current user without admin rights (can switch to all users in the dialog).
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=SensLab-Setup
SetupIconFile=..\res\senslab.ico
UninstallDisplayIcon={app}\senslab.exe
UninstallDisplayName={#AppName}
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#ExePath}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\README.md"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\Sens Lab"; Filename: "{app}\senslab.exe"
Name: "{autodesktop}\Sens Lab"; Filename: "{app}\senslab.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\senslab.exe"; Description: "{cm:LaunchProgram,Sens Lab}"; Flags: nowait postinstall skipifsilent
