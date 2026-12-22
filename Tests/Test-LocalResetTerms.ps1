#requires -Version 7.0
[CmdletBinding()]
param([string]$ServerRoot=(Join-Path $PSScriptRoot '../../TTBuild/runtime/server'))
$ErrorActionPreference = 'Stop'
# Verify the two live policies. The first occurrence within its INI section
# is the one read by GetPrivateProfileInt. This script never starts a GS.
function Read-ResetSettings([string]$File) {
    $section=''
    $values=@{}
    foreach ($row in [IO.File]::ReadAllLines($File,[Text.Encoding]::Latin1)) {
        $line=($row -split ';|//',2)[0].Trim()
        if ($line -match '^\[(.+)\]$') { $section=$Matches[1];continue }
        if ($line -match '^(\w+)\s*=\s*(-?\d+)$') {
            $name=$section+'.'+$Matches[1]
            if (!$values.ContainsKey($name)) { $values[$name]=[int]$Matches[2] }
        }
    }
    return $values
}
foreach ($master in @($false,$true)) {
    $file=if($master){'SCF_ResetMasters.ini'}else{'SCF_Reset.ini'}
    $standard=(Resolve-Path -LiteralPath (Join-Path $ServerRoot "GameServer/$file")).Path
    $castle=(Resolve-Path -LiteralPath (Join-Path $ServerRoot "GameServerCS/$file")).Path
    $digest=(Get-FileHash -LiteralPath $standard -Algorithm SHA256).Hash
    if ((Get-FileHash -LiteralPath $castle -Algorithm SHA256).Hash -ne $digest) {
        throw "$file differs between branches"
    }
    $expected=@{
        SCFIsReset=1; SCFResetSystem=0; SCFResetPoints=400; SCFResetIsZenAutoIncrement=0
        SCFResetClearInventory=0; SCFResetClearSkills=0; SCFResetClearStats=1
    }
    if ($master) {
        $expected.SCFResetZen=200000000
        $expected.SCFResetLevel=150
        $expected.SCFResetClearPreviousResets=0
    } else {
        $expected.SCFResetZen=20000000
        $expected.SCFResetLevel=400
        $expected.SCFResetClearQuests=0
        $expected.SCFResetClearEvolutions=0
    }
    $v=Read-ResetSettings $standard
    foreach ($key in $expected.Keys) {
        if ($v["Reset System.$key"] -ne $expected[$key]) {throw "Unexpected $file $key"}
    }
    if ($v['Reset Items.SCFResetIsNeedSpecialItem'] -ne 0) {throw "Unexpected required material in $file"}
    "PASS 1 and 19 $file / level $($expected.SCFResetLevel) / Zen $($expected.SCFResetZen) / 400 points / $digest"
}
