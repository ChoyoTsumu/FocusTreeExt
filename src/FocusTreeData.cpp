#include "FocusTreeData.h"
#include "StringUtil.h"
#include "Log.h"

#include <windows.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace
{
    // 简单的 INI 解析：section/key 统一转小写，避免大小写不匹配
    using IniSection = std::map<std::string, std::string>;
    std::map<std::string, IniSection> g_ini;

    std::string ToLower(std::string s)
    {
        for (auto& c : s)
        {
            if (c >= 'A' && c <= 'Z')
                c = (char)(c - 'A' + 'a');
        }
        return s;
    }

    std::string Trim(const std::string& s)
    {
        size_t a = s.find_first_not_of(" \t\r\n");
        if (a == std::string::npos)
            return "";
        size_t b = s.find_last_not_of(" \t\r\n");
        return s.substr(a, b - a + 1);
    }

    bool IsValidUtf8(const std::string& s)
    {
        if (s.empty())
            return true;
        int len = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            s.c_str(), (int)s.size(), nullptr, 0);
        return len > 0;
    }

    // 读取文件并按实际编码统一转成 UTF-8
    std::string ReadFileAsUtf8(const std::string& path)
    {
        std::ifstream f(path.c_str(), std::ios::binary);
        if (!f)
            return "";

        std::string bytes((std::istreambuf_iterator<char>(f)),
                           std::istreambuf_iterator<char>());

        if (bytes.size() >= 3)
        {
            Log("FocusTreeData: raw head=%02X %02X %02X size=%d",
                (unsigned char)bytes[0], (unsigned char)bytes[1],
                (unsigned char)bytes[2], (int)bytes.size());
        }

        // UTF-8 BOM
        if (bytes.size() >= 3 &&
            (unsigned char)bytes[0] == 0xEF &&
            (unsigned char)bytes[1] == 0xBB &&
            (unsigned char)bytes[2] == 0xBF)
        {
            return bytes.substr(3);
        }

        // UTF-16 LE BOM
        if (bytes.size() >= 2 &&
            (unsigned char)bytes[0] == 0xFF &&
            (unsigned char)bytes[1] == 0xFE)
        {
            const wchar_t* p = reinterpret_cast<const wchar_t*>(bytes.data() + 2);
            size_t count = (bytes.size() - 2) / sizeof(wchar_t);
            return WideToUtf8(std::wstring(p, count));
        }

        // UTF-16 BE BOM
        if (bytes.size() >= 2 &&
            (unsigned char)bytes[0] == 0xFE &&
            (unsigned char)bytes[1] == 0xFF)
        {
            size_t count = (bytes.size() - 2) / 2;
            std::wstring w;
            w.reserve(count);
            for (size_t i = 0; i < count; ++i)
            {
                unsigned short c = ((unsigned char)bytes[2 + i * 2] << 8) |
                                   (unsigned char)bytes[3 + i * 2];
                w.push_back((wchar_t)c);
            }
            return WideToUtf8(w);
        }

        // 无 BOM：合法 UTF-8 就当 UTF-8，否则按系统 ANSI(GBK) 转
        if (IsValidUtf8(bytes))
            return bytes;

        return ToUtf8(bytes);
    }

    void ParseIni(const std::string& content)
    {
        g_ini.clear();

        std::istringstream ss(content);
        std::string rawLine;
        std::string section;

        while (std::getline(ss, rawLine))
        {
            std::string line = Trim(rawLine);
            if (line.empty())
                continue;

            if (line[0] == ';' || line[0] == '#')
                continue;

            if (line[0] == '[')
            {
                size_t end = line.find(']');
                if (end != std::string::npos)
                    section = ToLower(Trim(line.substr(1, end - 1)));
                continue;
            }

            size_t eq = line.find('=');
            if (eq == std::string::npos)
                continue;

            std::string key = ToLower(Trim(line.substr(0, eq)));
            std::string val = Trim(line.substr(eq + 1));
            g_ini[section][key] = val;
        }
    }

    std::string GetIniString(const std::string& section, const std::string& key,
                             const std::string& defaultValue)
    {
        auto s = g_ini.find(ToLower(section));
        if (s == g_ini.end())
            return defaultValue;

        auto k = s->second.find(ToLower(key));
        if (k == s->second.end())
            return defaultValue;

        return k->second;
    }

    int GetIniInt(const std::string& section, const std::string& key, int defaultValue)
    {
        std::string v = GetIniString(section, key, "");
        if (v.empty())
            return defaultValue;

        return std::atoi(v.c_str());
    }

    // 逗号分隔列表，自动去空白
    std::vector<std::string> SplitCsv(const std::string& s)
    {
        std::vector<std::string> out;
        size_t start = 0;

        while (start <= s.size() && !s.empty())
        {
            size_t comma = s.find(',', start);
            std::string part = (comma == std::string::npos)
                ? s.substr(start)
                : s.substr(start, comma - start);

            std::string trimmed = Trim(part);
            if (!trimmed.empty())
                out.push_back(trimmed);

            if (comma == std::string::npos)
                break;

            start = comma + 1;
        }

        return out;
    }
}

