#pragma once
#include <windows.h>

// 前向声明：FocusNode 定义在 FocusTreeData.h
struct FocusNode;

// 国策树覆盖层窗口。
// 独立 Win32 窗口，不依赖游戏的 DirectDraw 渲染路径。
// 两种形态：
//   收缩态：屏幕左上角一个灰色小按钮，点击展开
//   展开态：覆盖游戏客户区，显示完整国策树
class FocusTreeWindow
{
public:
    static FocusTreeWindow& Instance();

    bool Create(HWND gameHwnd);
    void Destroy();

    // 显示为左上角小按钮
    void ShowCollapsed();
    // 展开为国策树
    void ShowExpanded();
    // 在两种形态间切换
    void Toggle();

    bool IsVisible() const { return m_visible; }
    bool IsExpanded() const { return m_expanded; }

    // 跟随游戏窗口移动/缩放
    void SyncBounds();

    // 强制重绘（状态被外部清空时调用）
    void Refresh();

private:
    FocusTreeWindow() = default;

    static LRESULT CALLBACK WndProc(HWND, UINT, WPARAM, LPARAM);
    LRESULT HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam);

    void ApplyLayout();
    void OnPaint(HDC hdc);
    void PaintLauncher(HDC hdc);
    void PaintTree(HDC hdc);
    void OnLButtonDown(int x, int y);
    void DrawNode(HDC hdc, const FocusNode& node, int x, int y, int w, int h);
    void DrawConnections(HDC hdc);

    HWND m_hwnd = nullptr;
    HWND m_gameHwnd = nullptr;
    bool m_visible = false;
    bool m_expanded = false;
};
