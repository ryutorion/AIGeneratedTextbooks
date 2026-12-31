# 第38章の動作確認と計測。tools/verify.ps1 から呼ばれる。
$env:PATH = "$root\build\Release;$env:PATH"
. "$root\tools\measure.ps1"

Step 'build'    '& "$root\tools\build.ps1" -Configuration Release -NoTest | Select-String "warning|error"'
Step 'environment' '& { (Get-CimInstance Win32_Processor).Name.Trim(); "{0:f0} GB memory" -f ((Get-CimInstance Win32_ComputerSystem).TotalPhysicalMemory / 1GB); (Get-CimInstance Win32_OperatingSystem).Caption + " " + [Environment]::OSVersion.Version; ((cl 2>&1) -match "Version")[0].ToString() }'
Step 'generate' '& { minilink_benchmarks --generate gen 400; $f = Get-ChildItem gen\*.obj; "{0} files, {1:n0} bytes" -f $f.Count, ($f | Measure-Object Length -Sum).Sum }'
Step 'same'     '& { minilink_benchmarks --generate again 3; (Get-FileHash again\g0002.obj).Hash.Substring(0, 16); minilink_benchmarks --generate again 3; (Get-FileHash again\g0002.obj).Hash.Substring(0, 16) }'
Set-Location gen
Step 'link'     '& { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe; .\big.exe }' -Expect 42
Step 'time'     '& { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe /TIME }'
Step 'baseline' '& { Measure-Stages 5 { minilink "@files.rsp" /ENTRY:entry /OUT:big.exe /TIME } }'
Step 'profile'  '& "$root\tools\profile.ps1" "@files.rsp /ENTRY:entry" -Top 12'
Set-Location ..
Step 'real'     '& { Copy-Item "$root\samples\ch30\println.cpp" .; cl /nologo /c /EHsc /std:c++latest /MT println.cpp | Out-Null; Measure-Stages 5 { minilink println.obj /TIME } }'
Step 'benchmark' '& { minilink_benchmarks --benchmark_filter="Parse|Link" --benchmark_repetitions=3 --benchmark_report_aggregates_only=true 2>$null }'

Step 'tests' '& "$root\build\Release\minilink_tests.exe" --gtest_brief=1'
