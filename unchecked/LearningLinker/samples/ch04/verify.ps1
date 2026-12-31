# 第4章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
Copy-Item "$root\samples\ch01\*.cpp" .

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c main.cpp add.cpp'

# main.obj の先頭100バイトだけを残したファイルを作る
[IO.File]::WriteAllBytes("$PWD\cut.obj", [IO.File]::ReadAllBytes("$PWD\main.obj")[0..99])

# 検査しない読み方。1回目はそのまま、2回目はAddressSanitizer付き
Step 'naive-build' 'cl /nologo /std:c++23 /EHsc /MT naive.cpp'
Step 'naive-run'   '.\naive.exe cut.obj'
Step 'asan-build'  'cl /nologo /std:c++23 /EHsc /MT /Zi /fsanitize=address /Fe:naive_asan.exe naive.cpp'
Step 'asan-run'    '(.\naive_asan.exe cut.obj 2>&1) | Select-String "ERROR: Addr|READ of|naive.cpp|is located" | % { $_.Line -replace "0x[0-9a-f]{8,}", "0x..." -replace "==\d+==" }' -Expect 1

Step 'hex'      '(Format-Hex main.obj -Count 0x94 | Out-String) -split "\r?\n" | Select-String "^0000" | % { $_.Line.Substring(0, 64) }'
Step 'dump'     'minilink --dump main.obj'
Step 'dumpbin'  'dumpbin /nologo /headers main.obj | Select-Object -Skip 46 -First 17'
Step 'dump-cut' 'minilink --dump cut.obj' -Expect 1
Step 'tests'    '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
