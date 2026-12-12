#pragma once
#include <string>
#include <vector>
#include <map>
#include <windows.h>

// 国策节点
struct FocusNode
{
    std::string id;
    std::string name;
    std::string description;
    std::string introduction;   // 鼠标悬停时显示的注释（INI: Introduction）
    std::string icon;           // 图标（INI: Icon；带 .pcx 走 PCX，否则走 SHP）

    // 前置国策（INI: Prerequisite=，允许多个，逗号分隔；全部完成才可点）
    std::vector<std::string> prerequisites;

    // 对立国策（INI: Opposite=，允许多个，逗号分隔；其中任一完成后本节点不可点）
    std::vector<std::string> opposites;

    // 阵营限制（INI: House=，允许多个，逗号分隔 HouseTypeClass::ID；空 = 所有阵营可见）
    std::vector<std::string> houses;

    // 建筑/单位前提（INI: build.Prerequisite=，逗号分隔注册名；拥有至少一个才可进行）
    std::vector<std::string> buildPrerequisites;

    // 自动布局计算出的位置（INI 里的 PositionX/Y 不再使用）
    int         posX = 0;
    int         posY = 0;

    std::string rewardSuperWeapon;   // 完成后发放的桥梁超武 ID（空表示不发放）
    int         unlockTimeSec = 0;   // 完成所需游戏秒数（0 = 立即完成）
};

// 国策树数据（来自 FocusTree.ini）
class FocusTreeData
{
public:
    static FocusTreeData& Instance();

    // 从 INI 加载；成功返回 true
    bool Load(const std::string& iniPath);

    const std::vector<FocusNode>& Nodes() const { return m_nodes; }
    const FocusNode* FindNode(const std::string& id) const;

    // 超武 -> 国策 的依赖表（来自 FocusTree.ini 的 [SuperWeaponLinks]）
    // key = 超武 ID（小写），value = 前置国策 ID
    const std::map<std::string, std::string>& SuperWeaponLinks() const { return m_swLinks; }

    int Width()  const { return m_width; }
    int Height() const { return m_height; }

private:
    FocusTreeData() = default;

    // 按前置关系计算每个节点的 depth，竖式布局：depth 越大越靠下，同层横向排列
    void ComputeLayout();

    std::vector<FocusNode> m_nodes;
    std::map<std::string, std::string> m_swLinks;
    int m_width  = 900;
    int m_height = 600;
};
