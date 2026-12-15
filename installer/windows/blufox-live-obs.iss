; Windows installer for BluFox Live for OBS (Inno Setup 6).
; Installs to the OBS 33 plugin location:
;   C:\ProgramData\obs-studio\plugins\blufox-live-obs\blufox-live-obs.dll
;   C:\ProgramData\obs-studio\plugins\blufox-live-obs\data\...
; Portable OBS: copy the same folder into <portable OBS>\plugins\ (see README).
;
; Build: ISCC.exe /DAppVersion=1.2.3 /DSourceDir=<folder that contains blufox-live-obs\> blufox-live-obs.iss

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\..\release\Release"
#endif
#ifndef OutputDir
  #define OutputDir "..\..\release"
#endif

[Setup]
AppId={{6C1E2B47-8E1B-4D33-9B5D-0F1E4A6B7C21}
AppName=BluFox Live for OBS
AppVersion={#AppVersion}
AppPublisher=Arox
AppPublisherURL=https://github.com/D-Arox/BluFox_Live_OBS
AppSupportURL=https://github.com/D-Arox/BluFox_Live_OBS/issues
DefaultDirName={commonappdata}\obs-studio\plugins\blufox-live-obs
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=blufox-live-obs-{#AppVersion}-windows-x64-installer
Compression=lzma2
SolidCompression=yes
LicenseFile=..\..\LICENSE
UninstallDisplayName=BluFox Live for OBS
WizardStyle=modern

[InstallDelete]
; OBS asks installers to remove earlier plugin files from this folder.
Type: filesandordirs; Name: "{commonappdata}\obs-studio\plugins\blufox-live-obs"

[Files]
Source: "{#SourceDir}\blufox-live-obs\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs; Excludes: "*.pdb"

[Messages]
FinishedLabel=BluFox Live for OBS is installed. Start OBS and open Docks > BluFox Live.
