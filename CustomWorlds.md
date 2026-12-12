# 1.04D 自定义地图

地图由 GameServer 和 GameServerCS 核心在启动时注册。普通服承载这批地图，城战服根据原有地图分线规则转回普通服。两种 GS 都要更新。配置不依赖插件开关。

## 测试入口

M 菜单新增项目位于列表末尾，测试服设置为 1 级、0 Zen。也可以到勇者大陆，在下表的坐标向对应 Bot 发起交易。等待三次召回计时后抵达目标点。Bot 的名字受十字节限制，里图省略间隔号。每张图有一位仓库 NPC。M 菜单和死亡重生会在同一落点矩形内选格，实际坐标可能与 Bot 略有不同。

|地图 ID|地图名称|M 编号|勇者大陆 Bot|Bot 目的地|仓库 NPC|怪物数|
|---:|---|---:|---|---|---|---:|
|124|里·勇者大陆|48|122,115|142,121|145,123|125|
|125|里·冰风谷|49|124,115|215,44|218,46|125|
|91|阿卡伦|50|126,115|55,193|50,184|150|
|92|阿卡伦Ⅱ|51|130,115|55,193|50,184|150|
|95|德班特|52|132,115|19,104|22,106|90|
|96|德班特Ⅱ|53|134,115|19,104|22,106|90|
|100|乌鲁克|54|141,115|24,88|27,90|140|
|110|纳尔斯|55|143,115|213,194|216,196|195|
|112|菲利亚|56|145,115|232,165|231,161|190|
|113|尼克斯湖|57|122,118|25,119|24,123|245|
|114|迷宫入口|58|124,118|233,57|236,59|2|
|116|深渊地下城1|59|126,118|120,126|121,121|205|
|117|深渊地下城2|60|130,118|131,128|124,132|220|
|118|深渊地下城3|61|132,118|123,123|128,126|225|
|119|深渊地下城4|62|134,118|125,119|126,123|190|
|120|深渊地下城5|63|141,118|126,119|122,115|270|
|121|试炼之地|64|143,118|147,27|150,29|8|
|122|黑暗沼泽|65|145,118|134,116|124,122|280|

### 地图内的传送门

- 勇者大陆 (177,30) 通往深渊地下城一层。地下城逐层互通，一层可返回勇者大陆。
- 死亡沙漠 (177,39) 通往菲利亚，冰霜之城 (213,209) 通往尼克斯湖，洛伦市场 (227,57) 通往迷宫入口。三个入口都有回程。
- 阿卡伦 (52,162) 通往德班特，(66,218) 通往乌鲁克，(90,182) 通往纳尔斯。阿卡伦Ⅱ的 (52,162) 连接德班特Ⅱ。阿卡伦、乌鲁克、纳尔斯、菲利亚、尼克斯湖和黑暗沼泽也保留场内传送。
- 里图独立编号，原图场景和传送门保持原状。离开里图可用 M 菜单。

共 60 个供体场景入口，另加迷宫入口内的两个互通点。S6 客户端按 512 行读门表，运行服原有 500、501 号门继续保留。导出时对冲突或超界的门重新编号，入口和目标同时改。服务端 Gate.txt 行尾标注供体门号。S13 冰霜之城的原入口 (208–211,219–221) 在 S6 墙内，改为 (212–215,209–210)。尼克斯湖 530 号回程去掉与去程重叠的 x=62 一列。

阿卡伦Ⅱ和德班特Ⅱ分别复用第一张的场景和碰撞，角色、怪物和门独立。迷宫入口的两块安全区原本互不相通，从 (237,57) 进入第二间，从 (233,237) 返回。第二间东边留有小片猎区。试炼之地按普通地图开放。未引入赛事、迷宫实例、四转任务和专属首领脚本。怪物使用 S6 原有类型，刷点参考供体狩猎分布。供体中只有引擎效果编号而没有对应模型文件的物件在导出时跳过。

## 修改配置

