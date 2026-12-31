# 第1章の動作確認。tools/verify.ps1 から呼ばれる。
Step 'compile'      'cl /nologo /c main.cpp add.cpp'
Step 'link-fail'    'link /nologo main.obj' -Expect 1120
Step 'disasm-obj'   'dumpbin /nologo /disasm main.obj'
Step 'reloc-obj'    'dumpbin /nologo /relocations main.obj'
Step 'symbols-main' 'dumpbin /nologo /symbols main.obj'
Step 'symbols-add'  'dumpbin /nologo /symbols add.obj'
Step 'link-ok'      'link /nologo /out:app.exe /map:app.map main.obj add.obj'
Step 'run'          '.\app.exe' -Expect 42
Step 'map'          'Select-String app.map -Pattern "add@@|  main  | mainCRTStartup " | % Line'
Step 'disasm-exe'   'dumpbin /nologo /disasm /range:0x140001000,0x140001034 app.exe'
Step 'headers'      'dumpbin /nologo /headers app.exe | Select-String "entry point|image base" | % Line'
Step 'dependents'   'dumpbin /nologo /dependents app.exe'
Step 'duplicate'    'Copy-Item add.obj add2.obj; link /nologo main.obj add.obj add2.obj' -Expect 1169
