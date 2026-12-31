# 第7章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
$crt = "${env:VCToolsInstallDir}lib\x64\libcmt.lib"
$compare5 = "$root\samples\ch05\compare.ps1"
$compare6 = "$root\samples\ch06\compare.ps1"

Step 'build' '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'

# 同じソースを、3通りの設定でコンパイルする
Step 'compile'     'cl /nologo /c /O1 numbers.cpp'
Step 'compile-big' 'cl /nologo /c /O1 /bigobj /Fobig.obj numbers.cpp'
Step 'compile-gl'  'cl /nologo /c /O1 /GL /Fogl.obj numbers.cpp'

Step 'hex-normal' '(Format-Hex numbers.obj -Count 0x20 | Out-String) -split "\r?\n" | Select-String "^0000" | % { $_.Line.Substring(0, 64) }'
Step 'hex-big'    '(Format-Hex big.obj -Count 0x40 | Out-String) -split "\r?\n" | Select-String "^0000" | % { $_.Line.Substring(0, 64) }'
Step 'hex-gl'     '(Format-Hex gl.obj -Count 0x20 | Out-String) -split "\r?\n" | Select-String "^0000" | % { $_.Line.Substring(0, 64) }'

Step 'dump-big' 'minilink --dump big.obj'
Step 'dump-gl'  'minilink --dump gl.obj' -Expect 1

# セクションが65,279個を超えるソース
Step 'many-fails'    '& { cl /nologo /c /Gy many_functions.cpp; if ($LASTEXITCODE) { cmd /c exit 2 } }' -Expect 2
Step 'many-compile'  'cl /nologo /c /Gy /bigobj many_functions.cpp'
Step 'many-dump'     '(minilink --dump many_functions.obj) -match "COFF object|^sections:|f79999@@"'

# 通常の形式のまま、4万個
Step 'forty-compile' 'cl /nologo /c /Gy /DFORTY /Foforty.obj many_functions.cpp'
Step 'forty-dump'    '(minilink --dump forty.obj) -match "COFF object|^sections:|f49999@@"'

# 種類の違うファイル
Step 'member'     '$member = (lib /nologo /list $crt) -like "*mbcat.obj"; lib /nologo "/extract:$member" /out:mbcat.obj $crt'
Step 'dump-zero'  '(minilink --dump mbcat.obj) -match "."'
Step 'dump-other' 'minilink --dump $crt "$root\build\Release\minilink.exe"' -Expect 1

# dumpbin との比較
Step 'compare-symbols'     'pwsh -NoProfile -File $compare5 big.obj'
Step 'compare-relocations' 'pwsh -NoProfile -File $compare6 big.obj'
Step 'compare-forty'       'pwsh -NoProfile -File $compare5 forty.obj'
Step 'compare-many'        'pwsh -NoProfile -File $compare5 many_functions.obj'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
