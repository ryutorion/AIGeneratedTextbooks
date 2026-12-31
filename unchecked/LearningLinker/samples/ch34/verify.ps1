# 第34章の動作確認。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"

Step 'build'   '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'compile' 'cl /nologo /c /MD app.cpp; rc /nologo app.rc; cvtres /nologo /machine:x64 /out:res.obj app.res'
Step 'link'    '& { minilink app.obj res.obj user32.lib; .\app.exe }'
Step 'version' '(Get-Item app.exe).VersionInfo | Format-List FileDescription, FileVersion | Out-String -Stream | Where-Object { $_ }'
Step 'sections' '(dumpbin /nologo /relocations res.obj) | Select-Object -Skip 4'
Step 'directory' '& { (dumpbin /nologo /headers app.exe) -match "Resource Dir"; (dumpbin /nologo /headers app.exe) -match "rsrc name" -join ""; (dumpbin /nologo /section:.rsrc app.exe) -match "Read|Write|Initialized" }'
Step 'tree'    '(dumpbin /nologo /section:.rsrc /rawdata app.exe) -match "^  00" | Select-Object -First 5'
Step 'extract' '& { mt -nologo "-inputresource:app.exe;#1" -out:out.manifest; (Get-Content out.manifest) -match "supportedOS" }'
Step 'dll'     '& { minilink res.obj /DLL /NOENTRY /OUT:res.dll; (Get-Item res.dll).VersionInfo.FileDescription; (Get-Item res.dll).Length }'
Step 'twice'   'cvtres /nologo /machine:x64 /out:res2.obj app.res; minilink app.obj res.obj res2.obj user32.lib' -Expect 1

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
