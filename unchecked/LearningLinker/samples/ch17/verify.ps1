# 第17章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /GS- /Zl startup.cpp main.cpp start.cpp'
Step 'startup-first' 'minilink startup.obj main.obj start.obj /ENTRY:entry; .\startup.exe' -Expect 42
Step 'main-first'    'minilink main.obj startup.obj start.obj /ENTRY:entry; .\main.exe' -Expect 42
Step 'start-first'   'minilink start.obj main.obj startup.obj /ENTRY:entry; .\start.exe' -Expect 42
Step 'crt'     '(dumpbin /nologo /rawdata:8 /section:.CRT startup.exe) -match "^  0"'
Step 'link-exe' 'link /nologo main.obj startup.obj start.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms.exe /MAP; .\ms.exe' -Expect 42
Step 'map'      '(Get-Content ms.map) -match "CRT\$"'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
