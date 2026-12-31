# 第5章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
Copy-Item "$root\samples\ch01\main.cpp" .
$build = "$root\build\obj"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c names.cpp main.cpp'

Step 'hex'      '(Format-Hex names.obj -Offset 0x64 -Count 0x10 | Out-String) -split "\r?\n" | Select-String "^0000" | % { $_.Line.Substring(0, 64) }'
Step 'dump'     'minilink --dump names.obj'
Step 'main'     'minilink --dump main.obj | Select-Object -Skip 10'

# dumpbin との比較。実際のプログラムから作ったオブジェクトも使う
Step 'compare-names'  'pwsh -NoProfile -File compare.ps1 names.obj'
Step 'compare-main'   'pwsh -NoProfile -File compare.ps1 main.obj'
Step 'compare-driver' 'pwsh -NoProfile -File compare.ps1 $build\minilink_core\Release\driver.obj'
Step 'compare-tests'  'pwsh -NoProfile -File compare.ps1 $build\minilink_tests\Release\object_file_test.obj'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
