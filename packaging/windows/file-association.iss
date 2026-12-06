; Included by the CPack Inno Setup generator (CPACK_INNOSETUP_EXTRA_SCRIPTS).
; Adds FlipX to Explorer's "Open with" list for .pdf files. It does NOT take
; over the user's default PDF application.

[Registry]
Root: HKA; Subkey: "Software\Classes\FlipX.Document"; ValueType: string; ValueName: ""; ValueData: "PDF Document"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\FlipX.Document\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\bin\FlipX.exe,0"
Root: HKA; Subkey: "Software\Classes\FlipX.Document\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\FlipX.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\.pdf\OpenWithProgids"; ValueType: string; ValueName: "FlipX.Document"; ValueData: ""; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\Applications\FlipX.exe\SupportedTypes"; ValueType: string; ValueName: ".pdf"; ValueData: ""; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\FlipX.exe\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\bin\FlipX.exe"" ""%1"""
