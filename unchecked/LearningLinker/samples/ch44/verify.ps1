# 第44章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O2 /Zl /GS- /Gy- seed_lib.c'
Step 'broken'  '& { .\make_broken.ps1 seed_lib.obj broken.obj; minilink broken.obj /ENTRY:entry }' -Expect 1
Step 'empty'   '& { cl /nologo /c /O2 /Zl /GS- empty.c; minilink empty.obj /ENTRY:entry; .\empty.exe }' -Expect 42
Step 'no-contents' '& { cl /nologo /c /O2 /Zl /GS- no_contents.c; minilink no_contents.obj /ENTRY:entry }' -Expect 1
Step 'bomb'    '& { cl /nologo /c /O2 /Zl /GS- bomb.c; minilink bomb.obj /ENTRY:entry; Get-Item bomb.obj, bomb.exe | ForEach-Object { "{0,-10}{1,6} bytes" -f $_.Name, $_.Length } }'
Step 'fuzz'    '& { $log = & "$root\tools\fuzz.ps1" -Seconds 20 -Jobs 4 *>&1; $code = $LASTEXITCODE; $found = @(Get-ChildItem "$root\build\fuzz" -Include crash-*, oom-*, timeout-* -Recurse).Count; "exit $code, found $found" }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
