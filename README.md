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

## 三转材料掉落

任务 4 由 NPC 406 受理。对三个职业分组，材料 14/65、14/66、14/67 分别对应怪物 63、309、77。这里沿用一般任务的最小等级列保存怪物编号。部分老表该列为 `-1`，只在下一列填了编号，导致旧版 GS 永远匹配不到。当前源码对任务 4 的旧写法兼容读取下一列，已填写的第一列优先，其他任务的等级范围逻辑不变。

已有 GS 程序可通过下列命令检查。用 PowerShell 7 在工作区执行。测试脚本只在内存中模拟数据，检查命令只读。

```powershell
.\GameServer\Tests\Test-QuestDrops.ps1
.\GameServer\Update-LocalQuestDrops.ps1
```

两条分线的 Data03 必须指向同一份本地任务表。若 Fields 大于零，确认无人在线后再运行以下两条命令。第一次修改会在 `TTBuild\runtime\archives\QuestDrop-时间戳` 下保存原文件。重复检查应返回 Fields 为零。仅在文件变动后需要重启。

```powershell
.\GameServer\Update-LocalQuestDrops.ps1 -Apply
.\GameServer\Deploy-Local.ps1 -Variant Both -RestartOnly
```

脚本只填入缺失的怪物编号，保留掉率、奖励、职业限制和所有商店配置。第二条命令让两条分线重新读取配置，沿用各自已安装的程序。回退时在空服状态下核对备份哈希和后续配置变更，再还原任务表并重启。游戏中需先接取任务，单人击杀对应怪物。未集齐该材料时才有掉落机会，判定分母由 `ITEM_QUEST_DROP_PROBABILITY` 定义。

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

## 洛斯通宝与分线归属

`SCFESON` 对应的 TT 事件处理要求普通服、城战服和 TitanLinkServer 同批更新。登记和兑换的内部请求带操作号、预期数量，客户端的 0x94、0x95、0x97、0x98 格式不变。登记时再次检查背包位置、物品类型、等级和序列号，收到成功回报才消耗通宝。兑换使用本次窗口内最新确认的数量，每枚 3,000 金币。分线在等待结果时预留钱包空间。

维护前确认无人在线，备份两个 GS 和 Link。若回滚请成组恢复。此更新不修改表结构，也不补发历史奖励。可在项目根目录运行 `.\TTBuild\Tests\Test-WebGameFixes.ps1`，用当前源码在内存中复核登记、兑换、跨服切换和退出。

## 小精灵的佣兵注册列表

第 20 组的注册对话使用需求行 0、1、2，对应客户端阶段 1、2、4。QuestRunning 对不可显示的委托返回 −2，新委托仍返回 −1。这样第三行不会被误当作隐藏项。SendNPCQuest 保留原有前置条件、星期、NPC 和已完成检查。旧角色的任务记录、金币费用与通信格式均无需迁移。

在项目根目录运行 `.\TTBuild\Tests\Test-WebGameFixes.ps1` 可检查实际列表包和重开对话。此修复仅更新普通和城战两个 GS，维护前先确认空服、备份运行程序。

## 佣兵周日委托与地下城目标

两条分线的 ReadConfig.cpp 都读取同一份 `..\SCFData\SCF_Quest.txt`。表中的 20/55 改为周日帝国要塞第一区的 514 和第二区也可遇到的 519。20/47 的第二只怪物改为地图 63 的 482。第 15 组的 18、20、25、27、31、33 分支改为地下城的 16。只更换击杀目标，保留击杀数、职业条件、掉落、奖励和原有任务进度。

从项目根目录用 PowerShell 7 运行 `.\GameServer\Tests\Test-Season5Targets.ps1` 检查模板。加 `-Path TTBuild/runtime/server/SCFData/SCF_Quest.txt` 检查运行表。测试只在内存构造候选配置，已修复时输出 0 处变化。两份文件都已更新。其他部署应先核对各自刷怪表和活动日期，仅合并目标字段，避免覆盖运营定制。需要恢复时先确认无人在线，恢复维护前备份的运行表并通过 `Deploy-Local.ps1 -RestartOnly` 重启两条分线。

## 伙伴存档、复活次数及金币计费

