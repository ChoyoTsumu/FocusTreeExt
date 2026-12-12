# FocusTreeExt —— RA2/YR 国策树扩展 DLL

在《红色警戒2：尤里的复仇》里加入类似 HOI4 的**国策树**系统：

- 游戏内顶部按钮打开半透明国策面板
- 点击国策后按**游戏时间**推进进度，显示百分比和像素方格进度条
- 国策可以有前置链、多前置、互斥（对立）、阵营限制、建筑/单位前提
- 完成时通过 Phobos 的 `LimboDelivery` 创建离场建筑（假建筑），由假建筑授予真正的超武
- 支持 CSF 字符串表、PCX 图标、`§` 颜色代码、悬停注释
- 进行中的国策可以暂停、继续、撤销、切换

特点：

- 不修改 `gamemd.exe`
- 不修改 Phobos / Ares 源码
- 国策树用游戏自己的 `DSurface` 绘制，属于游戏帧，**N 卡回放/录像能录到**
- 状态只存内存，每次启动游戏重新开始

---

## 功能清单

### 界面

| 功能 | 说明 |
|---|---|
| 游戏内绘制 | `DSurface::Composite` + 游戏 `DoBlit` 合成，可被录像 |
| 顶部按钮 | 收缩态「国策 Focus」/ 展开态「关闭」，同位置切换 |
| 半透明面板 | `FillRectTrans`，游戏画面可透出 |
| 节点线框 | 背景半透明深色，边框按状态着色 |
| 状态颜色 | 绿=完成、白=可开始、黄=前置完成、红=锁定/对立/缺建筑、蓝=进行中 |
| 像素进度条 | 10 个方格逐格点亮，贴近 RA2 风格 |
| 连线 | 前置用实线（颜色跟随目标），互斥用红色虚线 + 中点 X |
| 自动布局 | 按前置层级竖式排列，忽略手写坐标 |
| 右键拖动 | 平移节点区域 |
| PCX 图标 | `Icon=xxx.pcx`，支持 mix，自己解码 |
| 悬停注释 | 黑底白框，多行自适应；显示描述 + 条件 + 互斥 |
| 文字颜色 | 默认白色，支持 `§` / `&` 颜色代码 |
| CSF 字符串 | `Name:` / `TXT_` 键自动从 `ra2md.csf` 查文本 |

### 条件

| 条件 | INI 键 | 说明 |
|---|---|---|
| 前置国策 | `Prerequisite=` | 逗号分隔，**全部完成**才可进行 |
| 对立国策 | `Opposite=` | 逗号分隔，**任一完成**后本节点永久锁定 |
| 阵营限制 | `House=` | 逗号分隔 `HouseTypeClass::ID`，空=所有阵营 |
| 建筑/单位 | `build.Prerequisite=` | 逗号分隔注册名，拥有**至少一个**才可进行 |

### 交互

| 场景 | 按钮 |
|---|---|
| 未进行（无进行中） | 执行 / 取消 |
| 未进行（有进行中） | 切换 / 取消 |
| 进行中（未暂停） | 暂停 / 撤销 |
| 进行中（已暂停） | 继续 / 撤销 |
| 已完成 | 无反应 |
| 点空白 | 关闭弹窗 |

- **执行**：开始计时
- **暂停**：保留进度，停止推进
- **继续**：恢复推进
- **撤销**（红色按钮）：进度归零，解除进行状态，对立国策恢复可选
- **切换**：放弃当前国策，新国策从 0 开始
- **取消**：关闭弹窗

### 动态联动

- 进行中若失去 `build.Prerequisite`（建筑被摧毁/卖掉）→ **自动撤销**
- 已完成的国策不再检查建筑，永久有效

---

## 目录结构

```
FocusTreeExt/
├─ FocusTreeExt.sln
├─ FocusTreeExt.vcxproj
├─ config/
│  └─ FocusTree.ini          ; 国策树配置示例
├─ src/
│  ├─ dllmain.cpp            ; DllMain + Syringe Hook + 窗口子类化 + 渲染 Hook
│  ├─ GameBridge.h/.cpp      ; 与游戏交互（超武、帧计数、阵营、建筑检查、UIName）
│  ├─ GameOverlay.h/.cpp     ; 游戏内绘制（按钮/面板/节点/连线/进度/注释/图标）
│  ├─ FocusTreeData.h/.cpp   ; 解析 FocusTree.ini + 自动布局
│  ├─ FocusTreeState.h/.cpp  ; 完成状态 + 进度 + 暂停
│  ├─ PcxLoader.h/.cpp       ; PCX 解码（8 位 256 色 / 24 位）
│  ├─ CsfLoader.h/.cpp       ; CSF 字符串表加载与解析
│  ├─ EffectQueue.h/.cpp     ; 跨线程效果队列
│  ├─ FocusTreeWindow.h/.cpp ; 旧版独立窗口（默认隐藏，保留备用）
│  ├─ StringUtil.h/.cpp      ; UTF-8/UTF-16 转换 + § 颜色代码解析
│  └─ Log.h/.cpp             ; focustree.log
└─ third_party/
   ├─ YRpp/                  ; YRpp 头文件
   └─ Phobos/                ; Phobos 源码（仅参考，不参与编译）
```

