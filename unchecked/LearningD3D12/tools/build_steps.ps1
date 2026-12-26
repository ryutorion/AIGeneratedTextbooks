# 章の各ステップと完成コードを、DebugとReleaseでビルドして実行する（対象と構成ごとに並列）。
# 使い方: pwsh tools/build_steps.ps1 -Chapter ch01
param([Parameter(Mandatory)][string]$Chapter)
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$root = Split-Path $PSScriptRoot
$msbuild = & "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -find 'MSBuild\**\Bin\amd64\MSBuild.exe' | Select-Object -First 1
$targets = @(Get-ChildItem "$root\book\src\$Chapter" -Directory -Filter 'step*' | Sort-Object Name) + @(Get-Item "$root\code\$Chapter")
$jobs = foreach ($target in $targets) { foreach ($configuration in 'Debug', 'Release') {
    [pscustomobject]@{ Name = $target.Name; Path = $target.FullName; Configuration = $configuration }
} }
$results = $jobs | ForEach-Object -ThrottleLimit 8 -Parallel {
    [Console]::OutputEncoding = [Text.Encoding]::UTF8
    $failed = 0
    $configuration = $_.Configuration
    # 共通設定を参照できるよう、code直下の一時フォルダーへ写してビルドする。
    $work = "$using:root\code\_verify_$($_.Name)_$configuration"
    if (Test-Path $work) { Remove-Item $work -Recurse -Force }
    New-Item -ItemType Directory $work | Out-Null
    Get-ChildItem $_.Path -Exclude bin, obj, .vs, *.user | Copy-Item -Destination $work -Recurse
    $log = & {
        "===== $($_.Name) $configuration"
        & $using:msbuild "$work\Renderer.slnx" -m:2 -restore "-p:Configuration=$configuration" -p:Platform=x64 -v:q -nologo
        if ($LASTEXITCODE -ne 0) { 'ビルド失敗'; return }
        # ウィンドウを開く章では、閉じるボタンと同じWM_CLOSEを送って終わらせる。
        $start = [Diagnostics.ProcessStartInfo]@{ FileName = "$work\bin\$configuration\Renderer.exe"
            RedirectStandardOutput = $true; StandardOutputEncoding = [Text.Encoding]::UTF8; UseShellExecute = $false }
        $app = [Diagnostics.Process]::Start($start)
        $text = $app.StandardOutput.ReadToEndAsync()
        $closed = $false
        $limit = [DateTime]::Now.AddSeconds(20)
        while (-not $app.WaitForExit(50) -and [DateTime]::Now -lt $limit) {
            $app.Refresh()
            if (-not $closed -and $app.MainWindowHandle -ne 0) { Start-Sleep 1; $closed = $app.CloseMainWindow() }
        }
        if (-not $app.HasExited) { $app.Kill(); $app.WaitForExit(); $text.Result; '20秒以内に終了しない'; return }
        $text.Result.TrimEnd()
        "終了コード $($app.ExitCode)$(if ($closed) { '（ウィンドウを閉じて終了）' })"
    }
    if (-not ($log | Where-Object { "$_" -match '^終了コード 0(（|$)' })) { $failed = 1 }
    Remove-Item $work -Recurse -Force
    [pscustomobject]@{ Name = $_.Name; Configuration = $configuration; Failed = $failed; Log = $log }
}
$results | Sort-Object Name, Configuration | ForEach-Object { $_.Log }
$total = ($results | Measure-Object Failed -Sum).Sum
"失敗 $total 件（対象 $(@($results).Count) 個）"
exit $total
