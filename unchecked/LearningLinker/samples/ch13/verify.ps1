# 第13章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'     '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'   'cl /nologo /c /Od /GS- /Zl main.cpp one.cpp two.cpp'
Step 'link'      'minilink main.obj one.obj two.obj /ENTRY:entry' -Expect 1
Step 'link-exe'  'link /nologo main.obj one.obj two.obj /ENTRY:entry /SUBSYSTEM:CONSOLE' -Expect 1120
Step 'lld'       '& "${env:VCINSTALLDIR}Tools\Llvm\x64\bin\lld-link.exe" main.obj one.obj two.obj /entry:entry /subsystem:console' -Expect 1

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
