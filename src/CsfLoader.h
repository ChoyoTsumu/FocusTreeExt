#pragma once
#include <string>
#include <map>

// Westwood CSF 字符串表加载器（RA2 的 ra2md.csf / ra2.csf）
//
// CSF 格式：
//   头 24 字节： " FSC" + version + numLabels + numStrings + unused + unused
//   每个标签： " LBL" + label(4 字节 ASCII) + valueLen + " RTS" + strLen + UTF-16LE 字符串
//
// 用途：
//   1. INI 里 Name=Name:GAPOWR / TXT_XXX 时从 CSF 取文本
//   2. 建筑/单位的 UIName 字段（CSF 键）翻译成显示文本
class CsfLoader
{
public:
    static CsfLoader& Instance();

    // 从游戏文件系统加载（自动搜索 mix）
    bool Load(const std::string& path);

    bool IsLoaded() const { return m_loaded; }

    // 查 CSF 键，找不到返回空字符串
    std::wstring Get(const std::string& key) const;

    // 解析任意文本：以 Name: / TXT_ 开头则查 CSF，否则原样返回
    std::wstring Resolve(const std::string& text) const;

private:
    CsfLoader() = default;

    bool m_loaded = false;
    std::map<std::string, std::wstring> m_strings;
};
