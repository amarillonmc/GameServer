function Get-QuestDropUpdate {
    [CmdletBinding()]
    param([Parameter(Mandatory)][string]$Text)
    $section=[regex]::Matches($text,'(?ms)^[ \t]*4[ \t]+2[ \t]+406[ \t]+".*?^[ \t]*end\b')
    if($section.Count -ne 1){throw 'Expected one quest 4 block for NPC 406'}
    $match=$section[0]
    $linePattern='(?m)^([ \t]*1[ \t]+14[ \t]+(65|66|67)[ \t]+0[ \t]+1[ \t]+)(-?\d+)([ \t]+)(\d+)(?=[ \t]+[1-9]\d*[ \t]+)'
    $rows=[regex]::Matches($match.Value,$linePattern)
    if($rows.Count -ne 9){throw 'Unexpected format or number of material entries'}
    $wanted=@{'65'='63';'66'='309';'67'='77'}
    foreach($id in $wanted.Keys){
        $set=@($rows | Where-Object { $_.Groups[2].Value -eq $id })
        if($set.Count -ne 3){throw "Expected three material rows for 14/$id"}
        foreach($r in $set){
            $first=$r.Groups[3].Value
            if($first -eq $wanted[$id]){continue}
            if($first -ne '-1' -or $r.Groups[5].Value -ne $wanted[$id]){throw "Unknown monster mapping for 14/$id"}
        }
    }
    $changed=@($rows | Where-Object { $_.Groups[3].Value -eq '-1' })
    $block=[regex]::Replace($match.Value,$linePattern,[Text.RegularExpressions.MatchEvaluator]{
        param($r)
        $r.Groups[1].Value+$wanted[$r.Groups[2].Value]+$r.Groups[4].Value+$r.Groups[5].Value
    })
    $after=$text.Substring(0,$match.Index)+$block+$text.Substring($match.Index+$match.Length)
    [pscustomobject]@{ Fields=$changed.Count; Text=$after }
}
