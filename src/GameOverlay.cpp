#include "GameOverlay.h"
#include "FocusTreeData.h"
#include "FocusTreeState.h"
#include "GameBridge.h"
#include "EffectQueue.h"
#include "StringUtil.h"
#include "PcxLoader.h"
#include "CsfLoader.h"
#include "Log.h"

#include <cstdio>
#include <cwchar>
#include <cctype>
#include <cstring>
#include <string>

#ifdef USE_YRPP
#include <YRpp.h>
#include <Surface.h>
#include <FileSystem.h>
#include <map>

namespace
{
    // 图标 SHP 缓存：Icon 名 -> SHPStruct*
    std::map<std::string, SHPStruct*> g_shpCache;

    // PCX 图标缓存（Ares 生态常见格式，自己解码）
    struct PcxImage
    {
        int w = 0;
        int h = 0;
        std::vector<unsigned short> pixels;
    };
    std::map<std::string, PcxImage> g_pcxCache;
    // 加载失败的 PCX，避免每帧重试刷屏
    std::map<std::string, bool> g_pcxFailed;

    // 阵营限制：houses 为空 = 所有阵营可见；否则玩家阵营 ID 必须在列表里
    bool IsHouseAllowed(const FocusNode& n, const std::string& playerHouse)
    {
        if (n.houses.empty())
            return true;

        for (const auto& h : n.houses)
        {
            if (_stricmp(h.c_str(), playerHouse.c_str()) == 0)
                return true;
        }

        return false;
    }

    // 建筑/单位前提：列表里每个都必须至少拥有一个
    bool IsBuildPrereqMet(const FocusNode& n)
    {
        for (const auto& id : n.buildPrerequisites)
        {
            if (!GameBridge::Instance().HasBuildingOrUnit(id))
                return false;
        }

        return true;
    }

    // 16bit RGB565 颜色
    const unsigned short kColBack   = 0x0000; // 黑
    const unsigned short kColText   = 0xFFFF; // 白
    const unsigned short kColDone     = 0x07E0; // 绿：已完成
    const unsigned short kColCanStart = 0xFFFF; // 白：无前置，可开始
    const unsigned short kColNext     = 0xFFE0; // 黄：前置已完成
    const unsigned short kColLocked   = 0xF800; // 红：前置未完成
    const unsigned short kColProgress = 0x04FF; // 蓝：进行中
    const unsigned short kColProgressBar = 0x07E0;
    const unsigned short kColBarEmpty  = 0x4208; // 深灰：进度条未点亮格子
    const unsigned short kColBorder   = 0xFFFF;
    const unsigned short kColClose  = 0xF800; // 红

    const int kNodeW = 150;
    const int kNodeH = 52;
    const int kTitleH = 40;
    const int kCloseSize = 30;
}

GameOverlay& GameOverlay::Instance()
{
    static GameOverlay inst;
    return inst;
}

void GameOverlay::Toggle()
{
    m_visible = !m_visible;
    Log("GameOverlay: visible=%d", (int)m_visible);
}