FocusTreeData& FocusTreeData::Instance()
{
    static FocusTreeData inst;
    return inst;
}

bool FocusTreeData::Load(const std::string& iniPath)
{
    m_nodes.clear();

    if (GetFileAttributesA(iniPath.c_str()) == INVALID_FILE_ATTRIBUTES)
    {
        Log("FocusTreeData: INI not found: %s", iniPath.c_str());
        return false;
    }

    std::string content = ReadFileAsUtf8(iniPath);
    if (content.empty())
    {
        Log("FocusTreeData: INI is empty or unreadable: %s", iniPath.c_str());
        return false;
    }

    ParseIni(content);

    m_width  = GetIniInt("FocusTree", "Width", 900);
    m_height = GetIniInt("FocusTree", "Height", 600);

    int count = GetIniInt("FocusTree", "NodeCount", 0);
    if (count < 0) count = 0;

    for (int i = 0; i < count; ++i)
    {
        char key[32];
        sprintf_s(key, "Node%d", i);
        std::string nodeId = GetIniString("FocusTree", key, "");
        if (nodeId.empty())
            continue;

        FocusNode node;
        node.id = nodeId;
        node.name = GetIniString(nodeId, "Name", nodeId);
        node.description  = GetIniString(nodeId, "Description", "");
        node.introduction = GetIniString(nodeId, "Introduction", "");
        node.icon         = GetIniString(nodeId, "Icon", "");
        node.prerequisites = SplitCsv(GetIniString(nodeId, "Prerequisite", ""));
        node.opposites     = SplitCsv(GetIniString(nodeId, "Opposite", ""));
        node.houses        = SplitCsv(GetIniString(nodeId, "House", ""));
        node.buildPrerequisites = SplitCsv(GetIniString(nodeId, "build.Prerequisite", ""));
        node.rewardSuperWeapon = GetIniString(nodeId, "RewardSuperWeapon", "");
        node.unlockTimeSec = GetIniInt(nodeId, "UnlockTime", 0);

        m_nodes.push_back(node);
        Log("FocusTreeData: loaded node '%s' name='%s' prereq=%d opposite=%d house=%d build=%d reward='%s'",
            node.id.c_str(), node.name.c_str(),
            (int)node.prerequisites.size(), (int)node.opposites.size(),
            (int)node.houses.size(), (int)node.buildPrerequisites.size(),
            node.rewardSuperWeapon.c_str());
    }

    Log("FocusTreeData: loaded %d nodes from %s", (int)m_nodes.size(), iniPath.c_str());

    // 按前置关系自动布局（竖式：depth 越大越靠下，同层横向排）
    ComputeLayout();

    // 解析超武 -> 国策 依赖表
    m_swLinks.clear();
    auto itLinks = g_ini.find("superweaponlinks");
    if (itLinks != g_ini.end())
    {
        for (const auto& kv : itLinks->second)
            m_swLinks[kv.first] = kv.second;

        Log("FocusTreeData: loaded %d superweapon links", (int)m_swLinks.size());
    }

    return !m_nodes.empty();
}

void FocusTreeData::ComputeLayout()
{
    const int kNodeW = 150;
    const int kNodeH = 52;
    const int kGapX = 40;
    const int kGapY = 80;

    // 迭代计算 depth（处理任意顺序的节点）
    std::map<std::string, int> depth;
    for (const auto& n : m_nodes)
        depth[n.id] = 0;

    for (int guard = 0; guard < 256; ++guard)
    {
        bool changed = false;

        for (const auto& n : m_nodes)
        {
            int d = 0;
            for (const auto& p : n.prerequisites)
            {
                auto it = depth.find(p);
                if (it != depth.end() && it->second + 1 > d)
                    d = it->second + 1;
            }

            if (d > depth[n.id])
            {
                depth[n.id] = d;
                changed = true;
            }
        }

        if (!changed)
            break;
    }

    // 按 depth 分组，同层横向排列
    std::map<int, int> rowIndex;

    for (auto& n : m_nodes)
    {
        int d = depth[n.id];
        int idx = rowIndex[d]++;

        n.posX = 40 + idx * (kNodeW + kGapX);
        n.posY = 40 + d * (kNodeH + kGapY);

        Log("FocusTreeData: layout '%s' depth=%d -> (%d,%d)", n.id.c_str(), d, n.posX, n.posY);
    }
}

const FocusNode* FocusTreeData::FindNode(const std::string& id) const
{
    for (const auto& n : m_nodes)
    {
        if (n.id == id)
            return &n;
    }
    return nullptr;
}
