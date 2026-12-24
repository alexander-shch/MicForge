#ifndef AppVersion
  #error AppVersion is required
#endif
#ifndef SourceVst3
  #error SourceVst3 is required
#endif
#ifndef OutputDir
  #error OutputDir is required
#endif

[Setup]
AppId={{857097C1-6BE7-4558-812C-406C45CA98B4}
AppName=MicForge VST3
AppVersion={#AppVersion}
AppPublisher=AfterHoursAudio
DefaultDirName={commonpf64}\MicForge VST3
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=MicForgeVST3Setup
SetupIconFile=..\assets\MicForge.ico
Compression=lzma2
SolidCompression=yes
CloseApplications=yes
CloseApplicationsFilter=*.vst3
RestartApplications=no

[Files]
Source: "{#SourceVst3}\*"; DestDir: "{commoncf64}\VST3\MicForge.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
