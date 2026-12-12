#pragma once
#include <windows.h>
#include <string>

class DSurface;

// 把国策树直接画进游戏的绘制管线（GScreenClass::Render 的 DoBlit 之后），
// 这样内容属于游戏帧，N 卡回放/录像能录到。
class GameOverlay
{
public:
    static GameOverlay& Instance();

    void Toggle();
    void Close() { m_visible = false; }
    bool IsVisible() const { return m_visible; }

    // 在游戏渲染管线中绘制
    void Paint(DSurface* ds);

    // 设置游戏窗口（用于把鼠标屏幕坐标转成客户区坐标）
    void SetGameWindow(HWND hwnd) { m_gameHwnd = hwnd; }

    // 左键点击（开始/继续），返回 true 表示已消费
    bool HandleClick(int x, int y);

    // 右键点击（暂停/取消进行中的国策），返回 true 表示已消费
    bool HandleRightClick(int x, int y);

    // 右键拖动国策树
    void BeginDrag(int x, int y);
    void UpdateDrag(int x, int y);
    bool EndDrag();   // 返回 true = 只是点击，没有发生拖动
    bool IsDragging() const { return m_dragging; }

private:
    GameOverlay() = default;

    bool m_visible = false;
    HWND m_gameHwnd = nullptr;

    // 点击国策后、等待按钮确认的节点 ID
    std::string m_pendingNode;

    // 节点区域平移（右键拖动）
    int m_offsetX = 0;
    int m_offsetY = 0;
    bool m_dragging = false;
    bool m_dragMoved = false;
    int m_dragStartX = 0;
    int m_dragStartY = 0;
    int m_dragStartOffsetX = 0;
    int m_dragStartOffsetY = 0;
};
