# 第20章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /GS- /Zl main.cpp both.cpp a.cpp b.cpp c1.cpp c2.cpp cd.cpp'
Step 'lib'     'lib /nologo /OUT:L1.lib a.obj c1.obj; lib /nologo /OUT:L2.lib b.obj c2.obj; lib /nologo /OUT:L3.lib cd.obj'
Step 'link'    'minilink main.obj L1.lib L2.lib /ENTRY:entry /VERBOSE'
Step 'run'     '.\main.exe' -Expect 7
Step 'swapped' 'minilink main.obj L2.lib L1.lib /ENTRY:entry /OUT:swapped.exe; .\swapped.exe' -Expect 7
Step 'before-object' 'minilink L1.lib L2.lib main.obj /ENTRY:entry /OUT:front.exe; .\front.exe' -Expect 7

# link.exe が選ぶメンバー
Step 'link-exe' '(link /nologo main.obj L1.lib L2.lib /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms.exe /VERBOSE) -match "Searching|Found .*Z|Loaded|Referenced"; .\ms.exe' -Expect 7
Step 'link-swapped' 'link /nologo main.obj L2.lib L1.lib /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms2.exe; .\ms2.exe' -Expect 7

# ライブラリのメンバー同士で、定義が重なる場合
Step 'overlap'      'minilink both.obj L1.lib L3.lib /ENTRY:entry' -Expect 1
Step 'overlap-link' 'link /nologo both.obj L1.lib L3.lib /ENTRY:entry /SUBSYSTEM:CONSOLE' -Expect 1169
Step 'overlap-swap' 'minilink both.obj L3.lib L1.lib /ENTRY:entry; .\both.exe' -Expect 3000

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
