# 第41章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'    '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'  'cl /nologo /c /Z7 /O2 /Ob0 /MT crash.cpp'
Step 'link'     'minilink crash.obj /DEBUG /OUT:crash.exe'
Step 'run'      '.\crash.exe 1 2' -Expect 0
Step 'headers'  '& { dumpbin /nologo /headers crash.exe | Select-String "Debug Directory|Time Type|RSDS" }'
Step 'ms'       '& { link /nologo /DEBUG crash.obj /OUT:ms.exe; dumpbin /nologo /headers ms.exe | Select-String "RSDS" }'
Step 'repeat'   '& { foreach ($i in 1..2) { minilink crash.obj /DEBUG /OUT:crash.exe; link /nologo /DEBUG crash.obj /OUT:ms.exe; Remove-Item ms.pdb; foreach ($f in "crash.exe", "ms.exe") { "{0,-10}{1}" -f $f, [regex]::Match((dumpbin /nologo /headers $f), "RSDS, \{[^}]+\}").Value } } }'
Step 'size'     '& { minilink crash.obj /OUT:none.exe; minilink crash.obj /DEBUG /OPT:REF,ICF /OUT:opt.exe; Get-Item none.exe, crash.exe, opt.exe | ForEach-Object { "{0,-10}{1,8} bytes" -f $_.Name, $_.Length } }'
Step 'pdb'      '& { Test-Path crash.pdb }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
