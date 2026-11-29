# GameServer
Latest Stable GameServer

## ProjectTT 内置插件

首批功能随 13.01.00 发布。每个模块在 `SCFData/SCF_Common.ini` 的 `[Plugins]` 下有独立开关，重启对应 GS 生效。参数模板在 `ServerConfigs/data/Plugins`，运行目录为服务端根目录的 `data/Plugins`。版本号、玩法说明及玩家入口见 [TT_Changes.txt](TT_Changes.txt)。

新增内置模块时，在 `Source/Plugins` 下建立同名目录，实现 `Load(settingsPath)`，并在 `BuiltinPlugins.cpp` 的模块表登记加载函数和需要的聊天命令、定时回调。与原玩法衔接的回调先检查本模块的开关。把源码加入 `GameServer.vcxproj`，并在双 GS 上验证开启与关闭两种配置。

## 本地测试服开发

普通和城战 GS 都从本仓库的 `Source`、`common` 等目录构建。在工作区运行以下 PowerShell 命令可编译两种 Win32 Release，需要 Visual Studio 2022 C++ Build Tools 和 Windows SDK 10.0.22621。

```powershell
.\GameServer\Build.ps1 -Variant Both
```

输出为 `TTBuild\bin\GameServer.exe` 和 `TTBuild\bin\GameServerCS.exe`。可单独指定 `Normal` 或 `Castle`。原有的 `TTBuild\Build.ps1 -Target GameServer`、`-Target GameServerCS` 也会使用本仓库。后续改动请提交到本仓库，`TTBuild\work\gs\obj` 用于编译中间产物。

部署到本工作区正在使用的测试环境：

```powershell
.\GameServer\Deploy-Local.ps1 -Variant Both
.\GameServer\Deploy-Local.ps1 -Variant Both -VerifyOnly
```

部署脚本会核对目标进程及客户端连接，备份旧文件，通过服务窗口正常关闭需要更新的实例，然后检查 GS 的实际工作目录、内置菜单、监听端口和六条后端连接。回退用文件保存在 `TTBuild\runtime\archives`。已停止的实例也可分别用 `.\TTBuild\runtime\Start-LocalGame.ps1 -Component Game` 和 `-Component Castle` 启动。普通服使用 ServerCode 1、回环端口 55901，城战服使用 ServerCode 19、回环端口 55909。