退出角色时，只有双向归属完整的战斗伙伴会保留到 GJSetCharacterInfo 完成。沿用原有的交易回退、托管、跨服重复保存检查和 GDSetPetBot。常规召唤物仍按原顺序清理。

复活次数按 BotLife 记录已用次数，BotMaxLife 保存上限。重置只清已用次数。余额不足、已满、耗尽或报价失效均不扣币。MAIN 可继续使用 `/botpet relife`。网页从 FA/20 第 15 字节（原对齐填充，偏移从 0 开始）取得 0xA1 或 0xA2，结合等级和服务器费率显示价格，再带入确认金额和伙伴名。结构仍为 36 字节，等级偏移仍为 16。

转职任务只收一次本职业适用的配置价，不按材料数累加。多个适用条件若指定不同的非零金额，接取失败且不扣款。赛跑改用整数报名费，比赛进行中重复点起点裁判不会再次扣费或重置计时。

运行 `.\TTBuild\Tests\Test-WebGameFixes.ps1` 可在内存验证生产代码的保存顺序、费用与失败分支。两条 GS 应在空服时备份并同步更新。无需替换 Link 或改动表结构。不补扣历史费用，也不会恢复更新前已经丢失的伙伴。

## 转生材料和分线规则

`Source/ResetSystem.cpp` 先在格 0 到 75 按物品编号、等级、追加、幸运和技能记录所需格子。材料不足时不删除物品、不发删除通知、不扣金币。材料足够且未配置清空时只按格序消耗指定数量。格斗家使用栏位 6，召唤师使用栏位 5。其他系统的物品函数保持原状。

本机以普通 GS 的 `SCF_Reset.ini` 和 `SCF_ResetMasters.ini` 为准，城战 GS 的同名文件应分别逐字节一致。普通等级 400，费用 2,000 万金币。大师等级 150，费用 2 亿金币。两种都按转生后累计次数乘以 400 发放点数，清除已分配属性并重算可用点数，保留装备、背包和技能，不要求材料。

在项目根目录运行 `.\TTBuild\Tests\Test-WebGameFixes.ps1` 可对两套加载器和材料处理做内存回归。运行 `.\GameServer\Tests\Test-LocalResetTerms.ps1` 可只读核对本机两条分线的配置。后续改动配置时请先备份并在空服时重启对应 GS，同时重新生成网页目录并重启网页服务。

## 星云召唤

圣导师所在地图禁止召唤时显示 4/228「无法传送」。符合条件的队友收到 4/219 和服务端设定的 7 秒倒计时，随后由原有角色计时器更新。该修复只调整 `Source/ObjUseSkill.cpp` 里的两次通知，保留原本的资格检查和落点算法。运行 `.\GameServer\Tests\Test-RecallNotices.ps1 -Runtime` 可检查源码、仓库及本机运行目录的中英文文本和格式参数。

## 古战场足球场与黄金部队

`Source/EledoradoEvent.cpp` 仅在第二组黄金部队选择随机出生点时排除地图 6 的比赛场地和两个球门。矩形按 `InitBattleSoccer` 的边界计算，包含边线。其他地点沿用原有的随机范围和地形判断，活动时间、数量、掉落和出生后的移动逻辑均不变。项目根目录运行 `.\TTBuild\Tests\Test-WebGameFixes.ps1` 可检查所有格子，并用生产函数验证拒绝场内候选点后会重新选择位置。

## 帝国要塞结算

`Source/ImperialGuardian.cpp` 仅在所有区域清场且队伍正常时发送通关结果并进入原战绩处理。队伍仍在场但计时结束时只报失败，保留原本的离场倒计时。成功消息的经验字段使用同一名队长的普通经验差，经验降低时显示 0，不改变实际所得经验。无论由哪名队员交票，都以入场时记录的队长为准。

在项目根目录运行 `.\TTBuild\Tests\Test-WebGameFixes.ps1`。其中的 `ImperialOutcome.cpp` 用生产代码和内存中的时钟、队伍及回包接收器检查一周七天的超时、队员离开、队伍解散、两种申请人、最后一刻通关和负经验差。该测试不会连接数据库或写入战绩。
