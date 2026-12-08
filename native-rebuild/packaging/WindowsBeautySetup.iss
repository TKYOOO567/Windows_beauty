#ifndef PayloadDir
  #error Define PayloadDir as the validated Windows Beauty staging directory.
#endif
#ifndef ReleaseVersion
  #error Define ReleaseVersion as the numeric release version.
#endif
#ifndef OutputDir
  #error Define OutputDir as the installer output directory.
#endif
#ifndef SignedUninstallerDirectory
  #error Define SignedUninstallerDirectory as an empty directory for the signed uninstaller.
#endif
#if !FileExists(PayloadDir + "\LumeShell.exe") || !FileExists(PayloadDir + "\LICENSE")
  #error PayloadDir must contain LumeShell.exe and LICENSE.
#endif

[Setup]
AppId={{A71228D2-FF10-4E67-ABAB-2F669516D104}
AppName=Windows Beauty
AppVersion={#ReleaseVersion}
VersionInfoVersion={#ReleaseVersion}
VersionInfoDescription=Windows Beauty Setup
DefaultDirName={localappdata}\Programs\WindowsBeauty
DefaultGroupName=Windows Beauty
DisableProgramGroupPage=yes
OutputDir={#OutputDir}
OutputBaseFilename=LUME-{#ReleaseVersion}
SignTool=release
SignedUninstaller=yes
SignedUninstallerDir={#SignedUninstallerDirectory}
LicenseFile={#PayloadDir}\LICENSE
UninstallDisplayIcon={app}\LumeShell.exe
PrivilegesRequired=lowest
MinVersion=10.0
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
WizardStyle=modern
Compression=lzma2
SolidCompression=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "chinesesimp"; MessagesFile: "{#SourcePath}\installer-languages\ChineseSimplified.isl"

[Files]
Source: "{#PayloadDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Windows Beauty"; Filename: "{app}\LumeShell.exe"; WorkingDir: "{app}"
