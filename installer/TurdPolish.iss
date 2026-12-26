#ifndef AppVersion
  #error AppVersion is required
#endif
#ifndef SourceExe
  #error SourceExe is required
#endif
#ifndef OutputDir
  #error OutputDir is required
#endif
#ifndef CableDir
  #error CableDir is required
#endif
#ifndef Vst3Setup
  #error Vst3Setup is required
#endif
#ifndef PlaybackGuard
  #error PlaybackGuard is required
#endif

[Setup]
AppId={{9747C7EC-706D-4D2F-8384-49572CF19728}
AppName=TurdPolish
AppVersion={#AppVersion}
AppPublisher=AfterHoursAudio
DefaultDirName={localappdata}\Programs\TurdPolish
DefaultGroupName=TurdPolish
UsePreviousAppDir=no
UsePreviousGroup=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=TurdPolish-{#AppVersion}-Windows-x64-Setup
Compression=lzma2
SolidCompression=yes
UninstallDisplayIcon={app}\TurdPolish.exe
SetupIconFile=..\assets\TurdPolish.ico
CloseApplications=yes
RestartApplications=no
InfoBeforeFile=VBCableNotice.txt

[Tasks]
Name: "desktopicon"; Description: "Create a desktop shortcut"; Flags: unchecked
Name: "startup"; Description: "Start TurdPolish in the notification area when I sign in"
Name: "vst3"; Description: "Install TurdPolish VST3 for compatible audio apps (requires administrator approval)"; Flags: unchecked
Name: "vbcable"; Description: "Install VB-CABLE by VB-Audio (requires administrator approval)"; Check: NeedsCable

[Files]
Source: "{#SourceExe}"; DestDir: "{app}"; DestName: "TurdPolish.exe"; Flags: ignoreversion
Source: "{#Vst3Setup}"; DestDir: "{tmp}"; DestName: "TurdPolishVST3Setup.exe"; Tasks: vst3; Flags: deleteafterinstall
Source: "{#CableDir}\*"; DestDir: "{tmp}\TurdPolishVBCable"; Tasks: vbcable; Flags: recursesubdirs createallsubdirs deleteafterinstall
Source: "{#PlaybackGuard}"; Flags: dontcopy

[Icons]
Name: "{group}\TurdPolish"; Filename: "{app}\TurdPolish.exe"
Name: "{autodesktop}\TurdPolish"; Filename: "{app}\TurdPolish.exe"; Tasks: desktopicon

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "TurdPolish"; ValueData: """{app}\TurdPolish.exe"" --background"; Tasks: startup; Flags: uninsdeletevalue
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "TurdPolish"; Flags: deletevalue; Check: not WizardIsTaskSelected('startup')

[UninstallDelete]
Type: files; Name: "{app}\configure-virtual-mic.flag"
Type: files; Name: "{app}\playback-defaults.xml"

[Run]
Filename: "{app}\TurdPolish.exe"; Description: "Launch TurdPolish"; Flags: nowait postinstall skipifsilent; Check: not CableRestartRequired

[Code]
var
  CablePresent: Boolean;
  CableDetectionFailed: Boolean;
  RestartForCable: Boolean;

function InitializeSetup(): Boolean;
var
  Devices, Instances: TArrayOfString;
  I, J: Integer;
  Root, DeviceKey, HardwareIds: String;
begin
  Result := True;
  { The vendor setup can remove an existing driver. Check the hardware ID from
    VB-CABLE's INF before invoking it, including devices with custom instance IDs. }
  Root := 'SYSTEM\CurrentControlSet\Enum\ROOT';
  if not RegGetSubkeyNames(HKLM64, Root, Devices) then
  begin
    CableDetectionFailed := True;
    Exit;
  end;
  if RegKeyExists(HKLM64, Root + '\VBAudioVACWDM') then
  begin
    CablePresent := True;
    Exit;
  end;
  for I := 0 to GetArrayLength(Devices) - 1 do
  begin
    DeviceKey := Root + '\' + Devices[I];
    if RegGetSubkeyNames(HKLM64, DeviceKey, Instances) then
      for J := 0 to GetArrayLength(Instances) - 1 do
        if RegQueryMultiStringValue(HKLM64, DeviceKey + '\' + Instances[J], 'HardwareID', HardwareIds) then
          if Pos('VBAUDIOVACWDM', Uppercase(HardwareIds)) > 0 then
          begin
            CablePresent := True;
            Exit;
          end;
  end;
end;

procedure InitializeWizard();
begin
  if CableDetectionFailed then
    SuppressibleMsgBox('Could not check for an existing VB-CABLE driver. ' +
      'Install it manually from https://www.vb-cable.com/ if needed.',
      mbInformation, MB_OK, IDOK);
end;

function NeedsCable(): Boolean;
begin
  Result := not CablePresent and not CableDetectionFailed;
end;

function CableRestartRequired(): Boolean;
begin
  Result := RestartForCable;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  ResultCode, GuardResult: Integer;
  GuardOk: Boolean;
  GuardPath, SnapshotPath: String;
begin
  if CurStep <> ssPostInstall then
    Exit;

  if WizardIsTaskSelected('vst3') then
  begin
    if not ShellExec('runas', ExpandConstant('{tmp}\TurdPolishVST3Setup.exe'),
         '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART', ExpandConstant('{tmp}'),
         SW_HIDE, ewWaitUntilTerminated, ResultCode) then
    begin
      Log('Could not start VST3 setup: ' + IntToStr(ResultCode));
      SuppressibleMsgBox('VST3 setup could not start or administrator approval was cancelled. Run TurdPolish Setup again to install the VST3.', mbInformation, MB_OK, IDOK);
    end
    else if ResultCode <> 0 then
    begin
      Log('VST3 setup exited with code ' + IntToStr(ResultCode));
      SuppressibleMsgBox('The VST3 could not be installed. Close any audio apps using TurdPolish and run Setup again.', mbInformation, MB_OK, IDOK);
    end;
  end;

  if WizardIsTaskSelected('vbcable') and NeedsCable then
  begin
    ExtractTemporaryFile('TurdPolishPlaybackGuard.exe');
    GuardPath := ExpandConstant('{tmp}\TurdPolishPlaybackGuard.exe');
    SnapshotPath := ExpandConstant('{app}\playback-defaults.xml');
    { VB-CABLE setup can change Windows' default playback device. Save each
      existing playback role before starting the driver installer. }
    GuardOk := Exec(GuardPath, 'capture "' + SnapshotPath + '"', ExpandConstant('{tmp}'),
                    SW_HIDE, ewWaitUntilTerminated, GuardResult);
    if not GuardOk or (GuardResult <> 0) then
    begin
      Log('Could not save Windows playback defaults. VB-CABLE setup was skipped.');
      SuppressibleMsgBox('Windows playback defaults could not be saved. VB-CABLE setup was skipped. ' +
        'You can install it later and check your Windows playback device.', mbInformation, MB_OK, IDOK);
      Exit;
    end;
    if ShellExec('runas', ExpandConstant('{tmp}\TurdPolishVBCable\VBCABLE_Setup_x64.exe'),
                 '-i -h', ExpandConstant('{tmp}\TurdPolishVBCable'), SW_SHOWNORMAL,
                 ewWaitUntilTerminated, ResultCode) then
    begin
      GuardOk := Exec(GuardPath, 'restore "' + SnapshotPath + '"', ExpandConstant('{tmp}'),
                      SW_HIDE, ewWaitUntilTerminated, GuardResult);
      if not GuardOk or (GuardResult <> 0) then
        Log('Could not run playback restoration. TurdPolish will retry at startup.');
      { Keep the snapshot through the first restart in case the driver changes
        the default again while Windows starts its audio service. }
      if ResultCode = 0 then
      begin
        RestartForCable := True;
        { Configure TurdPolish on its next launch, after Windows restarts. }
        if not SaveStringToFile(ExpandConstant('{app}\configure-virtual-mic.flag'), '1', False) then
          MsgBox('Could not schedule automatic microphone setup. Use Virtual microphone setup from the TurdPolish tray menu.', mbInformation, MB_OK);
      end
      else
      begin
        if GuardOk and (GuardResult = 0) then DeleteFile(SnapshotPath);
        MsgBox('VB-CABLE setup returned an error. You can install it from https://www.vb-cable.com/ later.', mbInformation, MB_OK);
      end;
    end
    else
    begin
      DeleteFile(SnapshotPath);
      MsgBox('VB-CABLE setup was cancelled or could not start. TurdPolish is still installed.', mbInformation, MB_OK);
    end;
  end;
end;

function NeedRestart(): Boolean;
begin
  Result := RestartForCable;
end;
