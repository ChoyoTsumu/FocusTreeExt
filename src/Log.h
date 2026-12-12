#pragma once
#include <string>

// 日志输出到 DLL 所在目录的 focustree.log
void LogInit();
void Log(const char* fmt, ...);
void LogW(const wchar_t* fmt, ...);

// 布尔/枚举等常用格式
std::string ToHex(unsigned int v);
