[CmdletBinding()]
param(
    [ValidateSet('Normal','Castle','Both')]
    [string]$Variant = 'Both',
    [string]$MSBuild = '',
    [string]$PlatformToolset = 'v143',
    [string]$WindowsSDKVersion = '10.0.22621.0',
    [string]$OutputRoot = (Join-Path (Split-Path $PSScriptRoot -Parent) 'TTBuild')
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
if (-not $MSBuild) {
    $finder = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio\Installer\vswhere.exe'
    $MSBuild = & $finder -latest -products '*' -requires Microsoft.Component.MSBuild -find 'MSBuild\**\Bin\MSBuild.exe' | Select-Object -First 1
}
if (-not $MSBuild -or -not (Test-Path -LiteralPath $MSBuild)) { throw 'MSBuild was not found.' }
$buildRoot = [IO.Directory]::CreateDirectory($OutputRoot).FullName
$src = Join-Path $PSScriptRoot 'Source'
$original = Join-Path $src 'GameServer.vcxproj'
$generated = Join-Path $src 'GameServer.TTBuild.vcxproj'
[xml]$p = Get-Content -LiteralPath $original -Raw
$release = $p.Project.ItemDefinitionGroup | Where-Object { $_.Condition.EndsWith("=='Release|Win32'") }
$cpp = $release.ClCompile
$cpp.PreprocessorDefinitions = 'GS_CASTLE=$(TTCastle);' + $cpp.PreprocessorDefinitions
$release.ResourceCompile.PreprocessorDefinitions = 'GS_CASTLE=$(TTCastle);' + $release.ResourceCompile.PreprocessorDefinitions
$cpp.PrecompiledHeaderOutputFile = '$(IntDir)GameServer.pch'
$cpp.AssemblerListingLocation = '$(IntDir)'
$cpp.ObjectFileName = '$(IntDir)'
$cpp.ProgramDataBaseFileName = '$(IntDir)vc.pdb'
$cpp.AdditionalOptions = '/MP6 /FS ' + $cpp.AdditionalOptions.Replace('/Zc:auto-', '')
$release.Link.ProgramDatabaseFile = '$(OutDir)$(TargetName).pdb'
$release.Bscmake.OutputFile = '$(IntDir)GameServer.bsc'
$release.Midl.TypeLibraryName = '$(IntDir)GameServer.tlb'
$p.Save($generated)
$logDir = [IO.Directory]::CreateDirectory((Join-Path $buildRoot 'logs')).FullName
$binDir = [IO.Directory]::CreateDirectory((Join-Path $buildRoot 'bin')).FullName
$variants = if ($Variant -eq 'Both') { @('Normal','Castle') } else { @($Variant) }
foreach ($mode in $variants) {
    $castle = [int]($mode -eq 'Castle')
    $name = if ($castle) { 'GameServerCS' } else { 'GameServer' }
    $intDir = [IO.Directory]::CreateDirectory((Join-Path $buildRoot "work\gs\obj\$mode")).FullName
    $outDir = [IO.Directory]::CreateDirectory((Join-Path $intDir 'out')).FullName
    $log = Join-Path $logDir "$name.log"
    $arguments = @(
        $generated, '/nologo', '/t:Build', '/m:1', '/nr:false', '/v:quiet', '/clp:ErrorsOnly', '/fl',
        "/flp:logfile=$log;verbosity=normal;encoding=UTF-8", '/p:Configuration=Release', '/p:Platform=Win32',
        "/p:PlatformToolset=$PlatformToolset", "/p:WindowsTargetPlatformVersion=$WindowsSDKVersion",
        "/p:TTCastle=$castle", "/p:TargetName=$name", "/p:IntDir=$intDir\", "/p:OutDir=$outDir\"
    )
    Write-Host "Building $name (GS_CASTLE=$castle)"
    & $MSBuild @arguments
    if ($LASTEXITCODE -ne 0) { throw "MSBuild returned $LASTEXITCODE for $name. See $log" }
    Copy-Item -LiteralPath (Join-Path $outDir "$name.exe") -Destination (Join-Path $binDir "$name.exe") -Force
    Get-Item -LiteralPath (Join-Path $binDir "$name.exe") | Select-Object Name,Length
}