void GameOverlay::Paint(DSurface* ds)
{
    if (!ds)
        return;

    RectangleStruct wb = DSurface::WindowBounds;
    if (wb.Width <= 0 || wb.Height <= 0)
        return;

    const int btnW = 90;
    const int btnH = 24;

    // 收缩态：顶部中间的小按钮
    if (!m_visible)
    {
        RectangleStruct btn = { wb.X + (wb.Width - btnW) / 2, wb.Y + 6, btnW, btnH };
        ds->FillRect(&btn, 0x8410);   // 灰
        ds->DrawRect(&btn, 0xFFFF);   // 白边
        ds->DrawText(L"国策 Focus", btn.X + 8, btn.Y + 5, 0xFFFF);
        return;
    }

    // 展开态：半透明黑色铺满整个界面（类似 Phobos 字幕居中）
    ColorStruct bg = { 0, 0, 0 };
    ds->FillRectTrans(&wb, &bg, 60);

    // 标题栏（固定，不随拖动移动）
    RectangleStruct titleRc = { wb.X, wb.Y, wb.Width, 40 };
    ColorStruct titleBg = { 0, 0, 0 };
    ds->FillRectTrans(&titleRc, &titleBg, 30);
    ds->DrawText(L"FOCUS TREE  (右键拖动)", wb.X + 20, wb.Y + 12, kColText);

    // 关闭按钮（顶部中间，和打开按钮同位置/同尺寸）
    RectangleStruct closeRc = { wb.X + (wb.Width - btnW) / 2, wb.Y + 6, btnW, btnH };
    ds->FillRect(&closeRc, kColClose);
    ds->DrawRect(&closeRc, 0xFFFF);
    ds->DrawText(L"关闭", closeRc.X + 8, closeRc.Y + 5, 0xFFFF);

    // 节点区域：全屏铺开 + 右键拖动偏移
    auto& state = FocusTreeState::Instance();
    long frame = GameBridge::Instance().GetGameFrame();
    const std::string playerHouse = GameBridge::Instance().GetPlayerHouseId();

    // 首次拿到玩家阵营时打一条日志，方便排查 House= 过滤
    static bool s_loggedPlayerHouse = false;
    if (!s_loggedPlayerHouse && !playerHouse.empty())
    {
        Log("GameOverlay: player house = '%s'", playerHouse.c_str());
        s_loggedPlayerHouse = true;
    }

    // 鼠标位置（用于悬停提示）
    POINT mouse = { 0, 0 };
    GetCursorPos(&mouse);
    if (m_gameHwnd)
        ScreenToClient(m_gameHwnd, &mouse);

    const FocusNode* hoverNode = nullptr;
    int hoverX = 0, hoverY = 0;

    // 节点颜色：已完成绿、可开始白、前置已完成黄、锁定/对立红、进行中蓝
    auto nodeColor = [&](const FocusNode& n) -> unsigned short
    {
        bool done    = state.IsCompleted(n.id);
        bool inProg  = state.IsInProgress(n.id);
        if (done)   return kColDone;
        if (inProg) return kColProgress;

        // 对立国策已完成 -> 本节点永久锁定
        if (state.IsBlockedByOpposite(n.id))
            return kColLocked;

        // 建筑/单位前提不满足 -> 锁定
        if (!IsBuildPrereqMet(n))
            return kColLocked;

        if (n.prerequisites.empty())
            return kColCanStart;   // 无前置，可开始

        return state.IsPrerequisiteMet(n.id) ? kColNext : kColLocked;
    };

    auto nodeX = [&](const FocusNode& n) { return wb.X + 40 + m_offsetX + n.posX; };
    auto nodeY = [&](const FocusNode& n) { return wb.Y + 60 + m_offsetY + n.posY; };

    // 先画连线（颜色跟随目标国策，多前置各画一条）
    for (const auto& n : FocusTreeData::Instance().Nodes())
    {
        if (!IsHouseAllowed(n, playerHouse))
            continue;

        for (const auto& pre : n.prerequisites)
        {
            const FocusNode* parent = FocusTreeData::Instance().FindNode(pre);
            if (!parent)
                continue;

            Point2D from = { nodeX(*parent) + kNodeW / 2, nodeY(*parent) + kNodeH };
            Point2D to   = { nodeX(n) + kNodeW / 2, nodeY(n) };
            ds->DrawLine(&from, &to, nodeColor(n));
        }
    }

    // 互斥国策：红色虚线 + 线中点画 X（模仿 HOI4）
    for (const auto& n : FocusTreeData::Instance().Nodes())
    {
        if (!IsHouseAllowed(n, playerHouse))
            continue;

        for (const auto& opp : n.opposites)
        {
            const FocusNode* other = FocusTreeData::Instance().FindNode(opp);
            if (!other || !IsHouseAllowed(*other, playerHouse))
                continue;

            // 只画一次（A->B 和 B->A 是同一对）
            if (n.id >= other->id)
                continue;

            Point2D from = { nodeX(n) + kNodeW / 2, nodeY(n) + kNodeH / 2 };
            Point2D to   = { nodeX(*other) + kNodeW / 2, nodeY(*other) + kNodeH / 2 };

            ds->DrawDashed(&from, &to, kColLocked, 0);

            // 中点红色 X
            int mx = (from.X + to.X) / 2;
            int my = (from.Y + to.Y) / 2;
            const int s = 7;

            Point2D a = { mx - s, my - s };
            Point2D b = { mx + s, my + s };
            Point2D c = { mx - s, my + s };
            Point2D d = { mx + s, my - s };

            ds->DrawLine(&a, &b, kColLocked);
            ds->DrawLine(&c, &d, kColLocked);
        }
    }

    // 再画节点
    for (const auto& n : FocusTreeData::Instance().Nodes())
    {
        // 阵营不匹配的节点直接跳过
        if (!IsHouseAllowed(n, playerHouse))
            continue;

        bool done    = state.IsCompleted(n.id);
        bool inProg  = state.IsInProgress(n.id);

        RectangleStruct rc = { nodeX(n), nodeY(n), kNodeW, kNodeH };

        // 背景：半透明深色（让游戏画面透出，字更清楚）
        ColorStruct nodeBg = { 0, 0, 0 };
        ds->FillRectTrans(&rc, &nodeBg, 55);

        // 边框：状态色，画两圈加粗
        unsigned short borderColor = nodeColor(n);
        ds->DrawRect(&rc, borderColor);

        RectangleStruct inner = { rc.X + 1, rc.Y + 1, rc.Width - 2, rc.Height - 2 };
        ds->DrawRect(&inner, borderColor);

        // 节点名支持 CSF 键（Name:/TXT_）和 § 颜色代码，默认白色
        std::wstring resolvedName = CsfLoader::Instance().Resolve(n.name);
        ColoredText ct = ParseColoredText(WideToUtf8(resolvedName), 0xFFFF);

        // 图标（SHP 或 PCX）
        int textX = rc.X + 8;
        if (!n.icon.empty())
        {
            std::string lower = n.icon;
            for (auto& c : lower)
                c = (char)tolower((unsigned char)c);
            bool isPcx = lower.size() > 4 &&
                         lower.compare(lower.size() - 4, 4, ".pcx") == 0;

            if (isPcx)
            {
                auto it = g_pcxCache.find(n.icon);

                // 已确认失败的不再重试
                if (it == g_pcxCache.end() && !g_pcxFailed.count(n.icon))
                {
                    PcxImage img;
                    bool loaded = false;

                    // 优先走游戏文件系统（能搜索 mix 文件里的 PCX）
                    CCFileClass file(n.icon.c_str());
                    const int size = file.GetFileSize();
                    if (size > 0)
                    {
                        std::vector<unsigned char> data((size_t)size);
                        const int read = file.ReadBytes(data.data(), size);
                        if (read == size)
                            loaded = LoadPcxFromMemory(data.data(), data.size(),
                                                       img.w, img.h, img.pixels);
                    }

                    // 兜底：直接读磁盘
                    if (!loaded)
                        loaded = LoadPcx(n.icon, img.w, img.h, img.pixels);

                    if (loaded)
                    {
                        g_pcxCache[n.icon] = img;
                        it = g_pcxCache.find(n.icon);
                        Log("GameOverlay: load pcx '%s' (%dx%d)", n.icon.c_str(), img.w, img.h);
                    }
                    else
                    {
                        g_pcxFailed[n.icon] = true;
                        Log("GameOverlay: load pcx '%s' failed", n.icon.c_str());
                    }
                }

                if (it != g_pcxCache.end())
                {
                    const PcxImage& img = it->second;

                    int px = rc.X + 4;
                    int py = rc.Y + 2;
                    int drawW = img.w;
                    int drawH = img.h;

                    // 裁剪到节点内
                    if (px + drawW > rc.X + rc.Width)  drawW = rc.X + rc.Width - px;
                    if (py + drawH > rc.Y + rc.Height) drawH = rc.Y + rc.Height - py;

                    if (drawW > 0 && drawH > 0)
                    {
                        void* base = ds->Lock(px, py);
                        if (base)
                        {
                            unsigned short* dst = (unsigned short*)base;
                            const int stride = ds->Width;

                            for (int y = 0; y < drawH; ++y)
                            {
                                memcpy(dst + y * stride,
                                       img.pixels.data() + (size_t)y * img.w,
                                       (size_t)drawW * 2);
                            }

                            ds->Unlock();
                        }

                        textX = rc.X + 70;
                    }
                }
            }
            else
            {
                auto it = g_shpCache.find(n.icon);
                if (it == g_shpCache.end())
                {
                    std::string file = n.icon + ".shp";
                    SHPStruct* shp = FileSystem::LoadSHPFile(file.c_str());
                    g_shpCache[n.icon] = shp;
                    it = g_shpCache.find(n.icon);
                    Log("GameOverlay: load icon '%s' -> %p size=%dx%d frames=%d",
                        file.c_str(), shp,
                        shp ? shp->Width : 0, shp ? shp->Height : 0, shp ? shp->Frames : 0);
                }

                if (it != g_shpCache.end() && it->second)
                {
                    Point2D pos = { rc.X + 4, rc.Y + 2 };
                    RectangleStruct bounds = { rc.X, rc.Y, rc.Width, rc.Height };
                    ds->DrawSHP(FileSystem::CAMEO_PAL, it->second, 0, &pos, &bounds,
                        BlitterFlags::Plain, 0, 0, ZGradient::None, 1000, 0, nullptr, 0, 0, 0);

                    textX = rc.X + 70;
                }
            }
        }

        ds->DrawText(ct.text.c_str(), textX, rc.Y + 8, ct.color);

        if (inProg)
        {
            int pct = state.GetProgressPercent(n.id, (int)frame);
            const bool paused = state.IsPaused();

            // 百分比画在节点下方；暂停时显示“暂停”并变黄
            wchar_t buf[64];
            if (paused)
                swprintf_s(buf, L"%d%%  暂停", pct);
            else
                swprintf_s(buf, L"%d%%", pct);

            ds->DrawText(buf, rc.X + 6, rc.Y + rc.Height + 2, paused ? kColNext : 0xFFFF);

            // 像素方格进度条：10 格，逐格点亮（贴近 RA2 风格）
            const int cells = 10;
            const int cellGap = 2;
            const int barX = rc.X + 6;
            const int barY = rc.Y + rc.Height + 20;
            const int barTotalW = rc.Width - 12;
            const int cellW = (barTotalW - (cells - 1) * cellGap) / cells;

            const int filled = (pct * cells) / 100;
            const unsigned short barColor = paused ? kColNext : kColProgressBar;

            for (int i = 0; i < cells; ++i)
            {
                RectangleStruct cell = { barX + i * (cellW + cellGap), barY, cellW, 6 };
                ds->FillRect(&cell, i < filled ? barColor : kColBarEmpty);
            }
        }
        else
        {
            std::wstring sub;
            if (done)
                sub = L"完成";
            else if (state.IsBlockedByOpposite(n.id))
                sub = L"对立";
            else if (!IsBuildPrereqMet(n))
                sub = L"缺少建筑";
            else if (n.prerequisites.empty())
                sub = L"可开始";
            else if (state.IsPrerequisiteMet(n.id))
                sub = L"前置已完成";
            else
                sub = L"锁定";

            ds->DrawText(sub.c_str(), textX, rc.Y + 30, 0xFFFF);
        }

        // 悬停检测
        if (!n.introduction.empty() &&
            mouse.x >= rc.X && mouse.x < rc.X + rc.Width &&
            mouse.y >= rc.Y && mouse.y < rc.Y + rc.Height)
        {
            hoverNode = &n;
            hoverX = mouse.x;
            hoverY = mouse.y;
        }
    }

    // 待确认的国策：根据目标节点状态显示不同按钮
    if (!m_pendingNode.empty())
    {
        const FocusNode* pn = FocusTreeData::Instance().FindNode(m_pendingNode);
        if (pn && IsHouseAllowed(*pn, playerHouse))
        {
            auto& st = FocusTreeState::Instance();

            std::wstring leftText, rightText;

            if (st.IsInProgress(pn->id))
            {
                if (st.IsPaused())
                {
                    leftText = L"继续";
                    rightText = L"撤销";
                }
                else
                {
                    leftText = L"暂停";
                    rightText = L"撤销";
                }
            }
            else
            {
                leftText = st.HasAnyInProgress() ? L"切换" : L"执行";
                rightText = L"取消";
            }

            const int btnW2 = 60;
            const int btnH2 = 24;
            const int bx = nodeX(*pn) + (kNodeW - (btnW2 * 2 + 10)) / 2;
            const int by = nodeY(*pn) - btnH2 - 8;   // 按钮在节点上方，避免挡住进度条

            RectangleStruct leftBtn = { bx, by, btnW2, btnH2 };
            ds->FillRect(&leftBtn, kColDone);
            ds->DrawRect(&leftBtn, 0xFFFF);
            ds->DrawText(leftText.c_str(), leftBtn.X + 12, leftBtn.Y + 4, 0x0000);

            // 进行中的国策右按钮是「撤销」，红色；其他是「取消」，灰色
            const bool isRevoke = st.IsInProgress(pn->id);

            RectangleStruct rightBtn = { bx + btnW2 + 10, by, btnW2, btnH2 };
            ds->FillRect(&rightBtn, isRevoke ? kColLocked : 0x8410);
            ds->DrawRect(&rightBtn, 0xFFFF);
            ds->DrawText(rightText.c_str(), rightBtn.X + 12, rightBtn.Y + 4, 0xFFFF);
        }
    }

    // 悬停注释框：纯黑底 + 白边框 + 白字，大小随文字量自适应
    if (hoverNode)
    {
        std::wstring intro = CsfLoader::Instance().Resolve(hoverNode->introduction);

        // 按字符估算宽度：ASCII 9px，中文/全角 18px（留足余量，避免文字超出框）
        auto charWidth = [](wchar_t c) { return c < 0x80 ? 9 : 18; };
        auto textWidth = [&](const std::wstring& s)
        {
            int w = 0;
            for (wchar_t c : s)
                w += charWidth(c);
            return w;
        };

        // 自动换行
        const int maxLineW = 300;
        std::vector<std::wstring> lines;
        std::wstring line;
        int lineW = 0;

        for (wchar_t c : intro)
        {
            int cw = charWidth(c);
            if (lineW + cw > maxLineW && !line.empty())
            {
                lines.push_back(line);
                line.clear();
                lineW = 0;
            }
            line.push_back(c);
            lineW += cw;
        }
        if (!line.empty())
            lines.push_back(line);

        if (lines.empty())
            lines.push_back(L"");

        int contentW = 0;
        for (const auto& l : lines)
        {
            int w = textWidth(l);
            if (w > contentW) contentW = w;
        }

        // 需求 / 互斥信息：分段颜色，条件和互斥分行
        struct Seg { std::wstring text; unsigned short color; };
        std::vector<std::vector<Seg>> demandLines;

        // 条件行（前置 + 建筑/单位）
        std::vector<Seg> condLine;
        bool needPrefix = true;

        if (!hoverNode->prerequisites.empty())
        {
            condLine.push_back({ L"需要 ", 0xFFFF });
            needPrefix = false;

            for (const auto& p : hoverNode->prerequisites)
            {
                const FocusNode* pn = FocusTreeData::Instance().FindNode(p);
                std::wstring name = CsfLoader::Instance().Resolve(pn ? pn->name : p);

                // 已完成绿色，未完成黄色
                condLine.push_back({ name, state.IsCompleted(p) ? kColDone : kColNext });
                condLine.push_back({ L" ", 0xFFFF });
            }
        }

        if (!hoverNode->buildPrerequisites.empty())
        {
            if (needPrefix)
                condLine.push_back({ L"需要 ", 0xFFFF });

            for (const auto& b : hoverNode->buildPrerequisites)
            {
                std::string uiName = GameBridge::Instance().GetTypeUIName(b);
                std::wstring name = CsfLoader::Instance().Resolve(uiName.empty() ? b : uiName);

                bool owned = GameBridge::Instance().HasBuildingOrUnit(b);
                condLine.push_back({ name, owned ? kColDone : kColLocked });
                condLine.push_back({ L" ", 0xFFFF });
            }
        }

        if (!condLine.empty())
            demandLines.push_back(condLine);

        // 互斥行（与条件之间空一行）
        if (!hoverNode->opposites.empty())
        {
            std::vector<Seg> oppLine;
            oppLine.push_back({ L"与 ", 0xFFFF });

            for (const auto& o : hoverNode->opposites)
            {
                const FocusNode* on = FocusTreeData::Instance().FindNode(o);
                std::wstring name = CsfLoader::Instance().Resolve(on ? on->name : o);

                oppLine.push_back({ name, kColLocked });
                oppLine.push_back({ L" ", 0xFFFF });
            }

            oppLine.push_back({ L"互斥", 0xFFFF });

            if (!demandLines.empty())
                demandLines.push_back({});   // 空行

            demandLines.push_back(oppLine);
        }

        int demandW = 0;
        for (const auto& line : demandLines)
        {
            int w = 0;
            for (const auto& s : line)
                w += textWidth(s.text);
            if (w > demandW) demandW = w;
        }

        const int padding = 10;
        const int lineH = 22;
        int boxW = (contentW > demandW ? contentW : demandW) + padding * 2 + 6;
        int boxH = (int)(lines.size() + demandLines.size()) * lineH + padding * 2;

        int boxX = hoverX + 16;
        int boxY = hoverY + 16;

        // 防止超出屏幕
        if (boxX + boxW > wb.X + wb.Width) boxX = wb.X + wb.Width - boxW - 8;
        if (boxY + boxH > wb.Y + wb.Height) boxY = hoverY - boxH - 8;
        if (boxX < wb.X) boxX = wb.X + 8;
        if (boxY < wb.Y) boxY = wb.Y + 8;

        RectangleStruct box = { boxX, boxY, boxW, boxH };
        ds->FillRect(&box, 0x0000);   // 纯黑底
        ds->DrawRect(&box, 0xFFFF);   // 白边框

        int y = boxY + padding;

        for (const auto& l : lines)
        {
            ds->DrawText(l.c_str(), boxX + padding, y, 0xFFFF);
            y += lineH;
        }

        // 需求/互斥行：逐行逐段绘制
        for (const auto& line : demandLines)
        {
            int x = boxX + padding;

            for (const auto& s : line)
            {
                ds->DrawText(s.text.c_str(), x, y, s.color);
                x += textWidth(s.text);
            }

            y += lineH;
        }
    }
}

