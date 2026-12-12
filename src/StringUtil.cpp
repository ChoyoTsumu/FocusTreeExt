#include "StringUtil.h"
#include <windows.h>

std::wstring Utf8ToWide(const std::string& utf8)
{
    if (utf8.empty())
        return std::wstring();

    int len = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), nullptr, 0);
    if (len <= 0)
        return std::wstring();

    std::wstring out((size_t)len, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), (int)utf8.size(), &out[0], len);
    return out;
}

std::string WideToUtf8(const std::wstring& wide)
{
    if (wide.empty())
        return std::string();

    int len = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(),
        nullptr, 0, nullptr, nullptr);
    if (len <= 0)
        return std::string();

    std::string out((size_t)len, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), (int)wide.size(),
        &out[0], len, nullptr, nullptr);
    return out;
}

std::string ToUtf8(const std::string& raw)
{
    if (raw.empty())
        return raw;

    // 已经是合法 UTF-8 就原样返回
    int wlen = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
        raw.c_str(), (int)raw.size(), nullptr, 0);
    if (wlen > 0)
        return raw;

    // 否则按系统 ANSI 代码页解释，再转 UTF-8
    int alen = MultiByteToWideChar(CP_ACP, 0, raw.c_str(), (int)raw.size(), nullptr, 0);
    if (alen <= 0)
        return raw;

    std::wstring w((size_t)alen, L'\0');
    MultiByteToWideChar(CP_ACP, 0, raw.c_str(), (int)raw.size(), &w[0], alen);
    return WideToUtf8(w);
}

namespace
{
    unsigned short ColorFromCode(char c, unsigned short def)
    {
        switch (c)
        {
        case '0': return 0x0000; // 黑
        case '1': return 0x0010; // 深蓝
        case '2': return 0x0400; // 深绿
        case '3': return 0x0410; // 深青
        case '4': return 0x8000; // 深红
        case '5': return 0x8010; // 深紫
        case '6': return 0xFD20; // 金
        case '7': return 0x8410; // 灰
        case '8': return 0x4208; // 深灰
        case '9': return 0x001F; // 蓝
        case 'a': case 'A': return 0x07E0; // 绿
        case 'b': case 'B': return 0x07FF; // 青
        case 'c': case 'C': return 0xF800; // 红
        case 'd': case 'D': return 0xF81F; // 品红
        case 'e': case 'E': return 0xFFE0; // 黄
        case 'f': case 'F': return 0xFFFF; // 白
        default: return def;
        }
    }
}

ColoredText ParseColoredText(const std::string& utf8, unsigned short defaultColor)
{
    std::string out;
    out.reserve(utf8.size());

    unsigned short color = defaultColor;

    for (size_t i = 0; i < utf8.size(); )
    {
        unsigned char c = (unsigned char)utf8[i];

        // §（UTF-8: C2 A7）后跟颜色代码
        if (c == 0xC2 && i + 2 < utf8.size() && (unsigned char)utf8[i + 1] == 0xA7)
        {
            color = ColorFromCode(utf8[i + 2], color);
            i += 3;
            continue;
        }

        // & 前缀（很多服务端用 & 代替 §）
        if (c == '&' && i + 1 < utf8.size())
        {
            color = ColorFromCode(utf8[i + 1], color);
            i += 2;
            continue;
        }

        out.push_back(utf8[i++]);
    }

    ColoredText result;
    result.text = Utf8ToWide(out);
    result.color = color;
    return result;
}
