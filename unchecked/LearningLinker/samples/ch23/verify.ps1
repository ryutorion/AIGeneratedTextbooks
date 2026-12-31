# 第23章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'      '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'    'cl /nologo /c /MD ret42.cpp'
Step 'directives' '(dumpbin /nologo /directives ret42.obj) -match "^ +/"'
Step 'link'       'minilink ret42.obj' -Expect 1
Step 'verbose'    '$v = minilink ret42.obj /VERBOSE 2>$null; $global:LASTEXITCODE = 0; $v | Select-Object -First 16; "..."; "default libraries: $(@($v -match "^default library").Count), members: $(@($v -match "^loaded").Count)"'
Step 'nodefaultlib' 'minilink ret42.obj /NODEFAULTLIB' -Expect 1
Step 'wrong-folder' '& { $env:LIB = ""; minilink ret42.obj }' -Expect 1

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
