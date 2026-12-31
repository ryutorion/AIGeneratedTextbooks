# 第8章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile-default' 'cl /nologo /c /O1 /Foplain.obj ret42.cpp'
Step 'directives'      '(dumpbin /nologo /directives plain.obj) -match "DEFAULTLIB"'
Step 'compile'         'cl /nologo /c /O1 /GS- /Zl ret42.cpp'
Step 'disasm'          '(dumpbin /nologo /disasm ret42.obj) -match "^  0|^entry"'

# オブジェクトの名前を変えただけでは実行できない
Copy-Item ret42.obj renamed.exe
Step 'run-object' 'pwsh -NoProfile -Command "try { ./renamed.exe } catch { `$_.Exception.GetBaseException().Message }"'

Step 'link'    'minilink ret42.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /OUT:ret42.exe'
Step 'run'     '.\ret42.exe' -Expect 42
Step 'size'    '(Get-Item ret42.exe).Length'
Step 'hex'     '(Format-Hex ret42.exe | Out-String) -split "\r?\n" | Select-String "^0000" | % { $_.Line.Substring(8, 56) } | ? { $_ -notmatch "^\w+( 00)+$" }'
Step 'headers' 'dumpbin /nologo /headers ret42.exe'
Step 'exe-disasm' '(dumpbin /nologo /disasm ret42.exe) -match "^  0"'
Step 'link-exe'   'link /nologo ret42.obj /ENTRY:entry /SUBSYSTEM:CONSOLE /FIXED /DYNAMICBASE:NO /OUT:ms.exe; (Get-Item ms.exe).Length; (dumpbin /nologo /headers ms.exe) -match " name$|coffgrp"'

# 同じ入力からは、同じ出力ができる
Step 'again'   'minilink ret42.obj /ENTRY:entry /OUT:again.exe; (Get-FileHash ret42.exe).Hash -eq (Get-FileHash again.exe).Hash'

Step 'no-entry'     'minilink ret42.obj' -Expect 1
Step 'link-noentry' 'link /nologo ret42.obj /OUT:n.exe' -Expect 1561

# ヘッダーを1か所だけ壊して実行する
Step 'patch-signature' 'pwsh -NoProfile -Command "./patch.ps1 ret42.exe signature=QE 0x40 0x51"'
Step 'patch-machine'   'pwsh -NoProfile -Command "./patch.ps1 ret42.exe machine=ARM64 0x44 0x64,0xAA"'
Step 'patch-size'      'pwsh -NoProfile -Command "./patch.ps1 ret42.exe SizeOfImage=1000 0x90 0,0x10"'
Step 'patch-rva'       'pwsh -NoProfile -Command "./patch.ps1 ret42.exe section.RVA=1800 0x154 0,0x18"'
Step 'patch-execute'   'pwsh -NoProfile -Command "./patch.ps1 ret42.exe non-executable.text 0x16C 0x20,0,0,0x40"'
Step 'patch-entry'     'pwsh -NoProfile -Command "./patch.ps1 ret42.exe entry=1005 0x68 5"'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
