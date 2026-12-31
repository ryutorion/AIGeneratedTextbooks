# 第12章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /Od /GS- /Zl main.cpp add.cpp'
Step 'link'    'minilink main.obj add.obj /ENTRY:entry'
Step 'run'     '.\main.exe' -Expect 42
Step 'disasm'  '(dumpbin /nologo /disasm main.exe) -match "call|ret|\[0000"'
Step 'swapped' 'minilink add.obj main.obj /ENTRY:entry /OUT:swapped.exe; .\swapped.exe' -Expect 42
Step 'same'    'minilink main.obj add.obj /ENTRY:entry /OUT:again.exe; (Get-FileHash main.exe).Hash -eq (Get-FileHash again.exe).Hash; (Get-FileHash main.exe).Hash -eq (Get-FileHash swapped.exe).Hash'
Step 'missing' 'minilink main.obj /ENTRY:entry' -Expect 1

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
