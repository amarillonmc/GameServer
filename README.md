# GameServer
Latest Stable GameServer

## 按 NPC 出生点开设额外商店

每个 GS 实例在自己的 `StudioBindings.ini` 中可定义 **35 家额外商店**（`Shop29` 至 `Shop63`）。`Npc` 是实例 `Data11` 怪物表中的可交互 NPC 编号。GameServer 用这个编号、地图和出生坐标一起选店。同一模型可以在两个地图出售不同商品，也可以在同一地图开多家店。

1. 在服务端根目录的 `Data\Shops` 下建一个商品文件。每行八个整数，依次为物品组、组内编号、等级、耐久、技能、幸运、追加和卓越选项。可直接复制[补给店](ServerConfigs/data/Shops/ExtraSupplies.txt)或[武器店](ServerConfigs/data/Shops/ExtraArmory.txt)再编辑。
2. 打开实例工作目录的 `StudioBindings.ini`，选一个空闲店号，填写 `File`、`Npc`、`Map`、`X`、`Y`。其中 `File` 只填商品文件名。普通服模板用樱花精灵（450）在勇者大陆地图 0 的 (138, 127) 出售生命药水和魔法药水，在冰风谷地图 2 的 (219, 72) 出售双刃斧和角盾。仙踪林地图 3 的 (179, 126) 保留樱花活动的特殊合成入口。城战服模板给出地图 34 的示例。示例均已注释，启用时取消对应配置段和字段的注释。[普通服模板](ServerConfigs/GameServer/StudioBindings.ini) · [城战服模板](ServerConfigs/GameServerCS/StudioBindings.ini)
3. 在该实例 `SCF_Connect.ini` 的 `Data10` 指向的刷怪文件中，找到 `0` 段，在该段的 `end` 前加入固定刷点。模板给出了每家店对应的整行，例如 `450 0 0 138 127 3`，依次为 NPC 编号、地图、活动距离、X、Y、朝向。如果该点已经刷有目标 NPC，直接绑定即可。绑定优先于该 NPC 的原有对话。
4. 在 GS 的 **Load → Shop Reload** 载入店铺和商品。玩家重新打开商店后即可按新货架交易。新增或移动了刷点时，再执行 **Load → Monster Position Reload**。Titan Server Studio 的「NPC 商店」也能保存店铺和刷点。

移除某家店时，删除其配置段并执行 **Shop Reload**，该刷点就会恢复原有对话。若两个店号占用相同的 NPC、地图和坐标，GS 使用较小的店号，并在日志中列出冲突店号。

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
