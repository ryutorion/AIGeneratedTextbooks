# 第16章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'     '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'   'cl /nologo /c /std:c++23 /O1 /Ob0 /GS- /Zl a.cpp b.cpp'
Step 'dump'      '(minilink --dump b.obj) -match "^sections|^ +\w+  \.|selection"'
Step 'relocs'    '(minilink --dump b.obj) -match "relocations of .* \.pdata|ADDR32NB"'
Step 'link'      'minilink a.obj b.obj /ENTRY:entry'
Step 'run'       '.\a.exe' -Expect 42
Step 'pdata'     '(dumpbin /nologo /rawdata:4 /section:.pdata a.exe) -match "^  0"'
Step 'link-exe'  'link /nologo a.obj b.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /FIXED /OUT:ms.exe; (dumpbin /nologo /pdata ms.exe) -match "^  000"'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
