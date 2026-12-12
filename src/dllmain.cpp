#include <windows.h>
#include <windowsx.h>
#include <string>

#include "Log.h"
#include "FocusTreeData.h"
#include "FocusTreeState.h"
#include "FocusTreeWindow.h"
#include "GameOverlay.h"
#include "CsfLoader.h"
#include "GameBridge.h"
#include "EffectQueue.h"

#ifdef USE_YRPP
#include <YRpp.h>
#include <Surface.h>
#endif

// ============================================================
// 全局状态
// ============================================================
static WNDPROC g_oldWndProc = nullptr;
static std::string g_dllDir;
static volatile LONG g_stopThreads = 0;

static void ResolveDllDir()
{
    char path[MAX_PATH] = { 0 };
    HMODULE hModule = nullptr;
    GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCSTR)&ResolveDllDir, &hModule);
    GetModuleFileNameA(hModule, path, MAX_PATH);

    char* slash = strrchr(path, '\\');
    if (slash) *(slash + 1) = '\0';
    g_dllDir = path;
}

static std::string PathJoin(const std::string& dir, const char* file)
{
    return dir + file;
}

// ============================================================
// 游戏窗口子类化：捕获 F10 热键 + 消费效果队列
// 使用 W 版本以兼容 Unicode 窗口
// ============================================================
static LRESULT CALLBACK FocusTreeWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    // 鼠标点击交给游戏内 overlay 处理：
    // 收缩态检测顶部按钮，展开态处理节点；返回 true 才吞掉，避免影响游戏操作。
    if (msg == WM_LBUTTONDOWN)
    {
        if (GameOverlay::Instance().HandleClick((short)LOWORD(lParam), (short)HIWORD(lParam)))
            return 0;
    }

    // 右键拖动国策树（国策过多时可以平移）
    if (msg == WM_RBUTTONDOWN && GameOverlay::Instance().IsVisible())
    {
        GameOverlay::Instance().BeginDrag((short)LOWORD(lParam), (short)HIWORD(lParam));
        return 0;
    }

    if (msg == WM_RBUTTONUP)
    {
        GameOverlay::Instance().EndDrag();
    }

    if (msg == WM_MOUSEMOVE && GameOverlay::Instance().IsDragging())
    {
        GameOverlay::Instance().UpdateDrag((short)LOWORD(lParam), (short)HIWORD(lParam));
        return 0;
    }

    // 定时器在游戏线程的消息泵中执行，是消费效果队列的安全上下文。
    // 不直接 Hook 游戏地址，避免与 Phobos/Ares 的 Hook 冲突。
    if (msg == WM_TIMER && wParam == 0xF0C5)
    {
        // 进行中的国策若失去建筑/单位前提（如建筑被摧毁），直接撤销
        for (const auto& n : FocusTreeData::Instance().Nodes())
        {
            if (!FocusTreeState::Instance().IsInProgress(n.id))
                continue;

            for (const auto& b : n.buildPrerequisites)
            {
                if (!GameBridge::Instance().HasBuildingOrUnit(b))
                {
                    Log("FocusTree: '%s' lost build prerequisite '%s', cancelled",
                        n.id.c_str(), b.c_str());

                    FocusTreeState::Instance().CancelProgress(n.id);
                    break;
                }
            }
        }

        // 推进国策进度；到 100% 的国策把奖励超武入队
        const int frame = (int)GameBridge::Instance().GetGameFrame();
        auto done = FocusTreeState::Instance().UpdateProgress(frame);

        for (const auto& id : done)
        {
            const FocusNode* node = FocusTreeData::Instance().FindNode(id);
            if (node && !node->rewardSuperWeapon.empty())
            {
                EffectQueue::Instance().PushGiveSuperWeapon(node->rewardSuperWeapon);
                Log("FocusTree: '%s' completed, queued '%s'",
                    id.c_str(), node->rewardSuperWeapon.c_str());
            }
        }

        // 按国策状态同步超武显示：未完成隐藏，完成则出现
        GameBridge::Instance().SyncFocusSuperWeapons();

        // 消费点击节点时入队的一次性奖励
        GameBridge::Instance().ProcessEffectQueue();
        return 0;
    }

    // 游戏窗口移动/缩放时，覆盖层跟随
    if (msg == WM_SIZE || msg == WM_MOVE || msg == WM_ACTIVATE)
    {
        if (FocusTreeWindow::Instance().IsVisible())
            FocusTreeWindow::Instance().SyncBounds();
    }

    return CallWindowProcW(g_oldWndProc, hwnd, msg, wParam, lParam);
}

