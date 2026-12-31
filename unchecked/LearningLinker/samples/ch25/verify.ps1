# 第25章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

function Get-Members([string]$Command) { @((Invoke-Expression "$Command 2>`$null") -match '^loaded|Loaded ').Count }

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O2 /GS- /Zl switch.cpp; cl /nologo /c /MD ret42.cpp hello.cpp'
Step 'switch'  'minilink switch.obj /ENTRY:entry; .\switch.exe' -Expect 42
Step 'switch-symbols' '(minilink --dump switch.obj) -match "ImageBase|ADDR32NB"'
Step 'link'    'minilink ret42.obj'
Step 'run'     '.\ret42.exe' -Expect 42
Step 'printf'  'minilink hello.obj 2>$null; .\hello.exe'
Step 'undefined' '(dumpbin /nologo /symbols "$env:VCToolsInstallDir\lib\x64\msvcrt.lib") -match "UNDEF .*(__guard_|__enclave|__volatile|__ImageBase)" -replace "^.*\| ", "" | Sort-Object -Unique'
Step 'config'  '(dumpbin /nologo /headers /loadconfig hello.exe) -match "Load Configuration Dir|^ +[0-9A-F]{8} size$|Security Cookie|Guard (CF|Flags)|CF Instr"'
Step 'config-ms' 'link /nologo hello.obj /OUT:ms.exe; (dumpbin /nologo /loadconfig ms.exe) -match "Guard Flags|CF Instr|Security Cookie"'
Step 'members' '"minilink: $(Get-Members "minilink hello.obj /VERBOSE")"; "link: $(Get-Members "link /nologo hello.obj /OUT:ms.exe /VERBOSE:LIB /VERBOSE:REF /VERBOSE")"'
Step 'size'    'Get-ChildItem hello.exe, ms.exe | ForEach-Object { "$($_.Name) $($_.Length)" }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
