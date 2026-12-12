#include "GameBridge.h"
#include "EffectQueue.h"
#include "FocusTreeData.h"
#include "FocusTreeState.h"
#include "StringUtil.h"
#include "Log.h"

#include <cstring>

#ifdef USE_YRPP
// ============================================================
// 有 YRpp / Phobos 环境时的实现
// 要求：
//   1. 项目包含 YRpp 头文件路径（third_party/YRpp）
//   2. 链接 SyringeEx.lib
//   3. 在项目属性里定义 USE_YRPP
// ============================================================
#include <YRpp.h>
#include <HouseClass.h>
#include <ScenarioClass.h>
#include <SuperClass.h>
#include <SuperWeaponTypeClass.h>
#include <BuildingTypeClass.h>
#include <UnitTypeClass.h>
#include <InfantryTypeClass.h>

#include <set>
#include <map>

// 已经触发过的桥梁超武，防止 Sync 重复 Grant 导致反复 LimboDelivery
static std::set<std::string> g_triggeredBridges;

GameBridge& GameBridge::Instance()
{
    static GameBridge inst;
    return inst;
}

HWND GameBridge::FindGameWindow()
{
    DWORD pid = GetCurrentProcessId();
    HWND h = nullptr;
    HWND found = nullptr;

    while ((h = FindWindowExA(nullptr, h, nullptr, nullptr)) != nullptr)
    {
        DWORD wndPid = 0;
        GetWindowThreadProcessId(h, &wndPid);
        if (wndPid != pid || !IsWindowVisible(h))
            continue;

        char title[256] = { 0 };
        GetWindowTextA(h, title, sizeof(title));

        // 跳过 CnC-DDraw 的代理窗口
        if (strstr(title, "D3DProxyWindow") != nullptr)
            continue;

        found = h;
    }

    m_gameHwnd = found;
    Log("GameBridge: game window = %p", m_gameHwnd);
    return m_gameHwnd;
}

bool GameBridge::IsEscMenuOpen()
{
    // 单人模式下打开 ESC 菜单时游戏暂停；多人模式可能不暂停，作为近似判断。
    // 如需精确检测 Cancel 对话框，可另外 Hook 对话框的创建/销毁。
    if (!ScenarioClass::Instance)
        return false;

    return ScenarioClass::Instance->IsGamePaused;
}

// 在玩家已拥有的超武实例中查找指定类型
static SuperClass* FindHouseSuper(HouseClass* pHouse, SuperWeaponTypeClass* pType)
{
    if (!pHouse || !pType)
        return nullptr;

    for (auto* pSuper : pHouse->Supers)
    {
        if (pSuper && pSuper->Type == pType)
            return pSuper;
    }

    // 兜底：全局超武数组里找该 House 的实例
    for (auto* pSuper : SuperClass::Array)
    {
        if (pSuper && pSuper->Owner == pHouse && pSuper->Type == pType)
            return pSuper;
    }

    return nullptr;
}

void GameBridge::GiveSuperWeapon(const std::string& superWeaponId)
{
    if (superWeaponId.empty())
        return;

    // 已经触发过的桥梁超武不再重复触发
    if (g_triggeredBridges.count(superWeaponId) != 0)
    {
        Log("GameBridge: '%s' already triggered, skip", superWeaponId.c_str());
        return;
    }

    auto* pType = SuperWeaponTypeClass::Find(superWeaponId.c_str());
    if (!pType)
    {
        Log("GameBridge: SuperWeaponType '%s' not found in rulesmd.ini",
            superWeaponId.c_str());
        return;
    }

    auto* pHouse = HouseClass::CurrentPlayer;
    if (!pHouse)
    {
        Log("GameBridge: no CurrentPlayer, cannot grant '%s'", superWeaponId.c_str());
        return;
    }

    SuperClass* pSuper = FindHouseSuper(pHouse, pType);
    if (!pSuper)
    {
        Log("GameBridge: no SuperClass instance for '%s' on this house",
            superWeaponId.c_str());
        return;
    }

    // 未授予则授予（一次性、播 EVA 公告、不挂起）
    if (!pSuper->IsPresent)
    {
        const bool granted = pSuper->Grant(true, true, false);
        Log("GameBridge: Grant('%s') returned %d", superWeaponId.c_str(), (int)granted);
    }
    else
    {
        Log("GameBridge: '%s' already present, refreshing charge", superWeaponId.c_str());
    }

    // 立即充能并置为可用
    pSuper->RechargeTimer.TimeLeft = 0;
    pSuper->SetReadiness(true);

    // 直接发射一次（AutoFire 对 Action=Custom 不一定自动触发，
    // 由 DLL 显式 Launch 更可靠）。LimboDelivery 的坐标无关，传 {0,0}。
    CellStruct target = { 0, 0 };
    pSuper->Launch(target, true);

    g_triggeredBridges.insert(superWeaponId);

    Log("GameBridge: SuperWeapon '%s' granted+launched (Present=%d Ready=%d)",
        superWeaponId.c_str(), (int)pSuper->IsPresent, (int)pSuper->IsReady);
}

