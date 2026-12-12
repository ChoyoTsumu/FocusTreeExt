#pragma once
#include <string>
#include <windows.h>

// 与游戏引擎交互的抽象层。
// - 有 YRpp 环境时：GameBridge_YRpp.cpp 使用 YRpp 的类与 DEFINE_HOOK。
// - 无 YRpp 环境时：GameBridge_Stub.cpp 提供桩实现，便于单独调试 UI。
class GameBridge
{
public:
    static GameBridge& Instance();

    // 获取游戏主窗口（DLL 注入后调用一次）
    HWND FindGameWindow();

    // 当前是否处于 ESC 菜单/暂停菜单
    bool IsEscMenuOpen();

    // 给玩家发放一个超武（ID 来自 FocusTree.ini 的 RewardSuperWeapon）
    // 仅在游戏主循环的安全上下文中调用
    void GiveSuperWeapon(const std::string& superWeaponId);

    // 安装主循环 Hook：每帧消费 EffectQueue
    // YRpp 模式下用 DEFINE_HOOK；Stub 模式下为空实现
    void InstallMainLoopHook();

    // 消费 EffectQueue（由主循环 Hook 调用）
    void ProcessEffectQueue();

    // 按 [SuperWeaponLinks] 同步超武的显示状态：
    //   国策已完成 -> Grant（出现）
    //   国策未完成 -> Lose（隐藏）
    // 由 WM_TIMER 周期性调用。
    void SyncFocusSuperWeapons();

    // 当前战局的唯一 ID（ScenarioClass::UniqueID）。
    // 注意：这个值在游戏过程中会持续变化，不能用来判断“是否是同一局”。
    int GetScenarioUniqueId();

    // 当前 ScenarioClass 对象指针。切换地图/回主菜单时会变，用于检测“换局”。
    void* GetScenarioPtr();

    // 游戏逻辑帧计数（Unsorted::CurrentFrame）。
    // 暂停时不递增，用于国策进度计时。
    long GetGameFrame();

    // 当前玩家的阵营 ID（HouseTypeClass::ID，如 Americans / Soviet / YuriCountry）
    std::string GetPlayerHouseId();

    // 玩家是否拥有指定建筑/单位至少一个（注册名，如 GAPOWR）
    bool HasBuildingOrUnit(const std::string& typeId);

    // 取建筑/载具/步兵类型的 UIName（CSF 键，如 Name:GAPOWR）
    std::string GetTypeUIName(const std::string& typeId);

    // 当前场景文件名（ScenarioClass::FileName），用于日志排查。
    std::string GetScenarioFileName();

    // 当前是否已成功连接到游戏
    bool IsConnected() const { return m_gameHwnd != nullptr; }

private:
    GameBridge() = default;
    HWND m_gameHwnd = nullptr;
};
