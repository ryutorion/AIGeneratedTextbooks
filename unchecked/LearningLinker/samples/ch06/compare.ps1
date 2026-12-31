# minilink --dump と dumpbin /relocations を比べる。位置、タイプ、加数、シンボル番号がすべて同じなら0を返す。
param([Parameter(Mandatory)][string]$Path)

$types = 'ADDR64|ADDR32NB|ADDR32|REL32(?:_[1-5])?|SECTION|SECREL'
$expected = dumpbin /nologo /relocations $Path | ForEach-Object {
    if ($_ -match "^ ([0-9A-F]{8})  ($types) +([0-9A-F]+(?: [0-9A-F]{8})?) +([0-9A-F]+) ") {
        $bits = switch ($Matches[2]) { 'ADDR64' { 64 } 'SECTION' { 16 } default { 32 } }
        $value = [Convert]::ToInt64($Matches[3].Replace(' ', ''), 16)
        if ($bits -lt 64 -and $value -ge [Math]::Pow(2, $bits - 1)) { $value -= [long][Math]::Pow(2, $bits) }
        '{0} {1} {2} {3}' -f $Matches[1], $Matches[2], $value, $Matches[4]
    }
}
$actual = minilink --dump $Path | ForEach-Object {
    if ($_ -match "^ +([0-9A-F]{8})  ($types) +(-?)([0-9A-F]+)  #([0-9A-F]+) ") {
        $value = [Convert]::ToInt64($Matches[4], 16)
        if ($Matches[3]) { $value = -$value }
        '{0} {1} {2} {3}' -f $Matches[1], $Matches[2], $value, $Matches[5]
    }
}
$same = [Linq.Enumerable]::SequenceEqual([string[]]@($expected), [string[]]@($actual))
"$(Split-Path $Path -Leaf): dumpbin $(@($expected).Count) relocations, minilink $(@($actual).Count) relocations, $($same ? 'identical' : 'DIFFERENT')"
if (-not $expected) { exit 1 }
exit (-not $same)
