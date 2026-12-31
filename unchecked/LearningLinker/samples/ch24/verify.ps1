# 第24章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /GS- /Zl hook.cpp my_hook.cpp plain.cpp; cl /nologo /c /MD ret42.cpp; lib /nologo /OUT:my.lib my_hook.obj'
Step 'default' 'minilink hook.obj /ENTRY:entry /VERBOSE; .\hook.exe' -Expect 42
Step 'object'  'minilink hook.obj my_hook.obj /ENTRY:entry /OUT:mine.exe; .\mine.exe' -Expect 7
Step 'library' 'minilink hook.obj my.lib /ENTRY:entry /OUT:mine2.exe; .\mine2.exe' -Expect 7
Step 'link-default' 'link /nologo hook.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms.exe; .\ms.exe' -Expect 42
Step 'link-library' 'link /nologo hook.obj my.lib /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms2.exe; .\ms2.exe' -Expect 7
Step 'include' 'minilink plain.obj my.lib /INCLUDE:hook /ENTRY:entry /VERBOSE'
Step 'include-missing' 'minilink plain.obj my.lib /INCLUDE:nothing /ENTRY:entry' -Expect 1
Step 'crt'     'minilink ret42.obj' -Expect 1
Step 'crt-names' '(minilink ret42.obj /VERBOSE 2>$null) -match "^using"; $global:LASTEXITCODE = 0'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