---

## 架构

### 运行时链路

```
玩家点击国策 → 弹出「执行/取消」
    ↓ 点执行
FocusTreeState：记录 Unsorted::CurrentFrame 作为起点
    ↓ （游戏时间到达 UnlockTime * 15 帧）
完成 → EffectQueue 入队桥梁超武 ID
    ↓ （WM_TIMER，游戏线程）
GameBridge::ProcessEffectQueue
    ↓
SuperClass::Grant + RechargeTimer=0 + SetReadiness + Launch
    ↓
桥梁超武释放（SW.AutoFire=yes、SW.Shots=1 的隐藏超武）
    ↓
Phobos LimboDelivery：在离场创建 FOCUS_VOID_*（假建筑）
    ↓
假建筑 SuperWeapon= 授予真超武
    ↓
侧边栏出现真超武按钮，玩家自己选时机释放
```

### 为什么用「假建筑」

超武在原版里必须由建筑授予（建筑的 `SuperWeapon=` 字段），没有建筑就会被游戏撤销。

用 `LimboDelivery` 在离场创建「假建筑」：

- 不在地图上、不可攻击、不可选中
- 不占格子、不受任何地图威胁
- 只用它的 `SuperWeapon=` 字段授予真超武

这样国策未完成时真超武**根本不存在**，侧边栏不会出现 0% 空按钮。

### 关键 Hook

| 地址 | 用途 |
|---|---|
| `0x52CAE9` | Syringe 初始化入口 |
| `0x4F4589` | `GScreenClass::Render` 内部，画 `Composite`（与 Phobos 字幕同点） |

> 不要直接画 `Primary`：会在 `Render` 的条件分支里丢帧导致闪烁，CnC-DDraw 下可能崩溃。

### 时间来源

```cpp
Unsorted::CurrentFrame   // 0xA8ED84，游戏逻辑帧
```

- 游戏暂停时不递增 → 进度暂停
- 游戏加速时递增更快 → 进度加速
- `UnlockTime` 单位是秒，内部按 `15 帧/秒` 换算

---

## 编译

- Visual Studio 2022 / 2026，平台 `Win32`，配置 `Release`
- 平台工具集用 `$(DefaultPlatformToolset)`
- 预处理器需包含 `USE_YRPP;SYR_VER=2`
- 源码统一 UTF-8 with BOM，编译加 `/utf-8`

产物：`FocusTreeExt.dll`

### 依赖

| 目录 | 说明 |
|---|---|
| `third_party/YRpp` | **编译必需**，YRpp 头文件（随仓库提供） |
| `third_party/Phobos` | 仅参考，不参与编译，已在 `.gitignore` 中忽略（100MB+） |

运行环境需要：

- Ares 3.0+
- Phobos（需要 `LimboDelivery` 功能）
- Syringe / CnCNet 客户端注入

---

## 部署

1. `FocusTreeExt.dll` 放到游戏根目录（与 `gamemd.exe` 同级）
2. `FocusTree.ini` 放到同一目录
3. 用 Syringe / CnCNet 客户端启动
4. 进游戏后顶部中间出现「国策 Focus」按钮

日志：`focustree.log` 与 DLL 同目录。

---

## 游戏内操作

| 操作 | 效果 |
|---|---|
| 点击顶部「国策 Focus」 | 展开国策树 |
| 点击「关闭」 | 收回按钮 |
| 左键点国策 | 弹出对应按钮（见上表） |
| 右键拖动 | 平移节点区域 |
| 悬停节点 | 显示描述 + 条件 + 互斥 |
| 点空白 | 关闭弹窗 |

节点状态颜色：

| 颜色 | 含义 |
|---|---|
| 绿 | 已完成 |
| 白 | 无前置，可开始 |
| 黄 | 前置已完成 |
| 红 | 锁定（前置未完成 / 对立已选 / 缺少建筑） |
| 蓝 | 进行中 |

