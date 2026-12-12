#include "FocusTreeWindow.h"
#include "FocusTreeData.h"
#include "FocusTreeState.h"
#include "EffectQueue.h"
#include "StringUtil.h"
#include "Log.h"

#include <windowsx.h>
#include <string>
#include <vector>

namespace
{
    const COLORREF kBackColor    = RGB(18, 20, 26);
    const COLORREF kTitleColor   = RGB(230, 230, 230);
    const COLORREF kNodeDone     = RGB(46, 160, 92);
    const COLORREF kNodeReady    = RGB(196, 162, 52);
    const COLORREF kNodeLocked   = RGB(88, 90, 96);
    const COLORREF kLineColor    = RGB(110, 110, 120);
    const COLORREF kTextColor    = RGB(240, 240, 240);
    const COLORREF kSubTextColor = RGB(170, 170, 180);

    // 收缩态按钮
    const COLORREF kLauncherBg     = RGB(96, 96, 100);
    const COLORREF kLauncherBorder = RGB(200, 200, 205);
    const COLORREF kLauncherText   = RGB(245, 245, 245);

    const int kNodeW = 150;
    const int kNodeH = 52;
    const int kTitleH = 40;
    const int kCloseSize = 28;

    const int kLauncherW = 110;
    const int kLauncherH = 30;
    const int kLauncherOffsetX = 8;
    const int kLauncherOffsetY = 8;

    struct NodeRect
    {
        const FocusNode* node;
        RECT rc;
    };

    std::vector<NodeRect> BuildNodeRects()
    {
        std::vector<NodeRect> out;
        for (const auto& n : FocusTreeData::Instance().Nodes())
        {
            NodeRect nr;
            nr.node = &n;
            nr.rc.left   = n.posX;
            nr.rc.top    = kTitleH + n.posY;
            nr.rc.right  = nr.rc.left + kNodeW;
            nr.rc.bottom = nr.rc.top + kNodeH;
            out.push_back(nr);
        }
        return out;
    }

