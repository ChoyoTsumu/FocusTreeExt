#pragma once
#include <string>

// UTF-8 <-> UTF-16 转换（Windows API 内部统一用 UTF-16）
std::wstring Utf8ToWide(const std::string& utf8);
std::string WideToUtf8(const std::wstring& wide);

// 把任意 ANSI/UTF-8 字节串规范成 UTF-8（用于读 INI 的兜底）
std::string ToUtf8(const std::string& raw);

// 带颜色的文本解析结果
struct ColoredText
{
    std::wstring text;      // 去掉颜色代码后的文本
    unsigned short color;   // 16 位 RGB565 颜色
};

// 解析 Minecraft 风格的颜色代码（支持 § 和 & 前缀）：
//   §0-§f / &0-&f 对应 16 种颜色，默认 defaultColor
// 返回去掉颜色代码的文本 + 最后一个颜色代码指定的颜色。
ColoredText ParseColoredText(const std::string& utf8, unsigned short defaultColor);

