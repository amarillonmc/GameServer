[CmdletBinding()]
param(
    [ValidateSet('Normal','Castle')][string]$Variant='Normal',
    [string]$Runtime=(Join-Path (Split-Path $PSScriptRoot -Parent) 'TTBuild/runtime')
)
$ErrorActionPreference='Stop'
$Runtime=(Resolve-Path -LiteralPath $Runtime).Path
$name=if($Variant -eq 'Castle'){'GameServerCS'}else{'GameServer'}
$dir=(Resolve-Path -LiteralPath (Join-Path $Runtime "server/$name")).Path
$exe=Join-Path $dir "$name.exe"
$running=Get-Process -Name $name -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $exe }
if($running){return $running}
$listenerPorts=@([Net.NetworkInformation.IPGlobalProperties]::GetIPGlobalProperties().GetActiveTcpListeners() |
    Where-Object {$_.Address.Equals([Net.IPAddress]::Loopback)} | ForEach-Object Port)
$missing=@(55970,55960,55962,55906,55999,55998 | Where-Object {$_ -notin $listenerPorts})
if($missing.Count){throw "Start the Link server first. Missing internal listeners: $($missing -join ', ')"}

# Both instances share data files. Only install missing templates, including on concurrent starts.
function Install-DefaultConfig([string]$relativePath){
    $target=Join-Path $Runtime "server/$relativePath"
    if(Test-Path -LiteralPath $target -PathType Leaf){return}
    $null=[IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($target))
    try { [IO.File]::Copy((Join-Path $PSScriptRoot "ServerConfigs/$relativePath"),$target,$false) }
    catch [IO.IOException] { if(!(Test-Path -LiteralPath $target -PathType Leaf)){throw} }
}
foreach($plugin in Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'ServerConfigs/data/Plugins') -Directory){
    foreach($file in Get-ChildItem -LiteralPath $plugin.FullName -File){
        Install-DefaultConfig "data/Plugins/$($plugin.Name)/$($file.Name)"
    }
}
foreach($relativePath in "$name/StudioBindings.ini",'data/Shops/ExtraSupplies.txt','data/Shops/ExtraArmory.txt'){
    Install-DefaultConfig $relativePath
}

$releaseEditor=Join-Path $Runtime '../../TitanServerStudio/bin/Release/TitanServerStudio.exe'
$installedEditor=Join-Path $dir 'TitanServerStudio.exe'
if(Test-Path -LiteralPath $releaseEditor){
    if(!(Test-Path -LiteralPath $installedEditor) -or (Get-FileHash -LiteralPath $installedEditor).Hash -ne (Get-FileHash -LiteralPath $releaseEditor).Hash){
        Copy-Item -LiteralPath $releaseEditor -Destination $installedEditor -Force
    }
}elseif(!(Test-Path -LiteralPath $installedEditor)){throw "Build TitanServerStudio or install its executable in $dir first."}
$ini=Join-Path $dir 'TitanServerStudio.ini'
if(!(Test-Path -LiteralPath $ini)){
    [IO.File]::WriteAllLines($ini,@('[Workspace]','ServerRoot=..','ClientRoot=..\..\client\Mu76573','Normal=GameServer',
        'Castle=GameServerCS','Connect=TitanCS','Link=TitanLinkServer','CodePage=936'),[Text.UTF8Encoding]::new($true))
}
Copy-Item -LiteralPath (Join-Path $Runtime "../bin/$name.exe") -Destination $exe -Force
$env:TT_BIND_LOOPBACK='1'
Start-Process -FilePath $exe -WorkingDirectory $dir -WindowStyle Hidden -PassThru