void GameBridge::InstallMainLoopHook()
{
    // 不 Hook 游戏地址，避免与 Phobos/Ares 已有的 Hook 冲突。
    // 效果队列由 dllmain 中的 SetTimer(WM_TIMER) 在游戏线程消息泵中消费。
    Log("GameBridge: effect queue consumer = SetTimer/ WM_TIMER");
}

void GameBridge::ProcessEffectQueue()
{
    std::string swId;
    while (EffectQueue::Instance().Pop(swId))
    {
        GiveSuperWeapon(swId);
    }
}

void GameBridge::SyncFocusSuperWeapons()
{
    auto* pHouse = HouseClass::CurrentPlayer;
    if (!pHouse)
        return;

    const auto& links = FocusTreeData::Instance().SuperWeaponLinks();
    for (const auto& kv : links)
    {
        const std::string& swId    = kv.first;   // 小写
        const std::string& focusId = kv.second;

        // 已触发过的桥梁超武不再维护，避免重复 Grant/Launch
        if (g_triggeredBridges.count(swId) != 0)
            continue;

        auto* pType = SuperWeaponTypeClass::Find(swId.c_str());
        if (!pType)
            continue;

        SuperClass* pSuper = FindHouseSuper(pHouse, pType);
        if (!pSuper)
            continue;

        const bool completed = FocusTreeState::Instance().IsCompleted(focusId);

        if (completed && !pSuper->IsPresent)
        {
            pSuper->Grant(true, true, false);
            pSuper->RechargeTimer.TimeLeft = 0;
            pSuper->SetReadiness(true);
            Log("SyncSW: grant '%s' (focus '%s' completed)",
                swId.c_str(), focusId.c_str());
        }
        else if (!completed && pSuper->IsPresent)
        {
            pSuper->Lose();
            Log("SyncSW: lose '%s' (focus '%s' not completed)",
                swId.c_str(), focusId.c_str());
        }
    }
}

int GameBridge::GetScenarioUniqueId()
{
    if (!ScenarioClass::Instance)
        return 0;

    return ScenarioClass::Instance->UniqueID;
}

void* GameBridge::GetScenarioPtr()
{
    return ScenarioClass::Instance;
}

long GameBridge::GetGameFrame()
{
    return (long)Unsorted::CurrentFrame;
}

std::string GameBridge::GetPlayerHouseId()
{
    auto* pHouse = HouseClass::CurrentPlayer;
    if (!pHouse || !pHouse->Type)
        return "";

    return pHouse->Type->ID;
}

