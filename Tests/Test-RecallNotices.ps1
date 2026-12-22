# Verify the two localized notices against the language tables loaded by both GS builds.
[CmdletBinding()]
param([switch]$Runtime)
$ErrorActionPreference='Stop'
$root=Split-Path -Parent $PSScriptRoot
$code=Get-Content -LiteralPath (Join-Path $root 'Source/ObjUseSkill.cpp') -Raw -Encoding utf8
$start=$code.IndexOf('void CObjUseSkill::SkillRecallParty(')
$stop=$code.IndexOf('void CObjUseSkill::SkillAddCriticalDamage(')
if ($start -lt 0 -or $stop -le $start) {throw 'Party recall implementation not found'}
$fn=$code.Substring($start,$stop-$start)
if ($fn -notmatch 'CheckMainToMove\(lpObj\) == 0\)\s*\{[^}]*LocalizedNotice\(1, 1252\).SendTo\(lpObj->m_Index\);' -or
    $fn -notmatch 'SkillRecallParty_Time = 7;[^}]*LocalizedNotice\(1, 1243, lpPartyObj->SkillRecallParty_Time\).SendTo\(lpPartyObj->m_Index\);' -or
    !$fn.Contains('LocalizedNotice(1, 1252).SendTo(lpPartyObj->m_Index);') -or
    !$fn.Contains('LocalizedNotice(1, 1244, recallcount).SendTo(lpObj->m_Index);') -or
    $fn -match 'LocalizedNotice\(1, (1249|1251)\)') {throw 'Recall notices or argument list changed'}
$dirs=@(Join-Path $root 'ServerConfigs/data/lang')
if ($Runtime) {$dirs+=Join-Path $root '../TTBuild/runtime/server/data/lang'}
foreach ($dir in $dirs) {
    foreach ($table in @('Message.txt','Message_chn.txt')) {
        $messages=Get-Content -LiteralPath (Join-Path $dir $table) -Encoding utf8
        $countdown=@($messages -match '^4\s+219\s+')
        $denied=@($messages -match '^4\s+228\s+')
        if ($countdown.Count -ne 1 -or $denied.Count -ne 1 -or
            $countdown[0] -notmatch '^4\s+219\s+(将在 %d 秒后传送。|Will be summoned in %d seconds\.)\s*$' -or
            $denied[0] -notmatch '^4\s+228\s+(无法传送。|You cannot warp\.)\s*$') {throw "Recall text changed in $dir/$table"}
    }
}
"Party recall map restriction and countdown notices verified in $($dirs.Count) language folder(s)."
