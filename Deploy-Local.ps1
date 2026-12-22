[CmdletBinding()]
param(
    [ValidateSet('Normal','Castle','Both')][string]$Variant='Both',
    [switch]$VerifyOnly,
    [string]$Runtime=(Join-Path (Split-Path $PSScriptRoot -Parent) 'TTBuild/runtime'),
    [switch]$RestartOnly
)
$ErrorActionPreference='Stop'
if($RestartOnly -and $VerifyOnly){throw 'Use either -RestartOnly or -VerifyOnly'}
$Runtime=(Resolve-Path -LiteralPath $Runtime).Path
if(!$RestartOnly){$bin=(Resolve-Path -LiteralPath (Join-Path $Runtime '../bin')).Path}
if(!('TitanLocalGSFrame' -as [type])){
Add-Type -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
public static class TitanLocalGSFrame {
    delegate bool Visitor(IntPtr h, IntPtr state);
    [DllImport("user32")] static extern bool EnumWindows(Visitor v,IntPtr state);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h,out uint id);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetWindowText(IntPtr h,StringBuilder text,int len);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h,StringBuilder text,int len);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetDlgItemText(IntPtr h,int id,StringBuilder text,int len);
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h,int command);
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern int GetMenuState(IntPtr menu,uint item,uint flags);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32")] static extern IntPtr SendMessageTimeout(IntPtr h,uint msg,IntPtr w,IntPtr l,uint flags,uint ms,out UIntPtr result);
    [DllImport("user32")] static extern bool PostMessage(IntPtr h,uint message,IntPtr w,IntPtr l);
    static IEnumerable<IntPtr> Frames(int pid){
        var list=new List<IntPtr>();
        EnumWindows(delegate(IntPtr h,IntPtr unused){uint id;GetWindowThreadProcessId(h,out id);if(id==pid)list.Add(h);return true;},IntPtr.Zero);
        return list;
    }
    static string Text(IntPtr h,bool kind){var t=new StringBuilder(128);if(kind)GetClassName(h,t,t.Capacity);else GetWindowText(h,t,t.Capacity);return t.ToString();}
    public static IntPtr Main(int pid){foreach(var h in Frames(pid))if(Text(h,true)=="GAMESERVER")return h;return IntPtr.Zero;}
    public static bool HasEditor(int pid){
        foreach(var h in Frames(pid))
            if(Text(h,true).StartsWith("WindowsForms",StringComparison.Ordinal)&&Text(h,false).Contains("Titan Server Studio"))return true;
        return false;
    }
    static int Query(IntPtr h,int w,int l){
        UIntPtr result;
        return SendMessageTimeout(h,RegisterWindowMessage("TitanServerStudio.GameServer.Profile.v1"),(IntPtr)w,(IntPtr)l,3,600,out result)==IntPtr.Zero?-1:(int)result.ToUInt32();
    }
    public static bool Ready(IntPtr h,int role,string directory){
        if(h==IntPtr.Zero||Query(h,0,0)!=role||Query(h,3,0)!=1||GetMenuState(GetMenu(h),32838,0)<0)return false;
        int len=Query(h,1,0);if(len<1||len>32767)return false;
        var path=new StringBuilder(len);for(int i=0;i<len;i++){int c=Query(h,2,i);if(c<0)return false;path.Append((char)c);}
        return String.Equals(path.ToString().TrimEnd('\\'),directory.TrimEnd('\\'),StringComparison.OrdinalIgnoreCase);
    }
    public static bool Close(IntPtr frame){return PostMessage(frame,0x10,IntPtr.Zero,IntPtr.Zero);}
    public static void ConfirmClose(int pid,IntPtr frame){
        foreach(var h in Frames(pid)){
            if(Text(h,true)!="#32770"||GetWindow(h,4)!=frame||Text(h,false)!="Close")continue;
            var t=new StringBuilder(128);GetDlgItemText(h,65535,t,t.Capacity);
            if(t.ToString()=="GameServer close?")PostMessage(h,0x111,(IntPtr)6,IntPtr.Zero);
        }
    }
}
'@
}

