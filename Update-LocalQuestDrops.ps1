[CmdletBinding()]
param([switch]$Apply)

# Migrate just the stock S6 certificate rows for the installed GS builds.
# Leave rates, item counts, rewards, class flags, encoding and line endings intact.
$ErrorActionPreference='Stop'
$root=(Resolve-Path -LiteralPath (Join-Path $PSScriptRoot '../TTBuild/runtime')).Path
$file=(Resolve-Path -LiteralPath (Join-Path $root 'server/data/lang/kor/Quest(Kor).txt')).Path
foreach($role in 'GameServer','GameServerCS'){
    $dir=Join-Path $root "server/$role"
    $conf=Get-Content -LiteralPath (Join-Path $dir 'SCF_Connect.ini')
    $entry=@($conf | Select-String '^\s*Data03\s*=\s*([^;]+)')
    if($entry.Count -ne 1){throw "Missing or ambiguous quest table in $role"}
    $name=$entry[0].Matches[0].Groups[1].Value.Trim()
    if((Resolve-Path -LiteralPath (Join-Path $dir $name)).Path -ne $file){throw "Unexpected quest table for $role"}
}
$bytes=[IO.File]::ReadAllBytes($file)
$codepage=[Text.Encoding]::Latin1
$text=$codepage.GetString($bytes)
$sha=[Convert]::ToHexString([Security.Cryptography.SHA256]::HashData($bytes))
. (Join-Path $PSScriptRoot 'QuestDropTable.ps1')
$update=Get-QuestDropUpdate -Text $text
$after=$update.Text
$result=[ordered]@{Fields=$update.Fields;Before=$sha;Applied=$false;Backup=$null}
if($Apply -and $update.Fields){
    $active=[Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpConnections() |
        Where-Object { $_.LocalEndPoint.Port -in 55901,55909 -and $_.State -eq 'Established' }
    if($active){throw 'Game clients are still connected'}
    if((Get-FileHash -LiteralPath $file).Hash -ne $sha){throw 'Quest table changed during verification'}
    $backupFolder=Join-Path $root ('archives/QuestDrop-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))
    $null=[IO.Directory]::CreateDirectory($backupFolder)
    $backup=Join-Path $backupFolder 'Quest(Kor).txt'
    $stage=Join-Path $backupFolder 'prepared.txt'
    [IO.File]::WriteAllBytes($stage,$codepage.GetBytes($after))
    [IO.File]::Replace($stage,$file,$backup)
    $result.Backup=$backup
    if((Get-FileHash -LiteralPath $backup).Hash -ne $sha -or $codepage.GetString([IO.File]::ReadAllBytes($file)) -cne $after){
        throw "Unexpected content. Review $backup before restarting."
    }
    $result.Applied=$true
    $result.After=(Get-FileHash -LiteralPath $file).Hash
}
[pscustomobject]$result
