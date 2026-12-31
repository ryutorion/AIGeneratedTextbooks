# 第33章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /MD math.cpp; cl /nologo /c /MD app.cpp'
Step 'dll'     'minilink math.obj /DLL; Get-ChildItem math.* | ForEach-Object Name'
Step 'app'     'minilink app.obj math.lib; .\app.exe'
Step 'library' '& { (dumpbin /nologo /linkermember:2 math.lib) -match "^ +\d+ \S+$|symbols|offsets"; (dumpbin /nologo /headers math.lib) -match "DLL name|Symbol name|Type  |Name type|Hint" }'
Step 'ms-app'  '& { link /nologo app.obj math.lib /OUT:ms_app.exe; .\ms_app.exe }'
Step 'ms-lib'  '& { mkdir ms -Force | Out-Null; link /nologo math.obj /DLL /OUT:ms\math.dll; minilink app.obj ms\math.lib /OUT:app2.exe; .\app2.exe }'
Step 'compare' '& { $names = { param($p) @((dumpbin /nologo /linkermember:2 $p) -match "^ +\d+ [^.\s]\S*$" -notmatch " mode$" | ForEach-Object { ($_.Trim() -split " ")[1] }) -join " " }; (& $names math.lib) -ceq (& $names ms\math.lib) }'
Step 'ordinal' '& { minilink math.obj /DLL /OUT:ord.dll "/EXPORT:add,@100,NONAME"; minilink app.obj ord.lib /OUT:ord.exe; .\ord.exe; (dumpbin /nologo /imports:ord.dll ord.exe) -match "Ordinal|answer" }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