bool GameOverlay::HandleClick(int x, int y)
{
    RectangleStruct wb = DSurface::WindowBounds;
    if (wb.Width <= 0 || wb.Height <= 0)
        return false;

    const int btnW = 90;
    const int btnH = 24;

    // 收缩态：点顶部中间按钮展开
    if (!m_visible)
    {
        RectangleStruct btn = { wb.X + (wb.Width - btnW) / 2, wb.Y + 6, btnW, btnH };
        if (x >= btn.X && x < btn.X + btn.Width &&
            y >= btn.Y && y < btn.Y + btn.Height)
        {
            m_visible = true;
            m_offsetX = 0;
            m_offsetY = 0;
            Log("GameOverlay: opened by launcher button");
            return true;
        }
        return false;   // 未显示时不吞点击，游戏正常操作
    }

    // 关闭按钮（顶部中间，和打开按钮同位置/同尺寸）
    RectangleStruct closeRc = { wb.X + (wb.Width - btnW) / 2, wb.Y + 6, btnW, btnH };
    if (x >= closeRc.X && x < closeRc.X + closeRc.Width &&
        y >= closeRc.Y && y < closeRc.Y + closeRc.Height)
    {
        m_visible = false;
        Log("GameOverlay: closed by button");
        return true;
    }

    // 节点（全屏铺开 + 拖动偏移）
    const std::string playerHouse = GameBridge::Instance().GetPlayerHouseId();

    // 先检查确认按钮：根据目标节点状态决定按钮动作
    if (!m_pendingNode.empty())
    {
        const FocusNode* pn = FocusTreeData::Instance().FindNode(m_pendingNode);

        if (pn && IsHouseAllowed(*pn, playerHouse))
        {
            auto& state = FocusTreeState::Instance();
            const int frame = (int)GameBridge::Instance().GetGameFrame();

            const int btnW2 = 60;
            const int btnH2 = 24;
            const int bx = wb.X + 40 + m_offsetX + pn->posX + (kNodeW - (btnW2 * 2 + 10)) / 2;
            const int by = wb.Y + 60 + m_offsetY + pn->posY - btnH2 - 8;   // 按钮在节点上方

            // 左按钮：执行 / 暂停 / 继续 / 切换
            if (x >= bx && x < bx + btnW2 && y >= by && y < by + btnH2)
            {
                if (state.IsInProgress(pn->id))
                {
                    if (state.IsPaused())
                    {
                        state.ResumeProgress(frame);
                        Log("GameOverlay: resumed '%s'", pn->id.c_str());
                    }
                    else
                    {
                        state.PauseProgress(frame);
                        Log("GameOverlay: paused '%s'", pn->id.c_str());
                    }
                }
                else if (state.HasAnyInProgress())
                {
                    state.SwitchProgress(pn->id, pn->unlockTimeSec * 15, frame);
                    Log("GameOverlay: switched to '%s'", pn->id.c_str());
                }
                else if (pn->unlockTimeSec > 0)
                {
                    state.StartProgress(pn->id, pn->unlockTimeSec * 15, frame);
                    Log("GameOverlay: started '%s' (%d sec)", pn->id.c_str(), pn->unlockTimeSec);
                }
                else
                {
                    state.MarkCompleted(pn->id);
                    Log("GameOverlay: completed '%s' (instant)", pn->id.c_str());

                    if (!pn->rewardSuperWeapon.empty())
                    {
                        EffectQueue::Instance().PushGiveSuperWeapon(pn->rewardSuperWeapon);
                        Log("GameOverlay: queued super weapon '%s'", pn->rewardSuperWeapon.c_str());
                    }
                }

                m_pendingNode.clear();
                return true;
            }

            // 右按钮：取消 / 撤销
            if (x >= bx + btnW2 + 10 && x < bx + btnW2 * 2 + 10 &&
                y >= by && y < by + btnH2)
            {
                if (state.IsInProgress(pn->id))
                {
                    // 进行中（含暂停）-> 撤销：进度归零，回到可进行互斥国策的状态
                    state.CancelProgress(pn->id);
                    Log("GameOverlay: revoked '%s'", pn->id.c_str());
                }
                else
                {
                    // 未进行 -> 取消：关闭弹窗
                    Log("GameOverlay: pending cleared '%s'", pn->id.c_str());
                }

                m_pendingNode.clear();
                return true;
            }
        }
    }

    for (const auto& n : FocusTreeData::Instance().Nodes())
    {
        if (!IsHouseAllowed(n, playerHouse))
            continue;

        int nx = wb.X + 40 + m_offsetX + n.posX;
        int ny = wb.Y + 60 + m_offsetY + n.posY;

        if (x < nx || x >= nx + kNodeW || y < ny || y >= ny + kNodeH)
            continue;

        auto& state = FocusTreeState::Instance();

        if (state.IsCompleted(n.id))
            return true;   // 已完成：无反应

        // 进行中（含暂停）：直接弹「暂停/撤销」或「继续/取消」
        if (state.IsInProgress(n.id))
        {
            m_pendingNode = n.id;
            Log("GameOverlay: pending '%s' (in progress)", n.id.c_str());
            return true;
        }

        // 对立国策已完成 -> 不能点
        if (state.IsBlockedByOpposite(n.id))
        {
            Log("GameOverlay: '%s' blocked by opposite focus", n.id.c_str());
            return true;
        }

        if (!state.IsPrerequisiteMet(n.id))
        {
            Log("GameOverlay: '%s' prerequisite not met", n.id.c_str());
            return true;
        }

        if (!IsBuildPrereqMet(n))
        {
            Log("GameOverlay: '%s' build prerequisite not met", n.id.c_str());
            return true;
        }

        // 未进行：弹「执行/取消」或「切换/取消」
        m_pendingNode = n.id;
        Log("GameOverlay: pending '%s'", n.id.c_str());
        return true;
    }

    // 点击空白区域：关闭确认按钮
    if (!m_pendingNode.empty())
    {
        Log("GameOverlay: pending cleared by blank click");
        m_pendingNode.clear();
    }

    // overlay 可见时吞掉所有点击
    return true;
}

