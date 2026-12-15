; Windows installer for BluFox Live for OBS (Inno Setup 6.7.x; the release
; workflow pins 6.7.4, because WizardBackColor, hidebevels and
; WizardSetBackImage need 6.7.0 or newer).
;
; Installs to the OBS 33 plugin location:
;   C:\ProgramData\obs-studio\plugins\blufox-live-obs\blufox-live-obs.dll
;   C:\ProgramData\obs-studio\plugins\blufox-live-obs\data\...
; Portable OBS: copy the same folder into <portable OBS>\plugins\ (see README).
;
; Usually three screens: Welcome (with Install), a paced progress page with
; four named steps, and All set. "OBS is open" and "OBS isn't installed"
; only appear when needed. The fox panel on Welcome and All set runs the
; full height of the window, behind the button bar (a wizard background
; image set per page with WizardSetBackImage).
;
; In-plugin updates start this setup with
;   /SILENT /SUPPRESSMSGBOXES /NORESTART /CLOSEAPPLICATIONS
;   /WAITPID=<OBS process id> /UPDATEEVENT=Local\BluFoxLiveUpdate-<pid> [/REOPENOBS=1]
; It sets the event once it runs with admin rights (so the plugin knows it
; may close OBS), waits for that OBS to exit, installs, and opens OBS again
; when /REOPENOBS=1 was given.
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
AppVerName=BluFox Live for OBS {#AppVersion}
AppPublisher=Arox
AppPublisherURL=https://github.com/D-Arox/BluFox_Live_OBS
AppSupportURL=https://github.com/D-Arox/BluFox_Live_OBS/issues
DefaultDirName={commonappdata}\obs-studio\plugins\blufox-live-obs
DisableDirPage=yes
DisableProgramGroupPage=yes
; Welcome is the last page before installing: Install is right there.
DisableReadyPage=yes
DisableWelcomePage=no
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputDir}
OutputBaseFilename=blufox-live-obs-{#AppVersion}-windows-x64-installer
Compression=lzma2
SolidCompression=yes
UninstallDisplayName=BluFox Live for OBS
UninstallDisplayIcon={app}\blufox-live.ico
SetupIconFile=images\blufox-live.ico
; Look: Inno's own dark style on our background colour, no bevels (6.7.0+).
; Buttons, check boxes and the progress bar keep Inno's dark style.
WizardStyle=modern dark hidebevels
WizardBackColor=#151922
; The large image lives in the background image (full height, see [Code]);
; the small one is the fox mark at the right of each page's header.
WizardImageFile=
WizardSmallImageFile=images\live-mark-100.png,images\live-mark-125.png,images\live-mark-150.png,images\live-mark-175.png,images\live-mark-200.png,images\live-mark-225.png,images\live-mark-250.png
WizardBackImageFile=images\back-inner-100.png,images\back-inner-125.png,images\back-inner-150.png,images\back-inner-175.png,images\back-inner-200.png,images\back-inner-225.png,images\back-inner-250.png
WizardImageStretch=yes
ShowLanguageDialog=no
LanguageDetectionMethod=uilanguage
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"

[Messages]
en.WelcomeLabel1=BluFox Live for OBS
en.WelcomeLabel2=Stream to Twitch, YouTube and Kick at once, right from OBS.%n%nFree and open source (GPL-2.0). Nothing to accept.
en.ClickNext=
en.WizardInstalling=Installing
en.InstallingLabel=
en.FinishedHeadingLabel=All set
en.FinishedLabelNoIcons=Open OBS. The BluFox Live dock is on the right, and setup starts by itself.
en.FinishedLabel=Open OBS. The BluFox Live dock is on the right, and setup starts by itself.
en.ClickFinish=
de.WelcomeLabel1=BluFox Live für OBS
de.WelcomeLabel2=Streame direkt aus OBS gleichzeitig zu Twitch, YouTube und Kick.%n%nFrei und quelloffen (GPL-2.0). Nichts zu bestätigen.
de.ClickNext=
de.WizardInstalling=Installation
de.InstallingLabel=
de.FinishedHeadingLabel=Fertig
de.FinishedLabelNoIcons=Öffne OBS. Das BluFox-Live-Dock ist rechts, und die Einrichtung startet von selbst.
de.FinishedLabel=Öffne OBS. Das BluFox-Live-Dock ist rechts, und die Einrichtung startet von selbst.
de.ClickFinish=

[CustomMessages]
en.OpenObsNow=Open OBS now
en.StepFind=Finding OBS
en.StepCopy=Copying BluFox Live
en.StepDock=Adding the dock to OBS
en.StepCheck=Checking everything
en.CloseObsTitle=Close OBS to continue
en.CloseObsText=OBS is open. Close it, then press Install.
en.CloseObsKeep=Your scenes and settings stay as they are.
en.CheckAgain=Check again
en.NoObsTitle=OBS isn't installed yet
en.NoObsText=BluFox Live will load as soon as you install OBS Studio 31.1 or newer.
en.NoObsAnyway=You can install it now anyway.
en.InstallAnyway=Install anyway
en.CheckFailed=Some BluFox Live files are missing after copying. Please run the setup again.
de.OpenObsNow=OBS jetzt öffnen
de.StepFind=OBS wird gesucht
de.StepCopy=BluFox Live wird kopiert
de.StepDock=Das Dock wird zu OBS hinzugefügt
de.StepCheck=Alles wird geprüft
de.CloseObsTitle=Schließe OBS, um fortzufahren
de.CloseObsText=OBS ist geöffnet. Schließe es und drücke dann Installieren.
de.CloseObsKeep=Deine Szenen und Einstellungen bleiben, wie sie sind.
de.CheckAgain=Erneut prüfen
de.NoObsTitle=OBS ist noch nicht installiert
de.NoObsText=BluFox Live lädt, sobald du OBS Studio 31.1 oder neuer installierst.
de.NoObsAnyway=Du kannst es trotzdem jetzt installieren.
de.InstallAnyway=Trotzdem installieren
de.CheckFailed=Nach dem Kopieren fehlen Dateien von BluFox Live. Bitte starte das Setup erneut.

[InstallDelete]
; OBS asks installers to remove earlier plugin files from this folder.
Type: filesandordirs; Name: "{commonappdata}\obs-studio\plugins\blufox-live-obs"

[Files]
Source: "{#SourceDir}\blufox-live-obs\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs; Excludes: "*.pdb"
Source: "..\..\LICENSE"; DestDir: "{app}"; Flags: ignoreversion
Source: "images\blufox-live.ico"; DestDir: "{app}"; Flags: ignoreversion
; Only used while Setup runs.
Source: "images\back-welcome-*.png"; Flags: dontcopy
Source: "images\back-inner-*.png"; Flags: dontcopy
Source: "images\step-*.png"; Flags: dontcopy
Source: "images\tick-*.png"; Flags: dontcopy

[Run]
; "Open OBS now" on All set; OBS needs its own folder as working directory.
Filename: "{code:ObsExe}"; WorkingDir: "{code:ObsBinDir}"; Description: "{cm:OpenObsNow}"; Flags: postinstall nowait skipifsilent; Check: ObsFound
; After an in-plugin update: OBS opens again, as the user (not elevated).
Filename: "{code:ObsExe}"; WorkingDir: "{code:ObsBinDir}"; Flags: nowait runasoriginaluser; Check: ReopenAfterUpdate

[Code]
const
  SYNCHRONIZE = $00100000;
  EVENT_MODIFY_STATE = $0002;
  PM_REMOVE = 1;
  WAIT_OBJECT_0 = 0;

type
  { Win32 MSG (32-bit Setup) }
  TMsg = record
    hwnd: LongWord;
    message: LongWord;
    wParam: Longint;
    lParam: Longint;
    time: LongWord;
    ptX: Longint;
    ptY: Longint;
  end;

function OpenProcess(dwDesiredAccess: DWORD; bInheritHandle: BOOL; dwProcessId: DWORD): LongWord;
  external 'OpenProcess@kernel32.dll stdcall';
function OpenEvent(dwDesiredAccess: DWORD; bInheritHandle: BOOL; lpName: String): LongWord;
  external 'OpenEventW@kernel32.dll stdcall';
function SetEvent(hEvent: LongWord): BOOL;
  external 'SetEvent@kernel32.dll stdcall';
function WaitForSingleObject(hHandle: LongWord; dwMilliseconds: DWORD): DWORD;
  external 'WaitForSingleObject@kernel32.dll stdcall';
function CloseHandle(hObject: LongWord): BOOL;
  external 'CloseHandle@kernel32.dll stdcall';
function GetTickCount: DWORD;
  external 'GetTickCount@kernel32.dll stdcall';
function PeekMessage(var lpMsg: TMsg; hWnd: LongWord; wMsgFilterMin, wMsgFilterMax, wRemoveMsg: LongWord): BOOL;
  external 'PeekMessageW@user32.dll stdcall';
function TranslateMessage(var lpMsg: TMsg): BOOL;
  external 'TranslateMessage@user32.dll stdcall';
function DispatchMessage(var lpMsg: TMsg): Longint;
  external 'DispatchMessageW@user32.dll stdcall';

var
  CloseObsPage: TWizardPage;
  NoObsPage: TWizardPage;
  CloseObsText: TNewStaticText;
  CheckAgainButton: TNewButton;
  StepMarks: array[0..3] of TBitmapImage;
  StepLabels: array[0..3] of TNewStaticText;
  StepBar: TNewProgressBar;
  FinishTick: TBitmapImage;
  WelcomeBack, InnerBack: TArrayOfGraphic;
  PaceStart: DWORD;
  PaceTotal: Integer;

{ ---- OBS ------------------------------------------------------------------ }

function ObsDir: String;
begin
  Result := '';
  if not RegQueryStringValue(HKLM64, 'SOFTWARE\OBS Studio', '', Result) then
    Result := '';
end;

function ObsExePath: String;
begin
  Result := '';
  if ObsDir <> '' then
    Result := AddBackslash(ObsDir) + 'bin\64bit\obs64.exe';
end;

function ObsFound: Boolean;
begin
  Result := (ObsExePath <> '') and FileExists(ObsExePath);
end;

function ObsExe(Param: String): String;
begin
  Result := ObsExePath;
end;

function ObsBinDir(Param: String): String;
begin
  Result := ExtractFileDir(ObsExePath);
end;

function IsObsRunning: Boolean;
var
  Locator, Service, Found: Variant;
begin
  Result := False;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    Service := Locator.ConnectServer('.', 'root\CIMV2');
    Found := Service.ExecQuery('SELECT ProcessId FROM Win32_Process WHERE Name = ''obs64.exe''');
    Result := Found.Count > 0;
  except
    Log('Could not ask WMI for obs64.exe: ' + GetExceptionMessage);
  end;
end;

function ReopenAfterUpdate: Boolean;
begin
  Result := WizardSilent and (ExpandConstant('{param:REOPENOBS|0}') = '1') and ObsFound;
end;

{ ---- In-plugin updates ------------------------------------------------------ }

function IsUpdateEventName(const Name: String): Boolean;
var
  Prefix, Rest: String;
  I: Integer;
begin
  Prefix := 'Local\BluFoxLiveUpdate-';
  Result := (Length(Name) > Length(Prefix)) and (Length(Name) <= Length(Prefix) + 10) and
    (Copy(Name, 1, Length(Prefix)) = Prefix);
  if not Result then
    Exit;
  Rest := Copy(Name, Length(Prefix) + 1, Length(Name));
  for I := 1 to Length(Rest) do
    if (Rest[I] < '0') or (Rest[I] > '9') then begin
      Result := False;
      Exit;
    end;
end;

function InitializeSetup: Boolean;
var
  EventName: String;
  Pid: Integer;
  H: LongWord;
begin
  Result := True;
  { Tell the plugin this setup runs (with admin rights now), so it can close OBS. }
  EventName := ExpandConstant('{param:UPDATEEVENT|}');
  if IsUpdateEventName(EventName) then begin
    H := OpenEvent(EVENT_MODIFY_STATE, False, EventName);
    if H <> 0 then begin
      SetEvent(H);
      CloseHandle(H);
    end;
  end;
  { Then wait for that OBS to exit (at most two minutes; /CLOSEAPPLICATIONS
    still closes anything that holds our files). }
  Pid := StrToIntDef(ExpandConstant('{param:WAITPID|0}'), 0);
  if Pid > 0 then begin
    H := OpenProcess(SYNCHRONIZE, False, Pid);
    if H <> 0 then begin
      Log('Waiting for OBS (process ' + IntToStr(Pid) + ') to close');
      WaitForSingleObject(H, 120000);
      CloseHandle(H);
    end;
  end;
end;

{ ---- Paced progress --------------------------------------------------------- }

procedure PumpMessages;
var
  Msg: TMsg;
begin
  while PeekMessage(Msg, 0, 0, 0, PM_REMOVE) do begin
    TranslateMessage(Msg);
    DispatchMessage(Msg);
  end;
end;

function ScaleSuffix: String;
begin
  if ScaleX(100) >= 250 then
    Result := '3x'
  else if ScaleX(100) >= 125 then
    Result := '2x'
  else
    Result := '1x';
end;

procedure LoadPng(Image: TBitmapImage; const Name: String);
var
  Png: TPngImage;
begin
  if not FileExists(ExpandConstant('{tmp}\') + Name) then
    ExtractTemporaryFile(Name);
  Png := TPngImage.Create;
  try
    Png.LoadFromFile(ExpandConstant('{tmp}\') + Name);
    Image.PngImage := Png;
  finally
    Png.Free;
  end;
end;

procedure SetStep(Index: Integer; const State: String);
begin
  LoadPng(StepMarks[Index], 'step-' + State + '-' + ScaleSuffix + '.png');
  if State = 'now' then
    StepLabels[Index].Font.Style := [fsBold]
  else
    StepLabels[Index].Font.Style := [];
  if State = 'todo' then
    StepLabels[Index].Font.Color := $A6968D  { #8d96a6 }
  else
    StepLabels[Index].Font.Color := $F7F3F1; { #f1f3f7 }
end;

{ Moves the bar smoothly towards 'UntilMs' (since PaceStart), keeping the
  window responsive. A step that takes longer than its minimum just does. }
procedure PaceTo(UntilMs: Integer);
var
  Elapsed: Integer;
begin
  repeat
    Elapsed := Integer(GetTickCount - PaceStart);
    if PaceTotal > 0 then
      StepBar.Position := (Elapsed * 1000) div PaceTotal;
    PumpMessages;
    Sleep(15);
  until Elapsed >= UntilMs;
end;

procedure CurStepChanged(CurStep: TSetupStep);
var
  Missing: Boolean;
begin
  if CurStep = ssInstall then begin
    if WizardSilent then
      Exit; { silent installs skip the pacing }
    { 1. Finding OBS (real: reads where OBS is installed) }
    PaceStart := GetTickCount;
    PaceTotal := 4800;
    SetStep(0, 'now');
    if ObsFound then
      Log('OBS found in ' + ObsDir)
    else
      Log('OBS not found');
    PaceTo(700);
    SetStep(0, 'done');
    SetStep(1, 'now');
  end else if CurStep = ssPostInstall then begin
    Missing := not FileExists(ExpandConstant('{app}\blufox-live-obs.dll'));
    if WizardSilent then begin
      if Missing then
        Log('blufox-live-obs.dll is missing after copying');
      Exit;
    end;
    { 2. Copying (done by Inno just now) }
    PaceTo(2500);
    SetStep(1, 'done');
    { 3. Adding the dock to OBS (real: the plugin is in OBS's plugin folder) }
    SetStep(2, 'now');
    PaceTo(3500);
    SetStep(2, 'done');
    { 4. Checking everything (real: plugin and its data folder are in place) }
    SetStep(3, 'now');
    Missing := Missing or not DirExists(ExpandConstant('{app}\data\locale'));
    PaceTo(4300);
    if Missing then
      MsgBox(CustomMessage('CheckFailed'), mbError, MB_OK);
    SetStep(3, 'done');
    StepBar.Position := 1000;
    PaceTo(4800); { a short hold on the green ticks, then All set }
  end;
end;

procedure CurInstallProgressChanged(CurProgress, MaxProgress: Integer);
begin
  if not WizardSilent and (PaceTotal > 0) then
    StepBar.Position := (Integer(GetTickCount - PaceStart) * 1000) div PaceTotal;
end;

{ ---- Pages ------------------------------------------------------------------ }

procedure LoadBackImages(var Images: TArrayOfGraphic; const Prefix: String);
var
  Scales: array[0..6] of String;
  I: Integer;
  Png: TPngImage;
begin
  Scales[0] := '100'; Scales[1] := '125'; Scales[2] := '150'; Scales[3] := '175';
  Scales[4] := '200'; Scales[5] := '225'; Scales[6] := '250';
  SetLength(Images, 7);
  for I := 0 to 6 do begin
    ExtractTemporaryFile(Prefix + Scales[I] + '.png');
    Png := TPngImage.Create;
    Png.LoadFromFile(ExpandConstant('{tmp}\') + Prefix + Scales[I] + '.png');
    Images[I] := Png;
  end;
end;

procedure CheckAgainClick(Sender: TObject);
begin
  WizardForm.NextButton.Enabled := not IsObsRunning;
end;

function MakeText(Page: TWizardPage; Top: Integer; const Text: String; Size: Integer; Bold: Boolean): TNewStaticText;
begin
  Result := TNewStaticText.Create(Page);
  Result.Parent := Page.Surface;
  Result.Left := ScaleX(40);
  Result.Top := Top;
  Result.Width := Page.SurfaceWidth - ScaleX(40);
  Result.WordWrap := True;
  Result.AutoSize := True;
  Result.Caption := Text;
  Result.Font.Size := Size;
  if Bold then
    Result.Font.Style := [fsBold];
end;

procedure InitializeWizard;
var
  I, Y: Integer;
  T: TNewStaticText;
begin
  { Bigger heading and text on Welcome and All set. }
  WizardForm.WelcomeLabel1.Font.Size := 18;
  WizardForm.WelcomeLabel2.Font.Size := 11;
  WizardForm.FinishedHeadingLabel.Font.Size := 18;
  WizardForm.FinishedLabel.Font.Size := 11;
  WizardForm.AdjustLabelHeight(WizardForm.WelcomeLabel1);
  WizardForm.WelcomeLabel2.Top := WizardForm.WelcomeLabel1.Top + WizardForm.WelcomeLabel1.Height + ScaleY(8);

  { All set: a green tick above the heading. }
  FinishTick := TBitmapImage.Create(WizardForm);
  FinishTick.BackColor := clNone; { no square behind the transparent PNG }
  FinishTick.Parent := WizardForm.FinishedPage;
  FinishTick.Left := WizardForm.FinishedHeadingLabel.Left;
  FinishTick.Top := WizardForm.FinishedHeadingLabel.Top;
  FinishTick.Width := ScaleX(56);
  FinishTick.Height := ScaleY(56);
  FinishTick.Stretch := True;
  LoadPng(FinishTick, 'tick-' + ScaleSuffix + '.png');
  WizardForm.FinishedHeadingLabel.Top := FinishTick.Top + FinishTick.Height + ScaleY(14);
  WizardForm.AdjustLabelHeight(WizardForm.FinishedHeadingLabel);
  WizardForm.FinishedLabel.Top := WizardForm.FinishedHeadingLabel.Top + WizardForm.FinishedHeadingLabel.Height + ScaleY(8);
  WizardForm.AdjustLabelHeight(WizardForm.FinishedLabel);
  WizardForm.RunList.Top := WizardForm.FinishedLabel.Top + WizardForm.FinishedLabel.Height + ScaleY(14);

  { Installing: four named steps and one smooth bar instead of file names. }
  WizardForm.StatusLabel.Visible := False;
  WizardForm.FilenameLabel.Visible := False;
  WizardForm.ProgressGauge.Visible := False;
  Y := 0;
  for I := 0 to 3 do begin
    StepMarks[I] := TBitmapImage.Create(WizardForm);
    StepMarks[I].BackColor := clNone; { no square behind the transparent PNG }
    StepMarks[I].Parent := WizardForm.InstallingPage;
    StepMarks[I].Left := 0;
    StepMarks[I].Top := Y;
    StepMarks[I].Width := ScaleX(22);
    StepMarks[I].Height := ScaleY(22);
    StepMarks[I].Stretch := True;
    StepLabels[I] := TNewStaticText.Create(WizardForm);
    StepLabels[I].Parent := WizardForm.InstallingPage;
    StepLabels[I].Left := ScaleX(34);
    StepLabels[I].Top := Y + ScaleY(2);
    StepLabels[I].Font.Size := 11;
    Y := Y + ScaleY(35);
  end;
  StepLabels[0].Caption := CustomMessage('StepFind');
  StepLabels[1].Caption := CustomMessage('StepCopy');
  StepLabels[2].Caption := CustomMessage('StepDock');
  StepLabels[3].Caption := CustomMessage('StepCheck');
  for I := 0 to 3 do
    SetStep(I, 'todo');
  StepBar := TNewProgressBar.Create(WizardForm);
  StepBar.Parent := WizardForm.InstallingPage;
  StepBar.Left := 0;
  StepBar.Top := Y + ScaleY(4);
  StepBar.Width := WizardForm.InstallingPage.Width;
  StepBar.Height := ScaleY(10);
  StepBar.Min := 0;
  StepBar.Max := 1000;

  { Only when needed: OBS missing, or OBS open. }
  NoObsPage := CreateCustomPage(wpWelcome, CustomMessage('NoObsTitle'), '');
  T := MakeText(NoObsPage, 0, CustomMessage('NoObsText'), 12, False);
  MakeText(NoObsPage, T.Top + T.Height + ScaleY(12), CustomMessage('NoObsAnyway'), 11, False);
  CloseObsPage := CreateCustomPage(NoObsPage.ID, CustomMessage('CloseObsTitle'), '');
  CloseObsText := MakeText(CloseObsPage, 0, CustomMessage('CloseObsText'), 12, False);
  T := MakeText(CloseObsPage, CloseObsText.Top + CloseObsText.Height + ScaleY(12), CustomMessage('CloseObsKeep'), 11, False);
  CheckAgainButton := TNewButton.Create(CloseObsPage);
  CheckAgainButton.Parent := CloseObsPage.Surface;
  CheckAgainButton.Left := ScaleX(40);
  CheckAgainButton.Top := T.Top + T.Height + ScaleY(14);
  CheckAgainButton.Width := ScaleX(110);
  CheckAgainButton.Height := ScaleY(26);
  CheckAgainButton.Caption := CustomMessage('CheckAgain');
  CheckAgainButton.OnClick := @CheckAgainClick;

  LoadBackImages(WelcomeBack, 'back-welcome-');
  LoadBackImages(InnerBack, 'back-inner-');
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := False;
  if PageID = NoObsPage.ID then
    Result := ObsFound;
  if PageID = CloseObsPage.ID then
    Result := WizardSilent or not IsObsRunning;
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  { The fox panel runs the full height of the window, behind and beside the
    buttons, on Welcome and All set; the other pages show the plain header. }
  if (CurPageID = wpWelcome) or (CurPageID = wpFinished) then
    WizardSetBackImage(WelcomeBack, True, True, 255)
  else
    WizardSetBackImage(InnerBack, True, True, 255);
  if CurPageID = wpWelcome then
    WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall);
  if CurPageID = NoObsPage.ID then
    WizardForm.NextButton.Caption := CustomMessage('InstallAnyway');
  if CurPageID = CloseObsPage.ID then begin
    WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall);
    WizardForm.NextButton.Enabled := not IsObsRunning;
  end;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := True;
  if (CurPageID = CloseObsPage.ID) and not WizardSilent then begin
    Result := not IsObsRunning;
    WizardForm.NextButton.Enabled := Result;
  end;
end;
