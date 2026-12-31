# 第18章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /GS- /Zl a.c b.cpp c.c use_absolute.cpp'
Step 'symbols' '(minilink --dump a.obj b.obj c.obj) -match "obj:|  external  t"'
Step 'link'    'minilink a.obj b.obj c.obj /ENTRY:entry; .\a.exe' -Expect 42
Step 'bss'     '(dumpbin /nologo /headers a.exe) -match "bss name" -and ((dumpbin /nologo /headers a.exe) -join "`n") -match "(?s)\.bss name\s+(\w+) virtual size" | Out-Null; ".bss size: $($Matches[1])"'

Step 'assemble' 'ml64 /nologo /c absolute.asm'
Step 'absolute' 'minilink use_absolute.obj absolute.obj /ENTRY:entry; .\use_absolute.exe' -Expect 42

# 仮定義と普通の定義、C++同士の場合
[IO.File]::WriteAllText("$PWD\real.c", "int total = 0;`nint table[10] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 7};`n")
Step 'real-compile' 'cl /nologo /c /O1 /GS- /Zl real.c'
Step 'real'         'minilink a.obj b.obj real.obj /ENTRY:entry /OUT:real.exe; .\real.exe' -Expect 49
Step 'gw'           'cl /nologo /c /Gw /O1 /GS- /Zl /Foa_gw.obj a.c; (minilink --dump a_gw.obj) -match "  external  t"'
Step 'link-exe'     'link /nologo a.obj b.obj c.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ms.exe /MAP; .\ms.exe; $code = $LASTEXITCODE; (Get-Content ms.map) -match " (total|table) "; cmd /c exit $code' -Expect 42

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