    // 入参是 UTF-8，内部转宽字符后用 DrawTextW 绘制
    void DrawCenteredText(HDC hdc, const RECT& rc, const std::string& textUtf8,
                          COLORREF color, HFONT font)
    {
        std::wstring wtext = Utf8ToWide(textUtf8);

        HGDIOBJ oldFont = SelectObject(hdc, font);
        SetTextColor(hdc, color);
        SetBkMode(hdc, TRANSPARENT);

        RECT r = rc;
        DrawTextW(hdc, wtext.c_str(), -1, &r,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

        SelectObject(hdc, oldFont);
    }

    HFONT MakeFont(int height, int weight)
    {
        return CreateFontW(height, 0, 0, 0, weight, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei");
    }
}

FocusTreeWindow& FocusTreeWindow::Instance()
{
    static FocusTreeWindow inst;
    return inst;
}

bool FocusTreeWindow::Create(HWND gameHwnd)
{
    if (m_hwnd)
        return true;

    m_gameHwnd = gameHwnd;

    WNDCLASSEXA wc = { 0 };
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = &FocusTreeWindow::WndProc;
    wc.hInstance     = GetModuleHandleA(nullptr);
    wc.hCursor       = LoadCursorA(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = "FocusTreeExtWindowClass";

    RegisterClassExA(&wc);

    // NOACTIVATE：点击按钮不抢游戏焦点，游戏保持前台
    m_hwnd = CreateWindowExA(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        wc.lpszClassName,
        "FocusTree",
        WS_POPUP,
        0, 0, kLauncherW, kLauncherH,
        nullptr, nullptr, wc.hInstance, this);

    if (!m_hwnd)
    {
        Log("FocusTreeWindow: CreateWindowEx failed, err=%lu", GetLastError());
        return false;
    }

    Log("FocusTreeWindow: created hwnd=%p", m_hwnd);
    return true;
}

void FocusTreeWindow::Destroy()
{
    if (m_hwnd)
    {
        DestroyWindow(m_hwnd);
        m_hwnd = nullptr;
        m_visible = false;
        m_expanded = false;
        Log("FocusTreeWindow: destroyed");
    }
}

void FocusTreeWindow::ApplyLayout()
{
    if (!m_hwnd || !m_gameHwnd)
        return;

    if (IsIconic(m_gameHwnd) || !IsWindowVisible(m_gameHwnd))
        return;

    RECT client;
    GetClientRect(m_gameHwnd, &client);

    POINT tl = { client.left, client.top };
    ClientToScreen(m_gameHwnd, &tl);

    if (m_expanded)
    {
        SetWindowPos(m_hwnd, HWND_TOPMOST,
            tl.x, tl.y,
            client.right - client.left,
            client.bottom - client.top,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    else
    {
        SetWindowPos(m_hwnd, HWND_TOPMOST,
            tl.x + kLauncherOffsetX,
            tl.y + kLauncherOffsetY,
            kLauncherW, kLauncherH,
            SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
}

void FocusTreeWindow::SyncBounds()
{
    if (!m_visible)
        return;

    ApplyLayout();
}

void FocusTreeWindow::Refresh()
{
    if (m_hwnd)
        InvalidateRect(m_hwnd, nullptr, TRUE);
}

void FocusTreeWindow::ShowCollapsed()
{
    if (!m_hwnd)
        return;

    m_expanded = false;
    m_visible = true;
    ApplyLayout();
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    InvalidateRect(m_hwnd, nullptr, TRUE);
    Log("FocusTreeWindow: collapsed");
}

void FocusTreeWindow::ShowExpanded()
{
    if (!m_hwnd)
        return;

    m_expanded = true;
    m_visible = true;
    ApplyLayout();
    ShowWindow(m_hwnd, SW_SHOWNOACTIVATE);
    InvalidateRect(m_hwnd, nullptr, TRUE);
    Log("FocusTreeWindow: expanded");
}

void FocusTreeWindow::Toggle()
{
    if (m_expanded)
        ShowCollapsed();
    else
        ShowExpanded();
}

LRESULT CALLBACK FocusTreeWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    FocusTreeWindow* self = nullptr;

    if (msg == WM_NCCREATE)
    {
        auto* cs = reinterpret_cast<CREATESTRUCTA*>(lParam);
        self = reinterpret_cast<FocusTreeWindow*>(cs->lpCreateParams);
        SetWindowLongPtrA(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->m_hwnd = hwnd;
    }
    else
    {
        self = reinterpret_cast<FocusTreeWindow*>(
            GetWindowLongPtrA(hwnd, GWLP_USERDATA));
    }

    if (self)
        return self->HandleMessage(msg, wParam, lParam);

    return DefWindowProcA(hwnd, msg, wParam, lParam);
}

LRESULT FocusTreeWindow::HandleMessage(UINT msg, WPARAM wParam, LPARAM lParam)
{
    switch (msg)
    {
    case WM_PAINT:
    {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(m_hwnd, &ps);
        OnPaint(hdc);
        EndPaint(m_hwnd, &ps);
        return 0;
    }

    case WM_LBUTTONDOWN:
    {
        int x = GET_X_LPARAM(lParam);
        int y = GET_Y_LPARAM(lParam);
        OnLButtonDown(x, y);
        return 0;
    }

    case WM_KEYDOWN:
    {
        if (wParam == VK_ESCAPE && m_expanded)
        {
            ShowCollapsed();
            return 0;
        }
        break;
    }

    case WM_ERASEBKGND:
        return 1;

    case WM_CLOSE:
        ShowCollapsed();
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;

    default:
        break;
    }

    return DefWindowProcA(m_hwnd, msg, wParam, lParam);
}

void FocusTreeWindow::OnPaint(HDC hdc)
{
    if (m_expanded)
        PaintTree(hdc);
    else
        PaintLauncher(hdc);
}

void FocusTreeWindow::PaintLauncher(HDC hdc)
{
    RECT client;
    GetClientRect(m_hwnd, &client);

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, client.right, client.bottom);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    // 灰色底
    HBRUSH bgBrush = CreateSolidBrush(kLauncherBg);
    FillRect(memDC, &client, bgBrush);
    DeleteObject(bgBrush);

    // 边框
    HPEN pen = CreatePen(PS_SOLID, 1, kLauncherBorder);
    HGDIOBJ oldPen = SelectObject(memDC, pen);
    HGDIOBJ oldBrush = SelectObject(memDC, GetStockObject(NULL_BRUSH));
    Rectangle(memDC, client.left, client.top, client.right, client.bottom);
    SelectObject(memDC, oldBrush);
    SelectObject(memDC, oldPen);
    DeleteObject(pen);

    HFONT font = MakeFont(14, FW_BOLD);
    DrawCenteredText(memDC, client, "国策 Focus", kLauncherText, font);
    DeleteObject(font);

    BitBlt(hdc, 0, 0, client.right, client.bottom, memDC, 0, 0, SRCCOPY);

    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
}

void FocusTreeWindow::PaintTree(HDC hdc)
{
    RECT client;
    GetClientRect(m_hwnd, &client);
    int w = client.right;
    int h = client.bottom;

    HDC memDC = CreateCompatibleDC(hdc);
    HBITMAP memBmp = CreateCompatibleBitmap(hdc, w, h);
    HGDIOBJ oldBmp = SelectObject(memDC, memBmp);

    // 背景
    HBRUSH bgBrush = CreateSolidBrush(kBackColor);
    FillRect(memDC, &client, bgBrush);
    DeleteObject(bgBrush);

    // 标题栏
    RECT titleRc = { 0, 0, w, kTitleH };
    HBRUSH titleBrush = CreateSolidBrush(RGB(30, 32, 40));
    FillRect(memDC, &titleRc, titleBrush);
    DeleteObject(titleBrush);

    HFONT titleFont = MakeFont(20, FW_BOLD);
    HFONT nodeFont  = MakeFont(15, FW_NORMAL);
    HFONT descFont  = MakeFont(12, FW_NORMAL);

    RECT titleTextRc = { 16, 0, w - 80, kTitleH };
    DrawCenteredText(memDC, titleTextRc, "国策树 / Focus Tree", kTitleColor, titleFont);

    // 关闭按钮（收回成小按钮）
    RECT closeRc = { w - kCloseSize - 8, (kTitleH - kCloseSize) / 2,
                     w - 8, (kTitleH + kCloseSize) / 2 };
    HBRUSH closeBrush = CreateSolidBrush(RGB(120, 40, 40));
    FillRect(memDC, &closeRc, closeBrush);
    DeleteObject(closeBrush);
    DrawCenteredText(memDC, closeRc, "X", RGB(255, 220, 220), nodeFont);

    DrawConnections(memDC);

    auto rects = BuildNodeRects();
    for (const auto& nr : rects)
        DrawNode(memDC, *nr.node, nr.rc.left, nr.rc.top, kNodeW, kNodeH);

    RECT hintRc = { 16, h - 28, w - 16, h - 8 };
    DrawCenteredText(memDC, hintRc,
        "点击可解锁的国策，点右上角 X 收起，进度自动保存",
        kSubTextColor, descFont);

    BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);

    SelectObject(memDC, oldBmp);
    DeleteObject(memBmp);
    DeleteDC(memDC);
    DeleteObject(titleFont);
    DeleteObject(nodeFont);
    DeleteObject(descFont);
}

void FocusTreeWindow::DrawConnections(HDC hdc)
{
    HPEN pen = CreatePen(PS_SOLID, 2, kLineColor);
    HGDIOBJ oldPen = SelectObject(hdc, pen);

    auto rects = BuildNodeRects();
    for (const auto& nr : rects)
    {
        if (nr.node->prerequisites.empty())
            continue;

        for (const auto& pre : nr.node->prerequisites)
        {
            for (const auto& parent : rects)
            {
                if (parent.node->id != pre)
                    continue;

                int x1 = (parent.rc.left + parent.rc.right) / 2;
                int y1 = parent.rc.bottom;
                int x2 = (nr.rc.left + nr.rc.right) / 2;
                int y2 = nr.rc.top;

                MoveToEx(hdc, x1, y1, nullptr);
                LineTo(hdc, x2, y2);
                break;
            }
        }
    }

    SelectObject(hdc, oldPen);
    DeleteObject(pen);
}

void FocusTreeWindow::DrawNode(HDC hdc, const FocusNode& node, int x, int y, int w, int h)
{
    auto& state = FocusTreeState::Instance();

    bool done  = state.IsCompleted(node.id);
    bool ready = !done && state.IsPrerequisiteMet(node.id);

    COLORREF fill = done ? kNodeDone : (ready ? kNodeReady : kNodeLocked);

    HBRUSH brush = CreateSolidBrush(fill);
    HPEN pen = CreatePen(PS_SOLID, 2, RGB(20, 20, 20));
    HGDIOBJ oldBrush = SelectObject(hdc, brush);
    HGDIOBJ oldPen = SelectObject(hdc, pen);

    RoundRect(hdc, x, y, x + w, y + h, 8, 8);

    SelectObject(hdc, oldBrush);
    SelectObject(hdc, oldPen);
    DeleteObject(brush);
    DeleteObject(pen);

    // 名称
    RECT textRc = { x + 4, y + 4, x + w - 4, y + h / 2 + 4 };
    HFONT nameFont = MakeFont(15, FW_BOLD);
    DrawCenteredText(hdc, textRc, node.name, kTextColor, nameFont);
    DeleteObject(nameFont);

    // 状态/奖励副标题
    std::string sub;
    if (done)
        sub = "已完成";
    else if (ready)
        sub = node.rewardSuperWeapon.empty() ? "可解锁" : ("奖励: " + node.rewardSuperWeapon);
    else
        sub = "锁定";

    RECT subRc = { x + 4, y + h / 2, x + w - 4, y + h - 4 };
    HFONT smallFont = MakeFont(12, FW_NORMAL);
    DrawCenteredText(hdc, subRc, sub, RGB(240, 240, 240), smallFont);
    DeleteObject(smallFont);
}

void FocusTreeWindow::OnLButtonDown(int x, int y)
{
    // 收缩态：点按钮直接展开
    if (!m_expanded)
    {
        ShowExpanded();
        return;
    }

    RECT client;
    GetClientRect(m_hwnd, &client);
    int w = client.right;

    // 关闭按钮
    RECT closeRc = { w - kCloseSize - 8, (kTitleH - kCloseSize) / 2,
                     w - 8, (kTitleH + kCloseSize) / 2 };
    POINT pt = { x, y };
    if (PtInRect(&closeRc, pt))
    {
        ShowCollapsed();
        return;
    }

    // 节点命中
    auto rects = BuildNodeRects();
    auto& state = FocusTreeState::Instance();

    for (const auto& nr : rects)
    {
        if (!PtInRect(&nr.rc, pt))
            continue;

        const FocusNode& node = *nr.node;

        if (state.IsCompleted(node.id))
        {
            Log("FocusTreeWindow: '%s' already completed", node.id.c_str());
            return;
        }

        if (!state.IsPrerequisiteMet(node.id))
        {
            Log("FocusTreeWindow: '%s' prerequisite not met", node.id.c_str());
            return;
        }

        state.MarkCompleted(node.id);
        Log("FocusTreeWindow: completed '%s'", node.id.c_str());

        if (!node.rewardSuperWeapon.empty())
        {
            EffectQueue::Instance().PushGiveSuperWeapon(node.rewardSuperWeapon);
            Log("FocusTreeWindow: queued super weapon '%s'", node.rewardSuperWeapon.c_str());
        }

        InvalidateRect(m_hwnd, nullptr, TRUE);
        return;
    }
}
