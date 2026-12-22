#requires -Version 7.0
# SCF_Quest.txt is not UTF-8. Latin1 is used as a reversible byte-to-char mapping.
function Get-Season5TargetRepair {
    [CmdletBinding()]
    param([Parameter(Mandatory)][byte[]]$Bytes)
    $rules = @(
        # quest, header, branch, old, new
        @(15,17,18,428,16), @(15,17,20,428,16),
        @(15,23,25,428,16), @(15,23,27,428,16),
        @(15,29,31,428,16), @(15,29,33,428,16),
        @(20,45,47,483,482),
        @(20,52,55,507,514), @(20,52,55,506,519)
    )
    $encoding = [Text.Encoding]::Latin1
    $lines = $encoding.GetString($Bytes).Split([char]10)
    $seen = @{}
    $changes = [Collections.Generic.List[object]]::new()
    $header = $group = -1
    for ($i=0; $i -lt $lines.Length; $i++) {
        $row = ($lines[$i] -split '//',2)[0].Trim()
        if (!$row) { continue }
        if ($row -eq 'end') { $header=$group=-1; continue }
        if ($row -match '^(\d+)\s+(\d+)\s+(\d+)\s+"') {
            $header = [int]$Matches[1]
            $group = if ([int]$Matches[3] -eq 257) {[int]$Matches[2]} else {-1}
            continue
        }
        if ($group -notin 15,20) { continue }
        $fields = $row -split '\s+'
        if ($fields.Length -ne 20 -or $fields[1] -ne "$group" -or $fields[2] -ne '1') { continue }
        foreach ($rule in $rules) {
            $quest,$parent,$branch,$old,$new = $rule
            if ($quest -ne $group -or $parent -ne $header -or $fields[0] -ne "$branch" -or $fields[3] -notin "$old","$new") { continue }
            $key = "$quest/$branch/$old"
            if ($seen[$key]) { throw "Duplicate quest target $key" }
            $seen[$key]=$true
            if ($fields[3] -eq "$new") { break }
            $match = [regex]::Match($lines[$i], "^\s*$branch\s+$group\s+1\s+(?<id>$old)(?=\s)")
            if (!$match.Success) { throw "Unexpected target syntax on line $($i+1)" }
            $token = $match.Groups['id']
            $lines[$i] = $lines[$i].Remove($token.Index,$token.Length).Insert($token.Index,"$new")
            $changes.Add([pscustomobject]@{Line=$i+1;Quest=$quest;Branch=$branch;From=$old;To=$new})
            break
        }
    }
    if ($seen.Count -ne $rules.Length) { throw "Expected 9 unambiguous monster objectives, found $($seen.Count)" }
    $result = $encoding.GetBytes([string]::Join([char]10,$lines))
    [pscustomobject]@{Changes=$changes.ToArray();Bytes=$result}
}
