# 第6章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
Copy-Item "$root\samples\ch01\main.cpp" .
$build = "$root\build\obj"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /O1 /Gy- addend.cpp'
Step 'compile-others' 'cl /nologo /c main.cpp many.cpp'

Step 'disasm'    'dumpbin /nologo /disasm addend.obj'
Step 'dump'      '(minilink --dump addend.obj) -join "`n" -replace "(?s)^.*?(?=relocations of)" -split "`n"'
Step 'dump-main' '(minilink --dump main.obj) -join "`n" -replace "(?s)^.*?(?=relocations of)" -split "`n"'
# .data の中身。位置は --dump の表から読み取る
$row = (minilink --dump addend.obj) -match '^ +\d  \.data ' | Select-Object -First 1
$data = [Convert]::ToInt32(($row.Trim() -split ' +')[3], 16)
Step 'data'      '(Format-Hex addend.obj -Offset $data -Count 0x18 | Out-String) -split "\r?\n" | Select-String "^0000" | % { $_.Line.Substring(17, 47) }'

# 7万件の再配置を持つセクション
Step 'many-header' '(dumpbin /nologo /headers many.obj) -match "number of relocations|Extended" | Where-Object { $_ -notmatch "^ +0 " }'
Step 'many-first'  '(dumpbin /nologo /relocations many.obj) | Select-Object -Skip 6 -First 5'
Step 'many-dump'   '(minilink --dump many.obj) -match "relocations of"'

# dumpbin との比較
Step 'compare-addend' 'pwsh -NoProfile -File compare.ps1 addend.obj'
Step 'compare-many'   'pwsh -NoProfile -File compare.ps1 many.obj'
Step 'compare-driver' 'pwsh -NoProfile -File compare.ps1 $build\minilink_core\Release\driver.obj'
Step 'compare-tests'  'pwsh -NoProfile -File compare.ps1 $build\minilink_tests\Release\object_file_test.obj'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
