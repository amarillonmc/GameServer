# GameServer
Latest Stable GameServer

## 自定义地图

普通服和城战服核心支持配置 82 至 127 号地图。随包开放 18 张，包含里·勇者大陆和里·冰风谷。玩家可用 M 菜单，或在勇者大陆向对应的传送 Bot 发起交易。详见[地图编号、传送点、刷怪、音乐和构建步骤](CustomWorlds.md)。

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

## 静态装备词条

普通服与攻城服共用 `data/Plugins/StaticItemOptions/ItemOptions.txt`，可为武器、防具、首饰等绑定效果，在游戏里通过 `/itemoptions` 查看。穿戴条件、48 个效果的编号、单位与配置示例见[静态装备词条手册](ServerConfigs/data/Plugins/StaticItemOptions/README.md)。

若同时分发 1.04D 客户端，工作区的 `TTBuild/client104d/static_item_options.py` 可以从该服的实际规则表导出英、中四张物品提示 BMD。命令为 `python TTBuild/client104d/static_item_options.py TTBuild/runtime/client/Mu76573 输出目录 --item-options 运行服规则文件`。将输出目录下的 `Data/Local` 合入对应的客户端发行包。原生物品框按型号显示静态条件，游戏内命令显示实际穿戴结果。

## 托管假人

在普通 GS 或城战 GS 的 `Fake Online` 菜单手动管理真实账号。角色使用数据库内已有的装备、背包和技能，在线期间占用一个玩家名额。服主点 `Disconnect` 后，角色按正常玩家流程存档，账号可再次登录。

1. 在运行服 `SCFData/SCF_Common.ini` 的 `[Plugins]` 段设 `FakeOnline=1`，重启 GS。将 [settings.ini](ServerConfigs/data/Plugins/FakeOnline/settings.ini) 的 `ServerCode` 设为托管分线，当前本地普通服为 1，城战服为 19。
2. 在运行服 `data/Plugins/FakeOnline/CustomFakeOnline.txt` 填写预先建好的账号、密码和角色名，保留双引号。每项最多 10 个游戏协议字节。密码只填在运行服自己的配置文件中。其余 15 列按[四人队模板](ServerConfigs/data/Plugins/FakeOnline/CustomFakeOnline.txt)填写。先给角色学好相应技能，配好武器、弹药、蓝量和消耗品，选可到达的刷怪坐标。
3. 点击 `Reload` 读取角色表和发言词库，再点 `Connect accounts`。重复点击会跳过正在托管的账号。重载时删掉正在托管的角色会触发下线，新增行在下次点上线时生效。格式有误时日志给出文件与行号，继续使用上一次成功加载的配置。
4. 点击 `Show Log` 可以查看角色进入世界、攻击、组队、Buff 和退出的记录。日志也保存在 GS 实例的 `FAKE_ONLINE_LOG` 目录。

组固定队时，一名队长填 `PartyMode=3`，其余成员填 `1`。`2` 会向真人也发送邀请，`0` 关闭组队。支持自动续放的 Buff 为 16、27、28、48、64 和 77，空槽填 `-1`。各技能沿用本服的目标与职业限制，例如 77 作用于施法者自身。

`ReturnTime` 以分钟为单位，填 0 关闭定时归位。`PickItem=1` 将符合条件的掉落放进角色的真实背包。`DeathMessage=1` 从[词库](ServerConfigs/data/Plugins/FakeOnline/CustomFakeOnlineMessage.txt)选择近聊白字，中文词库请用 CP936 保存。

## 玩家离线托管

在 `SCFData/SCF_Common.ini` 的 `[Plugins]` 段设置 `PlayerHosting=1`，使用同一批次的 GameServer 和 TitanLinkServer。这个开关可以独立于 `FakeOnline` 使用。玩家自己在游戏中开启托管，服主无需填写玩家账号或密码。

玩家在刷怪位置站定，输入 **`/offattack`**。服务端确认接手后，游戏客户端自动退出，角色留在原地攻击射程内的怪物。默认按职业选已学会的攻击技能，也可以输入 `/offattack 9` 等指定技能，或输入 `/offattack 0` 使用普通攻击。角色沿用自己的装备、蓝量和弹药。死亡后依照本服规则复活。

再次正常登录账号并选择原角色即可取回控制权。停在选角画面时，角色继续打怪。选中原角色后，GS 暂停战斗，等数据库确认经验和背包已一起保存，再把角色交给新连接。

`PickItem=1` 会按原有归属和背包规则拾取身边两格的宝石、卓越或套装物品，填 0 可关闭。[托管设置](ServerConfigs/data/Plugins/PlayerHosting/settings.ini)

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