|文件|用途|
|---|---|
|SCFData/SCF_Common.ini|在 [Terrains] 下指定 Map124 对应的属性文件，在 [CustomWorlds] 下指定 Map124 的重生门号。两个值都有效才开放该图。|
|data/Terrains/Terrain125.att|地图 124 的 256×256 单字节碰撞表。文件编号始终为地图 ID 加一。|
|data/Gate_Settings/Gate.txt|字段依次为门号、类型、地图、起点 XY、终点 XY、目标门、方向、等级。类型 1 为触发区，重生门必须是同图且目标为 0。|
|data/lang/kor/MoveReq(kor).txt 和 data/Gate_Settings/MoveLevel.txt|M 菜单的编号、名称、费用、等级、门和落点等级。改动时同步客户端两张 MoveReq BMD。|
|SCFData/SCFBots/SCF_BotWarper.txt|第 1 段放 Bot，第 3 段指定落点。支持 0 至 63 号，名称用 CP936，最多十字节。|
|data/Monsters/MonsterSetBase.txt|第 0 段是定点 NPC，第 1 段是矩形群怪。刷怪矩形右上界不含在内，避开安全区和阻挡格。|
|客户端 Data/Local/CustomWorlds.ini|UTF-8，每段为地图 ID。NameChn 和 NameEng 控制地图文字，Music 指定 Data/Music 下的文件名。|
|客户端 Data/Local/Chn/ImgsMapName 和 Eng/ImgsMapName|MapName_124.ozt 等 166×90 透明进图标题。改字后需同步标题图片和菜单。|

例如，单独为里·冰风谷更换背景音乐时，将文件放在客户端 Data/Music 下，再编辑下面这一段。

~~~ini
[125]
NameChn=里·冰风谷
NameEng=Inner Devias
Music=Devias.mp3
~~~

使用不含路径的 ASCII 文件名，推荐 MP3。留空或文件不存在时静音。重启客户端后读取。客户端原有音乐开关保持有效。可用里·勇者大陆与里·冰风谷来回切换、回到原图、返回选角三步检查启停。

## 重建和验收

在 ProjectTT 工作区根目录使用 64 位 Python 3.10+、Pillow、7-Zip、VS 2022 C++ Build Tools 和 Windows SDK。先关闭客户端，确认两台本地测试服没有玩家在线。S8 源文件默认在当前用户的 Downloads/MUS8，S13 来源为 PriorClientServer 中的压缩包。可通过 --s8、--s13、--seven-zip 指定路径。

~~~powershell
python TTBuild/client104d/extract_world_sources.py
python TTBuild/client104d/tests/verify_world_crypto.py
python TTBuild/client104d/import_worlds.py --install
python TTBuild/client104d/install.py --language Chn
.\GameServer\Build.ps1 -Variant Both
.\GameServer\Tests\Test-CustomWorlds.ps1
.\GameServer\Tests\Test-CustomWorlds.ps1 -ConfigRoot .\TTBuild\runtime\server -NormalServerCode 1
python TTBuild/client104d/import_worlds.py --verify
python TTBuild/client104d/tests/verify_custom_worlds.py TTBuild/runtime/client/Mu76573
.\GameServer\Deploy-Local.ps1 -Variant Both
~~~

导入脚本默认仅生成暂存目录。加 --install 才会备份并更新 ServerConfigs、运行服和 1.04D 客户端数据。备份路径打印在控制台，manifest.json 记录每个改动和旧文件位置。重建会重新生成 TT worlds begin/end 之间的记录，长期调整在 TTBuild/client104d/world_data.py 中维护。区块外的原有 Bot、传送门和其他配置会保留。客户端已有音乐配置会继续使用。

命令行测试会执行两种 GS 的地图注册和分线路由、场景传送、死亡重生、M 菜单、Bot 交易和召回、NPC 与怪物创建。客户端验证会读取中英文标题、地形和模型，模拟音乐切换。它们不能替代登录后查看画面和试听音乐。
