# 第39章の動作確認と計測。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
. "$root\tools\measure.ps1"

Step 'build'    '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'generate' 'minilink_benchmarks --generate gen 400'
Set-Location gen
Step 'link'     '& { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe; .\big.exe }' -Expect 42
Step 'generated' '& { Measure-Stages 5 { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe /TIME } }'
Step 'profile'  '& "$root\tools\profile.ps1" "@files.rsp /ENTRY:entry" -Top 8'
Set-Location ..
Step 'compile'  'cl /nologo /c /MT /EHsc /std:c++latest "$root\samples\ch30\println.cpp"'
Step 'println'  '& { Measure-Stages 5 { minilink println.obj /TIME } }'
Step 'run'      '.\println.exe'
Step 'broken'   '& { cl /nologo /c /O2 /Ob0 call.c; .\break.ps1 call.obj broken.obj; minilink broken.obj /ENTRY:entry /OUT:b.exe; "exit $LASTEXITCODE" }'
Step 'overwrite' 'minilink call.obj /ENTRY:entry /OUT:call.obj' -Expect 1

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
