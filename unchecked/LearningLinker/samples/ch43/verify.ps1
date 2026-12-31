# 第43章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;${env:VCINSTALLDIR}Tools\Llvm\x64\bin;${env:ProgramFiles(x86)}\Windows Kits\10\Debuggers\x64;$env:PATH"
$env:_NT_SYMBOL_PATH = "$PWD"  # シンボルサーバーに問い合わせない

Step 'build'    '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile'  'cl /nologo /c /Z7 /Od /MT /EHsc /std:c++latest stack.cpp'
Step 'link'     'minilink stack.obj /DEBUG'
Step 'run'      '.\stack.exe'
Step 'lines'    '& { llvm-pdbutil dump -l -modi=0 stack.pdb | Select-Object -Skip 2 -First 12 }'
Step 'symbols'  '& { llvm-pdbutil dump -symbols -modi=0 stack.pdb | Select-Object -Skip 2 -First 16 }'
Step 'cdb'      '& { cdb -z stack.exe -c "x stack!show; lsa stack!show; q" | Select-String "\(void\)|^>? *\d+:" }'
Step 'repeat'   '& { $before = (Get-FileHash stack.pdb).Hash; minilink stack.obj /DEBUG; $before -eq (Get-FileHash stack.pdb).Hash }'
Step 'opt'      '& { minilink stack.obj /DEBUG /OPT:REF,ICF /OUT:opt.exe; .\opt.exe }'
Step 'ms'       '& { link /nologo /DEBUG stack.obj /OUT:ms.exe; .\ms.exe; Get-Item stack.pdb, ms.pdb | ForEach-Object { "{0,-10}{1,9} bytes" -f $_.Name, $_.Length } }'
Step 'time'     'minilink stack.obj /DEBUG /TIME'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
