[CmdletBinding()]
param(
    [ValidateSet('Normal','Castle','Both')][string]$Variant = 'Both',
    [string]$BuildRoot = (Join-Path $PSScriptRoot '../../TTBuild'),
    [string]$ConfigRoot = (Join-Path $PSScriptRoot '../ServerConfigs'),
    [int]$NormalServerCode = 0
)
$ErrorActionPreference = 'Stop'
$src = (Resolve-Path (Join-Path $PSScriptRoot '../Source')).Path
$config = (Resolve-Path (Join-Path $ConfigRoot 'GameServer')).Path
$finder = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $finder -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Win32 MSVC build tools are required.' }
& (Join-Path $vs 'Common7/Tools/Launch-VsDevShell.ps1') -Arch x86 -SkipAutomaticLocation
$modes = if ($Variant -eq 'Both') { 'Normal','Castle' } else { $Variant }
foreach ($mode in $modes) {
    $objects = Join-Path $BuildRoot "work/gs/obj/$mode"
    $command = Get-ChildItem -LiteralPath $objects -Directory -Filter '*.tlog' |
        ForEach-Object { Join-Path $_.FullName 'link.command.1.tlog' } |
        Where-Object { Test-Path -LiteralPath $_ } | Select-Object -First 1
    if (!$command) { throw "Run GameServer/Build.ps1 for $mode before this test." }
    $linked = Get-Content -LiteralPath $command -Encoding Unicode |
        Where-Object { $_.StartsWith('^') -and $_ -like '*MAPCLASS.OBJ*' } | Select-Object -Last 1
    if (!$linked) { throw "The $mode build is missing MapClass.obj." }
    $work = [IO.Directory]::CreateDirectory((Join-Path $BuildRoot "work/gs/custom-worlds/$mode")).FullName
    Push-Location $work
    try {
        $castle = [int]($mode -eq 'Castle')
        $inputs = $linked.Substring(1).Split('|') | Where-Object { [IO.Path]::GetExtension($_) -eq '.obj' } |
            ForEach-Object { '"' + $_ + '"' }
        Set-Content -LiteralPath inputs.rsp -Encoding Unicode -Value $inputs
        & cl.exe /nologo /EHsc /MT /Gy "/DGS_CASTLE=$castle" /DWIN32 /DNDEBUG /D_WINDOWS /DCURL_STATICLIB /D_MBCS "/I$src" /c (Join-Path $PSScriptRoot 'CustomWorlds.cpp')
        if ($LASTEXITCODE) { throw "Compiling the $mode fixture failed." }
        & link.exe /nologo /INCREMENTAL:NO /OPT:REF /SUBSYSTEM:CONSOLE "/LIBPATH:$src" CustomWorlds.obj '@inputs.rsp' /OUT:worlds.exe
        if ($LASTEXITCODE) { throw "Linking the $mode fixture failed." }
        Write-Host "Running $mode custom world tests"
        & .\worlds.exe $config $NormalServerCode
        if ($LASTEXITCODE) { throw "$mode custom world tests failed with $LASTEXITCODE." }
    } finally {
        Pop-Location
    }
}
