# 第15章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'     '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'   'cl /nologo /c /std:c++23 /O1 /Ob0 /GS- /Zl a.cpp b.cpp'
Step 'symbols'   '(minilink --dump a.obj) -match "text|clamp|area|call_count|selection"'
Step 'link'      'minilink a.obj b.obj /ENTRY:entry'
Step 'run'       '.\a.exe' -Expect 42
Step 'sections'  '(dumpbin /nologo /headers a.exe) -match "^ +\.| virtual size"'

# 選択方法を変えて、__declspec(selectany) と普通の定義を比べる
[IO.File]::WriteAllText("$PWD\any.cpp", "extern `"C`" __declspec(selectany) int shared = 1;`n")
[IO.File]::WriteAllText("$PWD\plain.cpp", "extern `"C`" int shared = 2;`n")
Step 'any-compile' 'cl /nologo /c /Zl any.cpp plain.cpp; (minilink --dump any.obj) -match "selection"'
Step 'any-plain'   'minilink a.obj b.obj any.obj plain.obj /ENTRY:entry' -Expect 1
Step 'any-link'    'link /nologo a.obj b.obj any.obj plain.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms.exe' -Expect 1169

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
