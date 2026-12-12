[CmdletBinding()]
param(
    [ValidateSet('Normal','Castle','Both')][string]$Variant = 'Both',
    [string]$BuildRoot = (Join-Path $PSScriptRoot '../../TTBuild')
)
$ErrorActionPreference = 'Stop'
$src = (Resolve-Path (Join-Path $PSScriptRoot '../Source')).Path
$config = (Resolve-Path (Join-Path $PSScriptRoot '../ServerConfigs/data/Plugins/StaticItemOptions')).Path
$test = Join-Path $PSScriptRoot 'StaticItemOptionsEquipment.cpp'
$finder = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Win32 MSVC build tools are required.' }
& (Join-Path $vs 'Common7/Tools/Launch-VsDevShell.ps1') -Arch x86 -SkipAutomaticLocation
$modes = if ($Variant -eq 'Both') { 'Normal','Castle' } else { $Variant }
$rulesTested = $false
foreach ($mode in $modes) {
    $objects = Join-Path $BuildRoot "work/gs/obj/$mode"
    $command = Get-ChildItem -LiteralPath $objects -Directory -Filter '*.tlog' |
        ForEach-Object { Join-Path $_.FullName 'link.command.1.tlog' } |
        Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (!$command) { throw "Build $mode with GameServer/Build.ps1 before running this smoke." }
    $linked = Get-Content -LiteralPath $command -Encoding Unicode |
        Where-Object { $_.StartsWith('^') -and $_ -like '*STATICITEMOPTIONS.OBJ*' } | Select-Object -Last 1
    if (!$linked) { throw "The $mode build does not contain StaticItemOptions." }
    $tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath()).TrimEnd('\')
    $work = [IO.Directory]::CreateDirectory((Join-Path $tempRoot ('tt-equipment-' + [guid]::NewGuid().ToString('N')))).FullName
    Push-Location $work
    try {
        Copy-Item -LiteralPath (Join-Path $config ItemOptions.txt),(Join-Path $config settings.ini) -Destination $work
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot '../ServerConfigs/data/lang/kor/item(New).txt') -Destination $work
        if (!$rulesTested) {
            # The rules suite uses assert. Explicitly enable assertions even under a release developer shell.
            & cl.exe /nologo /EHsc /MT /utf-8 /UNDEBUG (Join-Path $PSScriptRoot 'StaticItemOptionsRules.cpp') (Join-Path $src 'Plugins/StaticItemOptions/OptionRules.cpp') /Fe:rules.exe
            if ($LASTEXITCODE) { throw 'Compiling the rules suite failed.' }
            & .\rules.exe (Join-Path $work ItemOptions.txt)
            if ($LASTEXITCODE) { throw 'Static item rule tests failed.' }
            Write-Host 'Static item rule tests passed.'
            $rulesTested = $true
        }
        $castle = [int]($mode -eq 'Castle')
        # All game code except this one translation unit comes from the actual server build.
        # Redirect notices and the callback that re-enters character recalculation for this suite.
        $options = '/nologo','/EHsc','/MT','/Gy','/utf-8',"/DGS_CASTLE=$castle",'/DWIN32','/DNDEBUG',
                   '/D_WINDOWS','/DCURL_STATICLIB','/D_MBCS',"/I$src",'/DgObjCalCharacter=EquipmentTestCalCharacter',
                   '/DLocalizedNotice=EquipmentTestNotice','/c'
        & cl.exe @options $test (Join-Path $src 'Plugins/StaticItemOptions/StaticItemOptions.cpp')
        if ($LASTEXITCODE) { throw "Compiling the $mode fixture failed." }
        $inputs = $linked.Substring(1).Split('|') | Where-Object {
            [IO.Path]::GetExtension($_) -eq '.obj' -and [IO.Path]::GetFileName($_) -ne 'StaticItemOptions.obj'
        } | ForEach-Object { '"' + $_ + '"' }
        Set-Content -LiteralPath inputs.rsp -Encoding Unicode -Value $inputs
        & link.exe /nologo /INCREMENTAL:NO /OPT:REF /SUBSYSTEM:CONSOLE "/LIBPATH:$src" StaticItemOptionsEquipment.obj StaticItemOptions.obj '@inputs.rsp' /OUT:equipment.exe
        if ($LASTEXITCODE) { throw "Linking the $mode fixture failed." }
        Write-Host "Running $mode equipment smoke"
        & .\equipment.exe $work
        if ($LASTEXITCODE) { throw "$mode equipment smoke failed." }
    } finally {
        Pop-Location
        $resolved = (Resolve-Path -LiteralPath $work).Path
        if ([IO.Path]::GetDirectoryName($resolved) -eq $tempRoot -and
            [IO.Path]::GetFileName($resolved) -match '^tt-equipment-[a-f0-9]{32}$') {
            Remove-Item -LiteralPath $resolved -Recurse -Force
        }
    }
}