bool GameBridge::HasBuildingOrUnit(const std::string& typeId)
{
    auto* pHouse = HouseClass::CurrentPlayer;
    if (!pHouse || typeId.empty())
        return false;

    // 只在数量变化时打日志，避免每帧刷屏
    static std::map<std::string, int> s_lastCount;

    auto logCount = [&](const char* kind, int count)
    {
        // key 带上 kind，避免 building/unit/infantry 交替触发
        std::string key = typeId + "|" + kind;

        auto it = s_lastCount.find(key);
        if (it == s_lastCount.end() || it->second != count)
        {
            Log("HasBuildingOrUnit: %s '%s' count=%d", kind, typeId.c_str(), count);
            s_lastCount[key] = count;
        }
    };

    // 建筑（CountOwnedAndPresent：只统计已建成/激活的，不含建造中）
    if (auto* pType = BuildingTypeClass::Find(typeId.c_str()))
    {
        int count = pHouse->CountOwnedAndPresent(pType);
        logCount("building", count);
        if (count > 0)
            return true;
    }
    else
    {
        logCount("building(not found)", -1);
    }

    // 载具
    if (auto* pType = UnitTypeClass::Find(typeId.c_str()))
    {
        int count = pHouse->CountOwnedAndPresent(pType);
        logCount("unit", count);
        if (count > 0)
            return true;
    }
    else
    {
        logCount("unit(not found)", -1);
    }

    // 步兵
    if (auto* pType = InfantryTypeClass::Find(typeId.c_str()))
    {
        int count = pHouse->CountOwnedAndPresent(pType);
        logCount("infantry", count);
        if (count > 0)
            return true;
    }
    else
    {
        logCount("infantry(not found)", -1);
    }

    return false;
}

std::string GameBridge::GetTypeUIName(const std::string& typeId)
{
    if (auto* pType = BuildingTypeClass::Find(typeId.c_str()))
        return WideToUtf8(pType->UIName);

    if (auto* pType = UnitTypeClass::Find(typeId.c_str()))
        return WideToUtf8(pType->UIName);

    if (auto* pType = InfantryTypeClass::Find(typeId.c_str()))
        return WideToUtf8(pType->UIName);

    return typeId;
}

std::string GameBridge::GetScenarioFileName()
{
    if (!ScenarioClass::Instance)
        return "";

    return ToUtf8(std::string(ScenarioClass::Instance->FileName));
}

// ============================================================
// 注意：不要 Hook SuperClass::Grant（0x6CB560）并跳转 Lose。
// 该函数会被 HouseClass::AISupers 等 AI 逻辑调用，
// 强行跳转会破坏 IHCore/Ares 的超武状态机并导致访问违例。
// 国策门槛改为在侧边栏绘制前同步（见 dllmain 的 SidebarClass::Draw Hook）。
// ============================================================

#else
// ============================================================
// 无 YRpp 环境时的桩实现（用于单独调试 UI 与数据层）
// ============================================================

GameBridge& GameBridge::Instance()
{
    static GameBridge inst;
    return inst;
}

HWND GameBridge::FindGameWindow()
{
    DWORD pid = GetCurrentProcessId();
    HWND h = nullptr;
    HWND found = nullptr;

    while ((h = FindWindowExA(nullptr, h, nullptr, nullptr)) != nullptr)
    {
        DWORD wndPid = 0;
        GetWindowThreadProcessId(h, &wndPid);
        if (wndPid == pid && IsWindowVisible(h))
            found = h;
    }

    m_gameHwnd = found;
    Log("GameBridge(stub): game window = %p", m_gameHwnd);
    return m_gameHwnd;
}

bool GameBridge::IsEscMenuOpen()
{
    return false;
}

void GameBridge::GiveSuperWeapon(const std::string& superWeaponId)
{
    // 桩实现：只写日志，便于在没有游戏环境时验证完整链路
    Log("GameBridge(stub): GiveSuperWeapon('%s')", superWeaponId.c_str());
}

void GameBridge::InstallMainLoopHook()
{
    Log("GameBridge(stub): InstallMainLoopHook() - no-op");
}

void GameBridge::ProcessEffectQueue()
{
    std::string swId;
    while (EffectQueue::Instance().Pop(swId))
    {
        GiveSuperWeapon(swId);
    }
}

void GameBridge::SyncFocusSuperWeapons()
{
    // stub: no game objects available
}

int GameBridge::GetScenarioUniqueId()
{
    return 0;
}

void* GameBridge::GetScenarioPtr()
{
    return nullptr;
}

long GameBridge::GetGameFrame()
{
    // Stub 模式：用系统时间模拟约 15fps
    return (long)(GetTickCount64() / 66);
}

std::string GameBridge::GetPlayerHouseId()
{
    return "";
}

bool GameBridge::HasBuildingOrUnit(const std::string& typeId)
{
    (void)typeId;
    return false;
}

std::string GameBridge::GetTypeUIName(const std::string& typeId)
{
    return typeId;
}

std::string GameBridge::GetScenarioFileName()
{
    return "";
}

#endif
