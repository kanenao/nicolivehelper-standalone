#define AppVersion "0.1.2"
[Setup]
AppId={{6FCA76EC-55C2-4BA4-AC54-C2B890176060}
AppName=KANACHIN NicoLive Multi Viewer
AppVersion={#AppVersion}
AppPublisher=KANACHIN
DefaultDirName={commonappdata}\obs-studio\plugins\kanachin-nicolive
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\dist
OutputBaseFilename=KANACHIN-NicoLive-Multi-Viewer-v{#AppVersion}-Setup-x64
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayName=KANACHIN NicoLive Multi Viewer
SetupLogging=yes
CloseApplications=yes
RestartApplications=no
[Languages]
Name: "japanese"; MessagesFile: "compiler:Languages\Japanese.isl"
[Files]
Source: "..\dist\stage\kanachin-nicolive\bin\64bit\kanachin-nicolive.dll"; DestDir: "{app}\bin\64bit"; Flags: ignoreversion; Check: UseLegacyLayout
Source: "..\dist\stage\kanachin-nicolive\bin\64bit\kanachin-nicolive.dll"; DestDir: "{app}"; Flags: ignoreversion; Check: not UseLegacyLayout
Source: "..\dist\stage\kanachin-nicolive\data\*"; DestDir: "{app}\data"; Flags: ignoreversion recursesubdirs createallsubdirs
[Code]
var
  ObsPage: TInputDirWizardPage;
  ModernLayout, ObsValidated: Boolean;

function RunningOBS(): Boolean;
var Locator, WMI, Processes: Variant;
begin
  Result := True;
  try
    Locator := CreateOleObject('WbemScripting.SWbemLocator');
    WMI := Locator.ConnectServer('.', 'root\cimv2');
    Processes := WMI.ExecQuery('SELECT ProcessId FROM Win32_Process WHERE Name="obs64.exe" OR Name="obs32.exe"');
    Result := Processes.Count > 0;
  except
    Log('Unable to verify OBS process state');
  end;
end;

function UseLegacyLayout(): Boolean;
begin
  Result := not ModernLayout;
end;

function ObsExe(Root: String): String;
begin
  Result := AddBackslash(Root) + 'bin\64bit\obs64.exe';
end;

function FindOBS(): String;
var P: String;
begin
  Result := ExpandConstant('{autopf}\obs-studio');
  if FileExists(ObsExe(Result)) then Exit;
  if RegQueryStringValue(HKLM64, 'SOFTWARE\OBS Studio', 'InstallDir', P) then
    if FileExists(ObsExe(P)) then begin Result := P; Exit; end;
  if RegQueryStringValue(HKLM64, 'SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\OBS Studio', 'InstallLocation', P) then
    if FileExists(ObsExe(P)) then begin Result := P; Exit; end;
end;

procedure InitializeWizard();
begin
  ObsPage := CreateInputDirPage(wpWelcome, 'OBS Studio を確認',
    '通常インストール版のOBS Studioを選んでください。',
    '自動検出されたフォルダーを確認し、OBSを完全に終了してください。ポータブル版は対象外です。',
    False, '');
  ObsPage.Add('OBS Studio のフォルダー');
  ObsPage.Values[0] := FindOBS();
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var V: String; Major: Integer;
begin
  Result := True;
  if CurPageID <> ObsPage.ID then Exit;
  Result := False;
  ObsValidated := False;
  if not FileExists(ObsExe(ObsPage.Values[0])) then begin
    MsgBox('OBS Studio の obs64.exe が見つかりません。OBS Studio のフォルダーを指定してください。', mbError, MB_OK); Exit;
  end;
  if not GetVersionNumbersString(ObsExe(ObsPage.Values[0]), V) then begin
    MsgBox('OBS Studio のバージョンを確認できません。', mbError, MB_OK); Exit;
  end;
  Major := StrToIntDef(Copy(V, 1, Pos('.', V) - 1), 0);
  if Major < 33 then begin
    MsgBox('OBS Studio 33 以上が必要です。', mbError, MB_OK); Exit;
  end;
  ModernLayout := Major >= 34;
  if FileExists(AddBackslash(ObsPage.Values[0]) + 'obs-plugins\64bit\kanachin-nicolive.dll') then begin
    MsgBox('旧手動導入版のDLLが見つかりました。OBSを終了し、旧版の kanachin-nicolive.dll のみを移動してから再実行してください。', mbError, MB_OK); Exit;
  end;
  if Copy(V,1,6) <> '33.0.3' then
    if MsgBox('開発基準は OBS 33.0.3 です。検出されたバージョン: ' + V + #13#10 + 'このバージョンの互換性は未検証です。続行しますか？', mbConfirmation, MB_YESNO) <> IDYES then Exit;
  ObsValidated := True;
  Result := True;
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not ObsValidated then begin
    Result := 'OBS Studio の確認が必要です。通常のインストール画面で実行してください。'; Exit;
  end;
  if RunningOBS() then begin
    Result := 'OBS Studio が起動中、または終了状態を確認できません。OBSを閉じてから再試行してください。'; Exit;
  end;
  { Refuse automatic removal of old layout; preserve user files and avoid double installation. }
  if ModernLayout and FileExists(ExpandConstant('{app}\bin\64bit\kanachin-nicolive.dll')) then
    Result := '旧版がインストール済みです。Windowsのインストールされているアプリから旧版をアンインストールしてから再実行してください。'
  else if (not ModernLayout) and FileExists(ExpandConstant('{app}\kanachin-nicolive.dll')) then
    Result := '別形式の旧版がインストール済みです。旧版をアンインストールしてから再実行してください。';
end;

function InitializeUninstall(): Boolean;
begin
  Result := not RunningOBS();
  if not Result then MsgBox('OBS Studio を終了してからアンインストールしてください。', mbError, MB_OK);
end;
