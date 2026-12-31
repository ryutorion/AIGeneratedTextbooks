# 第11章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'    '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'  'cl /nologo /c /Od /GS- /Zl pointers.cpp'
Step 'link'     'minilink pointers.obj /ENTRY:entry'
Step 'run'      '.\pointers.exe' -Expect 42
Step 'sections' '(dumpbin /nologo /headers pointers.exe) -match " name$|virtual address"'
Step 'data'     '(dumpbin /nologo /rawdata:8 /section:.data pointers.exe) -match "^  0"'
Step 'pdata'    '(dumpbin /nologo /rawdata:4 /section:.pdata pointers.exe) -match "^  0"'

Step 'asm'         'ml64 /nologo /c sections.asm addr32.asm'
Step 'secrel-dump' '(minilink --dump sections.obj) -match "SECREL|REL32"'
Step 'secrel'      'minilink sections.obj /ENTRY:entry'
Step 'secrel-run'  '.\sections.exe' -Expect 8
Step 'addr32'      'minilink addr32.obj /ENTRY:entry' -Expect 1
Step 'addr32-link' 'link /nologo addr32.obj /ENTRY:entry /SUBSYSTEM:CONSOLE' -Expect 1165

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