void GameOverlay::BeginDrag(int x, int y)
{
    if (!m_visible)
        return;

    m_dragging = true;
    m_dragMoved = false;
    m_dragStartX = x;
    m_dragStartY = y;
    m_dragStartOffsetX = m_offsetX;
    m_dragStartOffsetY = m_offsetY;
}

void GameOverlay::UpdateDrag(int x, int y)
{
    if (!m_dragging)
        return;

    int dx = x - m_dragStartX;
    int dy = y - m_dragStartY;

    // 位移超过 3px 才算拖动，否则视为点击
    if (dx > 3 || dx < -3 || dy > 3 || dy < -3)
        m_dragMoved = true;

    m_offsetX = m_dragStartOffsetX + dx;
    m_offsetY = m_dragStartOffsetY + dy;
}

bool GameOverlay::EndDrag()
{
    bool wasClick = m_dragging && !m_dragMoved;

    m_dragging = false;
    m_dragMoved = false;

    return wasClick;
}

bool GameOverlay::HandleRightClick(int x, int y)
{
    if (!m_visible)
        return false;

    RectangleStruct wb = DSurface::WindowBounds;
    if (wb.Width <= 0 || wb.Height <= 0)
        return false;

    const std::string playerHouse = GameBridge::Instance().GetPlayerHouseId();

    for (const auto& n : FocusTreeData::Instance().Nodes())
    {
        if (!IsHouseAllowed(n, playerHouse))
            continue;

        int nx = wb.X + 40 + m_offsetX + n.posX;
        int ny = wb.Y + 60 + m_offsetY + n.posY;

        if (x < nx || x >= nx + kNodeW || y < ny || y >= ny + kNodeH)
            continue;

        auto& state = FocusTreeState::Instance();

        // 只有进行中的国策才能暂停
        if (!state.IsInProgress(n.id))
            return false;

        const int frame = (int)GameBridge::Instance().GetGameFrame();

        if (state.IsPaused())
        {
            state.ResumeProgress(frame);
            Log("GameOverlay: resumed '%s' (right click)", n.id.c_str());
        }
        else
        {
            state.PauseProgress(frame);
            Log("GameOverlay: paused '%s' (right click)", n.id.c_str());
        }

        return true;
    }

    return false;
}

#else

GameOverlay& GameOverlay::Instance()
{
    static GameOverlay inst;
    return inst;
}

void GameOverlay::Toggle() { m_visible = !m_visible; }

void GameOverlay::Paint(DSurface* ds) { (void)ds; }

bool GameOverlay::HandleClick(int x, int y) { (void)x; (void)y; return false; }

#endif