---

## FocusTree.ini 字段

```ini
[FocusTree]
NodeCount=4                 ; 节点总数
Node0=Focus_ArmorUpgrade    ; 节点 ID 列表
Width=900                   ; 预留
Height=600                  ; 预留

[Focus_ArmorUpgrade]        ; 每个节点一个 section，section 名 = 节点 ID
Name=§6装甲强化             ; 显示名；支持 CSF 键（Name:/TXT_）和 § / & 颜色代码
Introduction=解锁装甲…      ; 鼠标悬停注释（多行自适应；也支持 CSF 键）
Icon=ARMOR.PCX              ; 图标：带 .pcx 走 PCX，否则按 SHP（不带扩展名）

Prerequisite=               ; 前置国策：逗号分隔，全部完成才可点
Opposite=Focus_IndustryUpgrade  ; 对立国策：逗号分隔，任一完成后本节点锁定
House=Americans,Soviet      ; 阵营限制：HouseTypeClass::ID，逗号分隔，空 = 所有阵营
build.Prerequisite=GAPOWR   ; 建筑/单位前提：逗号分隔注册名，拥有至少一个才可进行

RewardSuperWeapon=FOCUS_ARMOR_BRIDGE  ; 完成后发放的桥梁超武 ID
UnlockTime=30               ; 完成所需游戏秒数，0 = 立即完成
```

> `PositionX/PositionY` 已废弃：位置由前置关系自动计算（竖式布局）。

### 示例：完整条件

```ini
[Focus_NukeUnlock]
Name=核打击授权
Introduction=获得战术核打击授权，可对敌方基地实施毁灭打击。
Icon=NUKE.PCX
Prerequisite=Focus_RadarUpgrade,Focus_ArmorUpgrade   ; 需要两个前置
Opposite=Focus_IndustryUpgrade                       ; 与工业强化互斥
House=Americans,Soviet,YuriCountry                   ; 只在这三个阵营显示
build.Prerequisite=GAPOWR,GATECH                     ; 还需要发电厂 + 科技中心
RewardSuperWeapon=FOCUS_NUKE_BRIDGE
UnlockTime=60
```

---

## CSF 字符串表

DLL 启动时加载 `ra2md.csf`（失败则 `ra2.csf`），支持两种用法：

**1. INI 文本写 CSF 键**

```ini
[Focus_ArmorUpgrade]
Name=Name:GAPOWR
Introduction=TXT_FOCUS_ARMOR
```

以 `Name:` 或 `TXT_` 开头的文本会查 CSF，查不到则原样显示。

**2. 建筑/单位前提自动翻译**

`build.Prerequisite=GAPOWR` 的悬停注释会显示该建筑类型的 `UIName`（CSF 翻译），而不是注册名。

---

## rulesmd.ini 配置

每个国策需要三样东西：

1. **桥梁超武**（不显示，只负责触发 `LimboDelivery`）
2. **假建筑**（离场建筑，`SuperWeapon=` 授予真超武）
3. **真超武**（正常显示，玩家使用）

