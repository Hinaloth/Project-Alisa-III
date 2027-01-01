; Project Alisa III - installer for Windows (Inno Setup 6.5 or newer).
; make_installers.sh runs this with /DVersion=... /DStage=(prepared files).
;
; The setup holds the source, a compiler and SDL 3, but no game program and
; no ROM. It compiles the game in a temporary folder from the player's own
; ROM (PrepareToInstall below) and only then installs anything.
;
; For unattended installs: /VERYSILENT /DIR="folder" /ROM="file" [/IMPORTSAVE]

#define Name "Project Alisa III"

[Setup]
AppId={{6B0E5B1A-3C1D-4C57-9F0B-A115A3000001}
AppName={#Name}
AppVersion={#Version}
AppVerName={#Name} {#Version}
DefaultDirName={sd}\Games\{#Name}
DisableDirPage=no
DisableProgramGroupPage=yes
DisableReadyPage=no
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
Compression=lzma2/ultra64
SolidCompression=yes
LZMAUseSeparateProcess=yes
LZMANumBlockThreads=1
WizardStyle=modern
SetupIconFile={#Stage}\game\installer\alisa3.ico
UninstallDisplayIcon={app}\alisa3.exe
UninstallDisplayName={#Name}
OutputBaseFilename=alisa3-{#Version}-windows-setup
VersionInfoVersion={#Version}
ExtraDiskSpaceRequired=8000000
CloseApplications=yes
SetupLogging=yes

[Messages]
WelcomeLabel2=This will compile [name/ver] on your computer from your own copy of Phantasy Star III (Mega Drive / Genesis, USA/Europe release).%n%nYou need its ROM file (.bin, .md, .gen or .smd). Nothing is downloaded.
FinishedLabel=Setup has installed [name] on your computer.%n%nThe program contains your ROM, so never share it. Your saves are kept in the game's folder, and stay if you update or uninstall.

[Files]
; Only unpacked to the temporary folder, by PrepareToInstall
Source: "{#Stage}\*"; DestDir: "{tmp}\b"; Flags: dontcopy recursesubdirs createallsubdirs
; Made by PrepareToInstall
Source: "{tmp}\b\out\alisa3.exe"; DestDir: "{app}"; Flags: external ignoreversion
Source: "{#Stage}\sdl\SDL3.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\game\installer\READ ME.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#Stage}\licences\*"; DestDir: "{app}\licences"; Flags: ignoreversion
; The player's own files: never overwritten, never removed
Source: "{code:SaveFile}"; DestDir: "{app}"; DestName: "alisa3.srm"; Flags: external onlyifdoesntexist uninsneveruninstall skipifsourcedoesntexist; Check: ImportSave

[Tasks]
Name: desktopicon; Description: "Add a shortcut on the desktop"

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\alisa3.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\alisa3.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[UninstallDelete]
; Written by the game: the F1 menu settings. Saved games stay.
Type: files; Name: "{app}\settings.cfg"

[Run]
Filename: "{app}\alisa3.exe"; Description: "Play now"; WorkingDir: "{app}"; Flags: postinstall nowait skipifsilent

[Code]
const
  ROM_SIZE = 786432;
  ROM_SHA256 = 'cb837a2b10b8d219d844a55d8ec25581a57152f5ee8361ab62389354170a21d5';
  WRONG_ROM = 'This is not the ROM the game needs. It must be Phantasy Star III: Generations of Doom, the USA/Europe release (CRC32 C6B42B0F), unmodified.';

var
  RomPage: TInputFileWizardPage;
  SavePage: TInputOptionWizardPage;
  Progress: TOutputProgressWizardPage;
  Rom: AnsiString;       { the checked ROM, as a plain image }
  RomLoadedFrom: String;

procedure InitializeWizard;
begin
  RomPage := CreateInputFilePage(wpWelcome, 'Your ROM', 'Where is your copy of Phantasy Star III?',
    'Choose the ROM file of Phantasy Star III: Generations of Doom, USA/Europe release. It is only read, never changed.');
  RomPage.Add('ROM file:', 'Mega Drive ROMs|*.bin;*.md;*.gen;*.smd|All files|*.*', '.md');
  RomPage.Values[0] := ExpandConstant('{param:ROM|}');
  SavePage := CreateInputOptionPage(wpSelectDir, 'Your save', 'There is a saved game next to your ROM.',
    'Setup can copy it into the game. The original stays as it is.', False, False);
  SavePage.Add('Copy my save into the game');
  SavePage.Values[0] := True;
  Progress := CreateOutputProgressPage('Compiling the game', 'This takes a few minutes.');
end;

{ An .smd copy: a 512-byte header, then 16 KiB blocks holding the odd bytes
  first and the even bytes after them. }
function Deinterleave(const Raw: AnsiString): AnsiString;
var
  Block, I: Integer;
begin
  SetLength(Result, ROM_SIZE);
  Block := 0;
  while Block < ROM_SIZE do begin
    for I := 0 to 8191 do begin
      Result[Block + I * 2 + 2] := Raw[512 + Block + I + 1];
      Result[Block + I * 2 + 1] := Raw[512 + Block + 8192 + I + 1];
    end;
    Block := Block + 16384;
  end;
end;

{ Loads and checks the ROM. Returns what is wrong, or '' when it is good. }
function LoadRom(FileName: String): String;
var
  Raw: AnsiString;
  Size: Integer;
begin
  Result := '';
  if (Rom <> '') and (RomLoadedFrom = FileName) then
    exit;
  Rom := '';
  if FileName = '' then
    Result := 'Choose your ROM file first.'
  else if not FileSize(FileName, Size) then
    Result := 'This file can''t be read:' + #13#10 + FileName
  else if (Size <> ROM_SIZE) and (Size <> ROM_SIZE + 512) then
    Result := WRONG_ROM
  else if not LoadStringFromFile(FileName, Raw) then
    Result := 'This file can''t be read:' + #13#10 + FileName
  else begin
    if Size <> ROM_SIZE then
      Raw := Deinterleave(Raw);
    if GetSHA256OfString(Raw) <> ROM_SHA256 then
      Result := WRONG_ROM
    else begin
      Rom := Raw;
      RomLoadedFrom := FileName;
    end;
  end;
end;

function SaveFile(Param: String): String;
begin
  Result := ChangeFileExt(RomPage.Values[0], '.srm');
end;

function CanImportSave: Boolean;
begin
  Result := FileExists(SaveFile('')) and not FileExists(AddBackslash(WizardDirValue) + 'alisa3.srm')
    and not DirExists(AddBackslash(WizardDirValue) + 'save');
end;

function ImportSave: Boolean;
begin
  if WizardSilent then
    Result := Pos('/IMPORTSAVE', Uppercase(GetCmdTail)) > 0
  else
    Result := SavePage.Values[0];
  Result := Result and CanImportSave;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := (PageID = SavePage.ID) and not CanImportSave;
end;

{ The game saves next to itself, so it can't live in a protected folder. }
function FolderProblem(Dir: String): String;
var
  D, Parent: String;
  I: Integer;
  Locked: array of String;
begin
  Result := '';
  D := Uppercase(AddBackslash(Dir));
  SetArrayLength(Locked, 3);
  Locked[0] := ExpandConstant('{commonpf32}');
  Locked[1] := ExpandConstant('{commonpf64}');
  Locked[2] := ExpandConstant('{win}');
  for I := 0 to 2 do
    if Pos(Uppercase(AddBackslash(Locked[I])), D) = 1 then begin
      Result := 'The game keeps its saves next to itself, and Windows doesn''t let programs do that in this folder. Choose another one, such as ' +
        ExpandConstant('{sd}\Games\{#Name}') + '.';
      exit;
    end;
  { Can this account write there? Try in the deepest folder that exists. }
  Parent := RemoveBackslashUnlessRoot(Dir);
  while (Parent <> '') and not DirExists(Parent) and (ExtractFileDir(Parent) <> Parent) do
    Parent := ExtractFileDir(Parent);
  Parent := AddBackslash(Parent) + 'alisa3-setup-test';
  if CreateDir(Parent) then
    RemoveDir(Parent)
  else
    Result := 'Your account can''t write to this folder. Choose another one.';
end;

function NextButtonClick(CurPageID: Integer): Boolean;
var
  Problem: String;
begin
  Problem := '';
  if CurPageID = RomPage.ID then
    Problem := LoadRom(RomPage.Values[0])
  else if CurPageID = wpSelectDir then
    Problem := FolderProblem(WizardDirValue);
  Result := Problem = '';
  if not Result then
    SuppressibleMsgBox(Problem, mbError, MB_OK, IDOK);
end;

function UpdateReadyMemo(Space, NewLine, MemoUserInfoInfo, MemoDirInfo, MemoTypeInfo,
  MemoComponentsInfo, MemoGroupInfo, MemoTasksInfo: String): String;
begin
  Result := 'Your ROM:' + NewLine + Space + RomPage.Values[0] + NewLine + NewLine + MemoDirInfo;
  if ImportSave then
    Result := Result + NewLine + NewLine + 'Your save is copied from:' + NewLine + Space + SaveFile('');
  if MemoTasksInfo <> '' then
    Result := Result + NewLine + NewLine + MemoTasksInfo;
end;

function CountObjects(Folder: String): Integer;
var
  R: TFindRec;
begin
  Result := 0;
  if FindFirst(Folder + '\*.o', R) then
    try
      repeat
        Result := Result + 1;
      until not FindNext(R);
    finally
      FindClose(R);
    end;
end;

procedure StartStep(Work, Name: String);
var
  Code: Integer;
begin
  if not Exec(ExpandConstant('{cmd}'), '/d /c game\installer\windows\step.cmd ' + Name, Work, SW_HIDE, ewNoWait, Code) then
    SaveStringToFile(Work + '\done-' + Name + '.txt', '1', False);
end;

function StepDone(Work, Name: String): Boolean;
begin
  Result := FileExists(Work + '\done-' + Name + '.txt');
end;

{ '' if the step worked, otherwise the end of its output }
function StepError(Work, Name: String): String;
var
  S: AnsiString;
begin
  Result := '';
  if LoadStringFromFile(Work + '\done-' + Name + '.txt', S) and (Trim(String(S)) = '0') then
    exit;
  LoadStringFromFile(Work + '\log-' + Name + '.txt', S);
  Log('Step ' + Name + ' failed:' + #13#10 + String(S));
  Result := Trim(String(S));
  if Length(Result) > 600 then
    Result := Copy(Result, 1, 600) + '...';
  if Result = '' then
    Result := 'The compiler did not start.';
end;

{ Compiles the game in Work. Returns '' or what went wrong. }
function BuildGame(Work: String): String;
var
  I, Total, Ticks: Integer;
  Name: String;
  List: TArrayOfString;
begin
  CreateDir(Work + '\obj');
  CreateDir(Work + '\out');
  if not SaveStringToFile(Work + '\game\src\rom.bin', Rom, False) then begin
    Result := 'The temporary folder is full or can''t be written to.';
    exit;
  end;

  Progress.SetText('Preparing the compiler (the longest step)...', '');
  StartStep(Work, 'warm');
  Ticks := 0;
  while not StepDone(Work, 'warm') do begin
    Sleep(100);
    Ticks := Ticks + 1;
    { No way to know how far it is: move ever more slowly towards 60 }
    Progress.SetProgress(20 + (40 * Ticks) div (Ticks + 400), 100);
  end;
  Result := StepError(Work, 'warm');
  if Result <> '' then exit;

  LoadStringsFromFile(Work + '\objects.txt', List);
  Total := GetArrayLength(List);
  for I := 1 to 4 do
    StartStep(Work, 'job' + IntToStr(I));
  for I := 1 to 4 do begin
    Name := 'job' + IntToStr(I);
    while not StepDone(Work, Name) do begin
      Sleep(100);
      Progress.SetText('Compiling the game...', '');
      Progress.SetProgress(60 + (32 * CountObjects(Work + '\obj')) div Total, 100);
    end;
  end;
  for I := 1 to 4 do begin
    Result := StepError(Work, 'job' + IntToStr(I));
    if Result <> '' then exit;
  end;

  Progress.SetText('Putting it together...', '');
  Progress.SetProgress(93, 100);
  StartStep(Work, 'link');
  while not StepDone(Work, 'link') do begin
    Sleep(100);
    Progress.SetProgress(94, 100);
  end;
  Result := StepError(Work, 'link');
  if (Result = '') and not FileExists(Work + '\out\alisa3.exe') then
    Result := 'The finished program disappeared. An antivirus program may have removed it.';
  Progress.SetProgress(100, 100);
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Problem: String;
  I: Integer;
  Parts: TArrayOfString;
begin
  Result := LoadRom(RomPage.Values[0]);
  if Result = '' then
    Result := FolderProblem(WizardDirValue);
  if Result <> '' then
    exit;
  Progress.SetText('Unpacking the compiler...', '');
  Progress.SetProgress(0, 100);
  Progress.Show;
  try
    if not FileExists(ExpandConstant('{tmp}\b\objects.txt')) then begin
      Parts := StringSplit('*.txt|game\*|licences\*|sdl\*|zig\zig.exe|zig\lib\compiler*|zig\lib\c\*|zig\lib\include\*|zig\lib\libc\*|zig\lib\*|zig\*', ['|'], stExcludeEmpty);
      for I := 0 to GetArrayLength(Parts) - 1 do begin
        ExtractTemporaryFiles('{tmp}\b\' + Parts[I]);
        Progress.SetProgress((20 * (I + 1)) div GetArrayLength(Parts), 100);
      end;
    end;
    Problem := BuildGame(ExpandConstant('{tmp}\b'));
  finally
    Progress.Hide;
  end;
  if Problem <> '' then
    Result := 'The game could not be compiled, so nothing was installed.' + #13#10#13#10 + Problem;
end;
