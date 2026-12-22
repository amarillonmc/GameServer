#requires -Version 7.0
[CmdletBinding()]
param([string]$Path=(Join-Path $PSScriptRoot '../ServerConfigs/SCFData/SCF_Quest.txt'))
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../Season5Targets.ps1')
function Assert-TargetTest($ok,[string]$message) {
    if (!$ok) { throw $message }
}
$enc=[Text.Encoding]::Latin1
$bytes=[IO.File]::ReadAllBytes((Resolve-Path -LiteralPath $Path))
$actual=Get-Season5TargetRepair $bytes
$fixed=$enc.GetString($actual.Bytes)
$source=$enc.GetString($bytes)
Assert-TargetTest ($actual.Changes.Length -in 0,9) 'Unexpected partially repaired table'
$next=Get-Season5TargetRepair $actual.Bytes
Assert-TargetTest ($next.Changes.Length -eq 0 -and $enc.GetString($next.Bytes) -ceq $fixed) 'Repair is not idempotent'
# Independently reverse exactly the authorized monster columns to construct an old table.
$old=$fixed
foreach ($pair in @(@('(?:18|20|25|27|31|33)','15','16','428'),@('47','20','482','483'),@('55','20','514','507'),@('55','20','519','506'))) {
    $branch,$quest,$new,$prior=$pair
    $old=[regex]::Replace($old,"(?m)^([ \t]*$branch[ \t]+$quest[ \t]+1[ \t]+)$new(?=[ \t])",'${1}'+$prior)
}
if ($actual.Changes.Length -eq 9) { Assert-TargetTest ($old -ceq $source) 'Unexpected changes outside monster IDs' }
$extra="// 55 20 1 507 $([char]201)$([char]216)" + [char]13 + [char]10
foreach ($nl in @([string][char]10,([string][char]13+[char]10))) {
    $inputText=($extra+$old) -replace '\r?\n',$nl
    $expected=($extra+$fixed) -replace '\r?\n',$nl
    $probe=Get-Season5TargetRepair ($enc.GetBytes($inputText))
    Assert-TargetTest ($probe.Changes.Length -eq 9 -and $enc.GetString($probe.Bytes) -ceq $expected) 'Bytes outside 9 target IDs differ'
}
$one=[regex]::Match($old,'(?m)^[ \t]*55\s+20\s+1\s+507[ \t].*$').Value
Assert-TargetTest ($one.Length -gt 0) 'Missing Sunday row'
foreach ($bad in @($old.Replace($one,''), $old.Replace($one,$one+[char]10+$one), $old.Replace($one,$one.Replace('507','500')))) {
    $rejected=$false
    try { $null=Get-Season5TargetRepair ($enc.GetBytes($bad)) } catch { $rejected=$_.Exception.Message -match 'Expected 9|Duplicate quest' }
    Assert-TargetTest $rejected 'Missing or duplicate objective was accepted'
}
"Season 5 objectives verified. Changes needed: $($actual.Changes.Count). CRLF, LF, comments, byte preservation, duplicate and missing rows passed."
$actual.Changes | Format-Table
