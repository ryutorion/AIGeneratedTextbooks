# 第10章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
Copy-Item "$root\samples\ch06\addend.cpp" .

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /Od /GS- /Zl globals.cpp'
Step 'link'    'minilink globals.obj /ENTRY:entry'
Step 'run'     '.\globals.exe' -Expect 42
Step 'sections' '(dumpbin /nologo /headers globals.exe) -match " name$|virtual address"'
Step 'disasm'  '(dumpbin /nologo /disasm globals.exe) -match "^  0" | Select-Object -Skip 9'

# 第9章の最後の例
Step 'addend-compile' 'cl /nologo /c /O1 /Gy- /GS- /Zl addend.cpp'
Step 'addend'         'minilink addend.obj "/ENTRY:?read_second@@YAHXZ"'
Step 'addend-run'     '.\addend.exe' -Expect 20

# 同じオブジェクトを link.exe でつないだときの、同じ命令
Step 'link-exe' 'link /nologo globals.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /FIXED /DYNAMICBASE:NO /OUT:ms.exe; (dumpbin /nologo /disasm ms.exe) -match "numbers|\[00000001400" '
Step 'link-run' '.\ms.exe' -Expect 42

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
