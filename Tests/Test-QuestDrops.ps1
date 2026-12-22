[CmdletBinding()]
param()
$ErrorActionPreference='Stop'
. (Join-Path $PSScriptRoot '../QuestDropTable.ps1')
function New-TestTable([bool]$Fixed,[string]$Eol) {
    $rows=@('0',' 4  2  406  "Certificate"')
    foreach($group in 1,2,3) {
        foreach($pair in @(@(65,63),@(66,309),@(67,77))) {
            $id,$mob=$pair
            $first=if($Fixed){$mob}else{-1}
            $rows+=" 1  14 $id 0 1  $first`t$mob 100 200  0 10  $group 0 0 0 0 // 语系"
        }
    }
    $rows+=@(' end','0',' 5 2 406 "Other"',' 1  14 65 0 1  -1 63 100 200  0 10  1','end','')
    return $rows -join $Eol
}
foreach($ending in @("`r`n","`n")) {
    $before=New-TestTable $false $ending
    $after=New-TestTable $true $ending
    $fix=Get-QuestDropUpdate $before
    if($fix.Fields -ne 9 -or $fix.Text -cne $after){throw 'Unexpected changes to a legacy table'}
    $same=Get-QuestDropUpdate $after
    if($same.Fields -ne 0 -or $same.Text -cne $after){throw 'Update was not idempotent'}
    $partial=Get-QuestDropUpdate ($before.Replace("-1`t63","63`t63"))
    if($partial.Fields -ne 6 -or $partial.Text -cne $after){throw 'Partial fix was not preserved'}
    $bad=@($before.Replace(' 406 ',' 405 '),$before.Replace('14 65','14 64'),$before.Replace("`t309","`t999"),$before.Replace("-1`t77","9`t77"),($before+$before))
    foreach($inputText in $bad){
        $failed=$false
        try{$null=Get-QuestDropUpdate $inputText}catch{$failed=$true}
        if(!$failed){throw 'Ambiguous quest data should have stopped the update'}
    }
}
'Quest drop migration passed. No runtime files modified.'
