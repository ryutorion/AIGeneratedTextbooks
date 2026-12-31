# 第28章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /MD /EHsc tls.cpp; cl /nologo /c /MT /EHsc tls.cpp /Fomt.obj'
Step 'object'  '(minilink --dump tls.obj) -match "^ +3 +\.tls|_tls_index|SECREL" | Select-Object -First 4'
Step 'code'    '(dumpbin /nologo /disasm tls.obj) -match "gs:|_tls_index|SECREL" | Select-Object -First 3'
Step 'link'    'minilink tls.obj 2>$null; .\tls.exe'
Step 'static'  'minilink mt.obj 2>$null; .\mt.exe'
Step 'directory' '(dumpbin /nologo /tls tls.exe) -match "Raw Data|TLS|Characteristics|align|Zero"'
Step 'map-ms'  'link /nologo tls.obj /OUT:ms.exe; .\ms.exe; (dumpbin /nologo /tls ms.exe) -match "Characteristics|align"; (dumpbin /nologo /headers ms.exe) -match "^ +\S+ name"'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