function Find-Instance($name,$path){
    $matches=@(Get-Process -Name $name -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq $path })
    if($matches.Count -gt 1){throw "Multiple local processes point to $path"}
    if($matches.Count){return $matches[0]}
}
function Check-Instance($process,$role,$dir,$port){
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while($timer.Elapsed.TotalSeconds -lt 45){
        $process.Refresh()
        if($process.HasExited){throw "GS exited during startup in $dir"}
        $frame=[TitanLocalGSFrame]::Main($process.Id)
        if([TitanLocalGSFrame]::Ready($frame,$role,$dir)){
            $tcp=@(& netstat.exe -ano -p TCP)
            $owner='\s+'+$process.Id+'\s*$'
            $backends=@(55970,55960,55962,55906,55999,55998 | Where-Object {
                $tcp -match ('\s127\.0\.0\.1:'+$_+'\s+ESTABLISHED'+$owner)
            })
            if(($tcp -match ("\s127\.0\.0\.2:"+$port+"\s+\S+\s+LISTENING"+$owner)) -and $backends.Count -eq 6){
                return [PSCustomObject]@{Instance=$dir;PID=$process.Id;Endpoint="127.0.0.2:$port";Backends=$backends.Count;StudioMenu=32838}
            }
        }
        Start-Sleep -Milliseconds 350
    }
    throw "Could not verify the GS menu, role, instance directory, listener and six backend links for $dir"
}
function Stop-Instance($process,$port){
    if([TitanLocalGSFrame]::HasEditor($process.Id)){throw "Close the embedded editor before restarting PID $($process.Id)."}
    $frame=[TitanLocalGSFrame]::Main($process.Id)
    if($frame -eq [IntPtr]::Zero){throw "No GS frame for PID $($process.Id) in this desktop session"}
    $clients=(& netstat.exe -ano -p TCP) -match ("\s127\.0\.0\.2:"+$port+"\s+\S+\s+ESTABLISHED\s+"+$process.Id+"\s*$")
    if($clients){throw "Players are connected on $port. Drain this instance before deploying."}
    if(![TitanLocalGSFrame]::Close($frame)){throw 'Could not request a graceful shutdown'}
    $timer=[Diagnostics.Stopwatch]::StartNew()
    while(!$process.WaitForExit(150) -and $timer.Elapsed.TotalSeconds -lt 12){[TitanLocalGSFrame]::ConfirmClose($process.Id,$frame)}
    if(!$process.HasExited){throw "The GS did not acknowledge its shutdown dialog (PID $($process.Id))"}
}

$variants=if($Variant -eq 'Both'){@('Castle','Normal')}else{@($Variant)}
foreach($mode in $variants){
    $castle=$mode -eq 'Castle'
    $name=if($castle){'GameServerCS'}else{'GameServer'}
    $role=if($castle){2}else{1}
    $port=if($castle){55909}else{55901}
    $dir=(Resolve-Path -LiteralPath (Join-Path $Runtime "server/$name")).Path
    $exe=Join-Path $dir "$name.exe"
    $releaseEditor=Join-Path $Runtime '../../TitanServerStudio/bin/Release/TitanServerStudio.exe'
    $installedEditor=Join-Path $dir 'TitanServerStudio.exe'
    $running=Find-Instance $name $exe
    if($RestartOnly){
        # Re-read the shared data files without installing a new GS, editor or defaults.
        if(!$running){throw "No running local instance of $name"}
        $null=Check-Instance $running $role $dir $port
        Stop-Instance $running $port
        $env:TT_BIND_LOOPBACK='1'
        $fresh=Start-Process -FilePath $exe -WorkingDirectory $dir -WindowStyle Hidden -PassThru
        Check-Instance $fresh $role $dir $port
        continue
    }
    $artifact=(Resolve-Path -LiteralPath (Join-Path $bin "$name.exe")).Path
    $wanted=(Get-FileHash -LiteralPath $artifact).Hash
    $current=(Test-Path -LiteralPath $exe) -and ((Get-FileHash -LiteralPath $exe).Hash -eq $wanted)
    $current=$current -and (Test-Path -LiteralPath $installedEditor) -and (Test-Path -LiteralPath (Join-Path $dir 'TitanServerStudio.ini'))
    if($current -and (Test-Path -LiteralPath $releaseEditor)){
        $current=(Get-FileHash -LiteralPath $installedEditor).Hash -eq (Get-FileHash -LiteralPath $releaseEditor).Hash
    }
    if($VerifyOnly -or ($running -and $current)){
        if(!$current -or !$running){throw "$name is stopped or its installed server/editor does not match the build"}
        Check-Instance $running $role $dir $port
        continue
    }
    $previous=Join-Path $Runtime ('archives/GS-'+$mode+'-'+(Get-Date -Format 'yyyyMMdd-HHmmssfff'))
    $null=[IO.Directory]::CreateDirectory($previous)
    foreach($leaf in "$name.exe",'TitanServerStudio.exe','TitanServerStudio.ini'){
        $file=Join-Path $dir $leaf
        if(Test-Path -LiteralPath $file){Copy-Item -LiteralPath $file -Destination $previous}
    }
    if($running){Stop-Instance $running $port}
    try{
        $fresh=& (Join-Path $PSScriptRoot 'Start-Local.ps1') -Runtime $Runtime -Variant $mode
        if((Get-FileHash -LiteralPath $exe).Hash -ne $wanted){throw "Installed file differs from $artifact"}
        Check-Instance $fresh $role $dir $port
    }catch{
        $errorText=$_.Exception.Message
        $broken=Find-Instance $name $exe
        if($broken){Stop-Instance $broken $port}
        if($running -and (Test-Path -LiteralPath (Join-Path $previous "$name.exe"))){
            foreach($file in Get-ChildItem -LiteralPath $previous -File){Copy-Item -LiteralPath $file.FullName -Destination $dir -Force}
            $env:TT_BIND_LOOPBACK='1'
            $null=Start-Process -FilePath $exe -WorkingDirectory $dir -WindowStyle Hidden -PassThru
        }
        throw "$errorText. Previous files: $previous"
    }
}