// ============================================================
// UI 线程：创建覆盖层窗口并运行消息循环
// 注意：窗口必须和它的消息循环在同一个线程里。
// ============================================================
static DWORD WINAPI FocusTreeUIThread(LPVOID)
{
    // 等待游戏窗口出现
    HWND gameHwnd = nullptr;
    for (int i = 0; i < 200 && !g_stopThreads; ++i)
    {
        gameHwnd = GameBridge::Instance().FindGameWindow();
        if (gameHwnd)
            break;
        Sleep(100);
    }

    if (!gameHwnd || g_stopThreads)
    {
        Log("FocusTreeUIThread: game window not found");
        return 0;
    }

    if (!FocusTreeWindow::Instance().Create(gameHwnd))
    {
        Log("FocusTreeUIThread: failed to create overlay window");
        return 0;
    }

    // 国策树改为游戏内 DSurface 绘制（GameOverlay），
    // 独立窗口只保留用于子类化 + 定时器，不再显示。
    GameOverlay::Instance().SetGameWindow(gameHwnd);
    Log("FocusTreeUIThread: overlay window created (hidden); drawing happens in game surface");

    // 子类化游戏窗口（在 UI 线程里做也可以，窗口过程会被游戏线程调用）
    g_oldWndProc = (WNDPROC)SetWindowLongPtrW(
        gameHwnd, GWLP_WNDPROC, (LONG_PTR)FocusTreeWndProc);
    Log("FocusTreeUIThread: subclassed game window, oldProc=%p", g_oldWndProc);

    // 在游戏窗口上挂定时器：游戏线程的消息泵会以游戏线程身份触发 WM_TIMER，
    // 用它来消费效果队列，避免在 UI 回调里直接操作游戏对象。
    SetTimer(gameHwnd, 0xF0C5, 100, nullptr);
    Log("FocusTreeUIThread: effect queue timer installed (100ms)");

    // 消息循环
    MSG msg;
    while (!g_stopThreads && GetMessageA(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageA(&msg);
    }

    Log("FocusTreeUIThread: message loop exited");
    return 0;
}

// ============================================================
// 初始化
// ============================================================
static void InitFocusTree()
{
    LogInit();
    ResolveDllDir();

    Log("InitFocusTree: dllDir=%s", g_dllDir.c_str());

    // 1. 加载国策数据
    std::string iniPath = PathJoin(g_dllDir, "FocusTree.ini");
    if (!FocusTreeData::Instance().Load(iniPath))
    {
        Log("InitFocusTree: failed to load FocusTree.ini, aborting");
        return;
    }

    // 2. 加载 CSF 字符串表（用于 Name: / TXT_ 键和建筑 UIName 的显示文本）
    if (!CsfLoader::Instance().Load("ra2md.csf"))
        CsfLoader::Instance().Load("ra2.csf");

    // 3. 状态：只存内存，不读磁盘。
    //    这样每次 gamemd.exe 启动，国策状态天然为空；
    //    游戏内开始新场景时由 StartScenario Hook 清空。
    Log("InitFocusTree: focus state is memory-only (no persistence)");

    // 3. 启动 UI 线程（窗口 + 消息循环）
    CreateThread(nullptr, 0, FocusTreeUIThread, nullptr, 0, nullptr);

    // 4. 效果队列的消费由 UI 线程安装的 SetTimer(WM_TIMER) 负责
    GameBridge::Instance().InstallMainLoopHook();

    Log("InitFocusTree: ready. Launcher button drawn in game surface (top-left).");
}

// ============================================================
// 延迟初始化线程入口（避免在 DllMain / Hook 里直接做重活）
// 用普通函数而不是 lambda：x86 下 CreateThread 需要 __stdcall，
// lambda 默认 __cdecl，容易触发调用约定相关编译错误。
// ============================================================
static DWORD WINAPI InitThreadProcStub(LPVOID)
{
    Sleep(2000);
    InitFocusTree();
    return 0;
}

static DWORD WINAPI InitThreadProcSyringe(LPVOID)
{
    Sleep(1000);
    InitFocusTree();
    return 0;
}

// ============================================================
// DLL 入口
// ============================================================
BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        DisableThreadLibraryCalls(hModule);
#ifndef USE_YRPP
        // 无 Syringe 时（手动注入/测试），延迟后初始化
        CreateThread(nullptr, 0, InitThreadProcStub, nullptr, 0, nullptr);
#endif
    }
    else if (reason == DLL_PROCESS_DETACH)
    {
        InterlockedExchange(&g_stopThreads, 1);
        FocusTreeWindow::Instance().Destroy();
    }
    return TRUE;
}

#ifdef USE_YRPP
// ============================================================
// Syringe 入口（YRpp 模式）
// 0x52CAE9 是游戏初始化地址，未被 Phobos/Ares 占用。
// ============================================================
DEFINE_HOOK(0x52CAE9, FocusTree_Init, 0x5)
{
    LogInit();
    Log("DEFINE_HOOK FocusTree_Init triggered");
    CreateThread(nullptr, 0, InitThreadProcSyringe, nullptr, 0, nullptr);
    return 0;
}

// 注意：不再 Hook 0x683AB0（ScenarioClass::StartScenario）。
// 该函数入口是 sub esp, 0xEC（改写 ESP 的 6 字节指令），
// Syringe 的 trampoline 重放这类指令时可能导致栈错位，
// 在“读档 + 多人连接”路径上引发 IHCore 访问违例。
// 国策状态已改为纯内存：每次 gamemd.exe 启动天然为空，无需额外 Hook。

// ============================================================
// 侧边栏显示控制说明
//
// 尝试过的方案：
//   - Hook SuperClass::Grant 并跳转 Lose：会破坏 AISupers 的超武状态机，崩溃
//   - Hook SidebarClass::Draw / AddCameo 先 Sync：按钮已添加，Lose 不移除
//
// 现状：超武显示由 Ares/Phobos 内部逻辑控制（SW.ShowCameo 为类型级字段，
// 运行时不可改），DLL 只通过 WM_TIMER 定期同步 IsPresent，
// 不再额外 Hook 侧边栏函数，保证稳定。
// ============================================================

// ============================================================
// 游戏渲染管线：跟随 Phobos 字幕的绘制点
// 0x4F4589 = GScreenClass::Render 内部的 NewMessageListDraw（每帧必走）
// Phobos 的 MessageColumnClass::DrawAll 也挂在这里，画到 DSurface::Composite。
//
// 画到 Composite 后由游戏的 DoBlit 合成到 Primary，
// 避免我们直接改 Primary 导致的闪烁和 CnC-DDraw 崩溃。
// ============================================================
DEFINE_HOOK(0x4F4589, GScreen_NewMessageListDraw_FocusOverlay, 0x5)
{
    GameOverlay::Instance().Paint(DSurface::Composite);
    return 0;
}
#endif
