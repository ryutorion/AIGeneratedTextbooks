# 第40章の動作確認と計測。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;${env:VCINSTALLDIR}Tools\Llvm\x64\bin;$env:PATH"
. "$root\tools\measure.ps1"

# リンクを何回か繰り返し、違うファイルが何種類できたかを数える。
function Get-Kinds([int]$Count, [string]$Output, [scriptblock]$Command) {
    $hashes = foreach ($i in 1..$Count) { & $Command $i | Out-Null; (Get-FileHash $Output).Hash }
    '{0} links, {1} different file(s)' -f $Count, @($hashes | Sort-Object -Unique).Count
}

Step 'build'    '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'generate' 'minilink_benchmarks --generate gen 400'
Step 'naive'    'cl /nologo /O2 /MT /EHsc /std:c++latest /utf-8 /I "$root\src" naive.cpp "$root\build\Release\minilink_core.lib"'
Set-Location gen
Step 'naive-runs' '& { Get-Kinds 5 naive.exe { ..\naive.exe "@files.rsp" /ENTRY:entry /OUT:naive.exe }; .\naive.exe }' -Expect 42
Step 'runs'     '& { Get-Kinds 10 big.exe { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe }; .\big.exe }' -Expect 42
Step 'threads'  '& { Get-Kinds 32 big.exe { param($n) minilink "@files.rsp" /ENTRY:entry /OUT:big.exe "/THREADS:$n" } }'
Step 'sweep'    '& { foreach ($n in 1, 2, 4, 8, 12, 16, 24) { Measure-Process 9 "/THREADS:$n" { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe "/THREADS:$n" } } }'
Step 'one'      '& { Measure-Stages 5 { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe /TIME /THREADS:1 } }'
Step 'eight'    '& { Measure-Stages 5 { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe /TIME /THREADS:8 } }'
$same = '/ENTRY:entry', '/SUBSYSTEM:CONSOLE', '/OPT:REF', '/OPT:ICF', '/NOLOGO'
Step 'versions' '& { (link 2>&1)[0].ToString(); lld-link --version }'
Step 'compare'  '& { Measure-Process 9 minilink { minilink "@files.rsp" $same /OUT:mini.exe }; Measure-Process 9 lld-link { lld-link "@files.rsp" $same /OUT:lld.exe }; Measure-Process 9 link { link "@files.rsp" $same /INCREMENTAL:NO /OUT:ms.exe }; Get-Item mini.exe, lld.exe, ms.exe | ForEach-Object { "{0,-10}{1,10} bytes" -f $_.Name, $_.Length } }'
Step 'sizes'    '& { foreach ($f in "mini.exe", "ms.exe") { $f; dumpbin /nologo /summary $f | Select-String "pdata|data|text|reloc" } }'
Step 'compare-one' '& { Measure-Process 9 minilink { minilink "@files.rsp" $same /OUT:mini.exe /THREADS:1 }; Measure-Process 9 lld-link { lld-link "@files.rsp" $same /OUT:lld.exe /THREADS:1 } }'
Set-Location ..
Step 'compile'  'cl /nologo /c /MT /EHsc /std:c++latest "$root\samples\ch30\println.cpp"'
$real = 'println.obj', '/OPT:REF', '/OPT:ICF', '/NOLOGO', '/SUBSYSTEM:CONSOLE'
Step 'compare-println' '& { Measure-Process 9 minilink { minilink $real /OUT:mini.exe }; Measure-Process 9 lld-link { lld-link $real /OUT:lld.exe }; Measure-Process 9 link { link $real /INCREMENTAL:NO /OUT:ms.exe }; .\mini.exe; .\lld.exe; .\ms.exe }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