完整示例见文末 [附录：完整配置示例](#附录完整配置示例)。

---

## 已知限制

- 状态只存内存，重启游戏清空；游戏内换局不会自动重置
- SHP 图标加载成功但绘制不出来（调色板/绘制参数问题），目前用 PCX
- 与 Phobos 共用 `0x4F4589`，Syringe 链式调用兼容
- 节点名称过长会超出线框（未做自动截断）
- CSF 解析按标准 4 字节 label；如果 RA2 的 CSF 用变长 label 会读不到

---

## 日志排查

```
FocusTreeData: loaded node 'xxx' ... prereq=N opposite=N house=N build=N
FocusTreeData: layout 'xxx' depth=D -> (X,Y)
CsfLoader: loaded 'ra2md.csf', N strings
GameOverlay: player house = 'Huaxia'
GameOverlay: pending 'xxx' / started / paused / resumed / revoked / switched
HasBuildingOrUnit: building 'GAPOWR' count=N
FocusTreeState: progress complete 'xxx'
GameBridge: SuperWeapon 'FOCUS_XXX' granted+launched
```

排查顺序：

1. `DEFINE_HOOK FocusTree_Init triggered` → DLL 是否注入
2. `loaded N nodes` → INI 是否读到
3. `layout ... depth=` → 自动布局是否算对
4. `CsfLoader: loaded ...` → CSF 是否读到
5. `player house = ...` → 阵营 ID
6. `HasBuildingOrUnit: ... count=` → 建筑条件判断
7. `pending/started/...` → 按钮交互
8. `granted+launched` → 超武是否发放
9. 侧边栏出现真超武 → `LimboDelivery` 是否生效

---

# 附录：完整配置示例

以下示例对应「装甲强化」一个国策，其它国策照抄改 ID 即可。

## 1. FocusTree.ini

```ini
; ============================================================
; 国策树配置
; ============================================================

[FocusTree]
NodeCount=4
Node0=Focus_ArmorUpgrade
Node1=Focus_RadarUpgrade
Node2=Focus_NukeUnlock
Node3=Focus_IndustryUpgrade

; ------------------------------------------------------------
; 装甲强化：无前置，与工业强化互斥，需要发电厂
; ------------------------------------------------------------
[Focus_ArmorUpgrade]
Name=§6装甲强化                                  ; §6 = 金色
Introduction=解锁装甲强化协议，提升全军防护能力。
Icon=ARMOR.PCX                                   ; PCX 图标（从 mix 或游戏目录加载）

Prerequisite=                                    ; 无前置
Opposite=Focus_IndustryUpgrade                   ; 选了它就不能选工业强化
House=                                           ; 所有阵营可见
build.Prerequisite=GAPOWR                        ; 需要至少 1 个发电厂

RewardSuperWeapon=FOCUS_ARMOR_BRIDGE             ; 完成后触发的桥梁超武
UnlockTime=30                                    ; 需要 30 游戏秒

; ------------------------------------------------------------
; 雷达升级：需要装甲强化
; ------------------------------------------------------------
[Focus_RadarUpgrade]
Name=雷达升级
Introduction=升级雷达系统，解锁全图扫描支援。
Icon=RADAR.PCX
Prerequisite=Focus_ArmorUpgrade
Opposite=
House=
build.Prerequisite=
RewardSuperWeapon=FOCUS_RADAR_BRIDGE
UnlockTime=45

; ------------------------------------------------------------
; 核打击授权：需要雷达升级 + 装甲强化（多前置示例）
; ------------------------------------------------------------
[Focus_NukeUnlock]
Name=核打击授权
Introduction=获得战术核打击授权，可对敌方基地实施毁灭打击。
Icon=NUKE.PCX
Prerequisite=Focus_RadarUpgrade,Focus_ArmorUpgrade
Opposite=
House=
build.Prerequisite=GAPOWR,GATECH
RewardSuperWeapon=FOCUS_NUKE_BRIDGE
UnlockTime=60

; ------------------------------------------------------------
; 工业强化：无前置，与装甲强化互斥
; ------------------------------------------------------------
[Focus_IndustryUpgrade]
Name=工业强化
Introduction=优化工业生产流程，提升资源与建造效率。
Icon=INDUSTRY.PCX
Prerequisite=
Opposite=Focus_ArmorUpgrade
House=
build.Prerequisite=
RewardSuperWeapon=FOCUS_INDUSTRY_BRIDGE
UnlockTime=30

; ------------------------------------------------------------
; 桥梁超武 -> 国策 映射（用于释放后隐藏/同步）
; key 是小写超武 ID，value 是国策 ID
; ------------------------------------------------------------
[SuperWeaponLinks]
FOCUS_ARMOR_BRIDGE=Focus_ArmorUpgrade
FOCUS_RADAR_BRIDGE=Focus_RadarUpgrade
FOCUS_NUKE_BRIDGE=Focus_NukeUnlock
FOCUS_INDUSTRY_BRIDGE=Focus_IndustryUpgrade
```

## 2. rulesmd.ini —— 桥梁超武

```ini
[SuperWeaponTypes]
; 注册到超武类型列表（编号接着现有列表往后排）
50=FOCUS_ARMOR_BRIDGE

[FOCUS_ARMOR_BRIDGE]
UIName=Name:Nuke
Name=Focus Bridge Armor
IsPowered=false                ; 不需要电力
RechargeTime=0.01              ; 充能极短：DLL 清零后立即满足条件
Action=Custom                  ; 自定义动作，不需要玩家选目标
SW.AlwaysGranted=yes           ; 一直存在于玩家超武列表
SW.AutoFire=yes                ; cameo 默认隐藏（旧版 Ares/Phobos 靠这个隐藏）
SW.Shots=1                     ; 只能释放一次，防止循环投放
SW.ShowCameo=no                ; 显式不显示（新版 Phobos 生效）
LimboDelivery.Types=FOCUS_VOID_ARMOR   ; 释放时创建假建筑
LimboDelivery.IDs=1001                 ; 假建筑 ID（给 LimboKill 用，可任意）
```

**必须项与可选项**

| 键 | 必须 | 作用 |
|---|---|---|
| `SW.AlwaysGranted=yes` | ✅ | 让超武一直存在于玩家超武列表 |
| `SW.AutoFire=yes` | ✅ | 旧版 Ares/Phobos 靠它隐藏 cameo |
| `SW.Shots=1` | ✅ | 只释放一次，防止循环投放 |
| `LimboDelivery.Types=` | ✅ | 释放时创建假建筑 |
| `SW.ShowCameo=no` | 可选 | 新版 Phobos 生效，双保险 |
| `RechargeTime=0.01` | 可选 | DLL 会清零，写多少都行 |
| `LimboDelivery.IDs=` | 可选 | 只有 LimboKill 需要 |

> 这四项是“最小可工作配置”：少任何一项，真超武都不会出现在侧边栏。

## 3. rulesmd.ini —— 假建筑（离场建筑）

```ini
[BuildingTypes]
; 注册到建筑类型列表（编号接着现有列表往后排）
492=FOCUS_VOID_ARMOR

[FOCUS_VOID_ARMOR]
UIName=Name:GACNST             ; 复用已有 CSF 字符串
Name=Focus Void Armor          ; 内部名
Image=GACNST                   ; 复用 GACNST 的图像（不在地图上，看不出来）
Foundation=1x1                 ; 占地尺寸
Height=1                       ; 高度
Bib=no                         ; 不生成水泥地
Occupier=no                    ; 不可驻军
SuperWeapon=FOCUS_ARMOR_BUFF   ; ← 关键：授予真超武
Strength=1000                  ; 生命值
Armor=none                     ; 护甲
TechLevel=-1                   ; 不出现在建造栏
Cost=0                         ; 造价
Power=0                        ; 耗电
KeepAlive=no                   ; 必须：Limbo 建筑要能被移除，否则游戏无法结束
LegalTarget=no                 ; 不可被攻击
Selectable=no                  ; 不可选中
Unsellable=yes                 ; 不可出售
```

## 4. rulesmd.ini —— 真超武

```ini
[SuperWeaponTypes]
46=FOCUS_ARMOR_BUFF

[FOCUS_ARMOR_BUFF]
UIName=Name:Nuke
Name=Focus Armor Buff
IsPowered=false
SidebarImage=NukeIcon          ; 侧边栏图标（可换成自定义 SHP）
RechargeTime=0.01              ; 获得后即可用
Type=GenericWarhead            ; Ares 超武类型：通用弹头
Action=Nuke                    ; 需要玩家选择目标
SW.Damage=1                    ; 伤害（示例，按需修改）
SW.Warhead=HE                  ; 弹头（示例）
Range=3                        ; 施法距离
SW.AllowPlayer=yes             ; 玩家可用
SW.AllowAI=no                  ; AI 不可用
```

## 5. 完整链路回顾

```
点击「装甲强化」→ [执行] [取消]
  → 点执行，开始 30 秒计时
  → （中途可暂停/继续/撤销/切换）
  → 30 秒后完成
  → DLL Grant + Launch FOCUS_ARMOR_BRIDGE
  → Phobos LimboDelivery 创建 FOCUS_VOID_ARMOR（离场，不可见）
  → 假建筑 SuperWeapon= 授予 FOCUS_ARMOR_BUFF
  → 侧边栏出现「Focus Armor Buff」按钮
  → 玩家点击并选择目标释放
```

## 6. 关键坑

| 现象 | 原因 | 解决 |
|---|---|---|
| 桥梁超武出现在侧边栏 | 旧版 Phobos 的 `SW.ShowCameo` 与 `SW.AutoFire` 未解耦 | `SW.AutoFire=yes` 让它默认隐藏 |
| `AutoFire` 不自动释放 | `Action=Custom` 的超武不会被自动开火 | DLL 显式调用 `Launch()` |
| 释放后反复创建建筑 | 超武会重新充能 | `SW.Shots=1` |
| 游戏无法结束 | 假建筑不可移除 | `KeepAlive=no` |
| 真超武不显示 | 假建筑没建成 / `SuperWeapon=` 写错 | 看 `focustree.log` 的 `granted+launched` |
| 红框但显示「可开始」 | 副标题没检查建筑前提 | 已修：缺建筑显示「缺少建筑」 |
| 展开基地车就解锁 | `CountOwnedNow` 含建造中 | 已改用 `CountOwnedAndPresent` |

---

## 许可证

MIT License，见 [LICENSE](LICENSE)。
