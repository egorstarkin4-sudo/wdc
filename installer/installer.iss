; ==============================================================================
; Inno Setup Script: Windows Desktop Customizer (WDC)
; Author: Sade
; ==============================================================================

#define MyAppName "Windows Desktop Customizer"
#define MyAppShortName "WDC"
#define MyAppVersion "1.0.0"
#define MyAppPublisher "Sade"
#define MyAppExeName "WDC.exe"

[Setup]
AppId={{5A8D3F91-C82E-4F29-87B1-4A59CEB11234}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppShortName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
OutputDir=..\bin
OutputBaseFilename=WDC_Setup_v{#MyAppVersion}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
CloseApplications=yes
RestartApplications=no
SetupIconFile=..\src\app.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
ChangesAssociations=yes

[Languages]
Name: "russian"; MessagesFile: "compiler:Languages\Russian.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "startup"; Description: "Запускать WDC автоматически при входе в Windows"; GroupDescription: "Автозагрузка:"

[Files]
Source: "..\build\{#MyAppExeName}"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\web\*"; DestDir: "{app}\web"; Flags: ignoreversion recursesubdirs createallsubdirs
; Если используется динамический загрузчик
Source: "..\build\WebView2Loader.dll"; DestDir: "{app}"; Flags: ignoreversion skipifsourcedoesntexist

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
; Контекстное меню Рабочего стола
Root: HKCU; Subkey: "Software\Classes\DesktopBackground\Shell\WDC"; ValueType: string; ValueName: ""; ValueData: "Создать красивую папку (WDC)"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\DesktopBackground\Shell\WDC"; ValueType: string; ValueName: "MUIVerb"; ValueData: "Создать красивую папку (WDC)"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\DesktopBackground\Shell\WDC"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\{#MyAppExeName}"",0"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\DesktopBackground\Shell\WDC\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" --create"; Flags: uninsdeletekey

; Контекстное меню фона папок
Root: HKCU; Subkey: "Software\Classes\Directory\Background\shell\WDC"; ValueType: string; ValueName: ""; ValueData: "Создать красивую папку (WDC)"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\Directory\Background\shell\WDC"; ValueType: string; ValueName: "MUIVerb"; ValueData: "Создать красивую папку (WDC)"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\Directory\Background\shell\WDC"; ValueType: string; ValueName: "Icon"; ValueData: """{app}\{#MyAppExeName}"",0"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\Directory\Background\shell\WDC\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" --create"; Flags: uninsdeletekey

; Современное меню Windows 11: ПКМ -> Создать -> Красивую папку (WDC)
Root: HKCU; Subkey: "Software\Classes\.wdcfolder"; ValueType: string; ValueName: ""; ValueData: "WDC.Folder"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\.wdcfolder\ShellNew"; ValueType: string; ValueName: "Command"; ValueData: """{app}\{#MyAppExeName}"" --create"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\.wdcfolder\ShellNew"; ValueType: string; ValueName: "IconPath"; ValueData: """{app}\{#MyAppExeName}"",0"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\WDC.Folder"; ValueType: string; ValueName: ""; ValueData: "Красивую папку (WDC)"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\WDC.Folder\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"",0"; Flags: uninsdeletekey
Root: HKCU; Subkey: "Software\Classes\WDC.Folder\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" --create"; Flags: uninsdeletekey

[Run]
; Мгновенный автозапуск через Task Scheduler (ONLOGON, Priority 4, без 10-сек задержки Windows Run)
Filename: "{app}\{#MyAppExeName}"; Parameters: "--install-autostart"; Tasks: startup; Flags: runhidden waituntilterminated
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\{#MyAppExeName}"; Parameters: "--remove-autostart"; Flags: runhidden waituntilterminated; RunOnceId: "RemoveWDCAutostart"
