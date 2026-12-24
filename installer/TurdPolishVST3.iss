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
AppName=TurdPolish VST3
AppVersion={#AppVersion}
AppPublisher=AfterHoursAudio
DefaultDirName={commonpf64}\TurdPolish VST3
UsePreviousAppDir=no
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=TurdPolishVST3Setup
SetupIconFile=..\assets\TurdPolish.ico
Compression=lzma2
SolidCompression=yes
CloseApplications=yes
CloseApplicationsFilter=*.vst3
RestartApplications=no

[Files]
Source: "{#SourceVst3}\*"; DestDir: "{commoncf64}\VST3\TurdPolish.vst3"; Flags: ignoreversion recursesubdirs createallsubdirs
