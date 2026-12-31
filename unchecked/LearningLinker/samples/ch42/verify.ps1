# 第42章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;${env:VCINSTALLDIR}Tools\Llvm\x64\bin;$env:PATH"
$env:_NT_SYMBOL_PATH = "$PWD"  # シンボルサーバーに問い合わせない

Step 'build'    '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'  'cl /nologo /c /Z7 /Od /MT /EHsc /std:c++latest stack.cpp'
Step 'link'     'minilink stack.obj /DEBUG'
Step 'run'      '.\stack.exe'
Step 'guid'     '& { dumpbin /nologo /headers stack.exe | Select-String "RSDS|time date stamp"; llvm-pdbutil dump -summary stack.pdb | Select-String "GUID|Age" }'
Step 'streams'  'llvm-pdbutil dump -streams stack.pdb'
Step 'publics'  '& { llvm-pdbutil dump -publics stack.pdb | Select-String "\[size.*(inner@@|show@@|``main``)" -Context 0,1 }'
Step 'ms'       '& { link /nologo /DEBUG stack.obj /OUT:ms.exe; .\ms.exe; Get-Item stack.pdb, ms.pdb | ForEach-Object { "{0,-10}{1,9} bytes" -f $_.Name, $_.Length } }'
Step 'old'      '& { Copy-Item stack.pdb keep.pdb; minilink stack.obj /DEBUG /OPT:REF; Copy-Item keep.pdb stack.pdb; .\stack.exe }'
Step 'generate' '& { minilink_benchmarks --generate gen 400; Set-Location gen; minilink "@files.rsp" /ENTRY:entry /OUT:big.exe /DEBUG /TIME; Get-Item big.pdb | ForEach-Object Length; llvm-pdbutil dump -summary big.pdb | Select-String "blocks|streams"; Set-Location .. }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
