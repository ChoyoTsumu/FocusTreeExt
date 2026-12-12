#include "Log.h"
#include <windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <cwchar>

static char g_logPath[MAX_PATH] = { 0 };
static CRITICAL_SECTION g_logCs;
static bool g_logCsInit = false;

static void EnsureLogPath()
{
    if (g_logPath[0] != 0)
        return;

    HMODULE hModule = nullptr;
    GetModuleHandleExA(
        GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCSTR)&EnsureLogPath,
        &hModule);

    char dllPath[MAX_PATH] = { 0 };
    GetModuleFileNameA(hModule, dllPath, MAX_PATH);

    char* lastSlash = strrchr(dllPath, '\\');
    if (lastSlash)
        *(lastSlash + 1) = '\0';
    else
        dllPath[0] = '\0';

    strcpy_s(g_logPath, dllPath);
    strcat_s(g_logPath, "focustree.log");
}

void LogInit()
{
    if (!g_logCsInit)
    {
        InitializeCriticalSection(&g_logCs);
        g_logCsInit = true;
    }
    EnsureLogPath();
    Log("==== FocusTreeExt log started ====");
}

void Log(const char* fmt, ...)
{
    if (!g_logCsInit)
        return;

    char buf[2048];
    va_list args;
    va_start(args, fmt);
    vsnprintf(buf, sizeof(buf), fmt, args);
    va_end(args);

    EnterCriticalSection(&g_logCs);

    EnsureLogPath();

    FILE* f = nullptr;
    fopen_s(&f, g_logPath, "a");
    if (f)
    {
        SYSTEMTIME st;
        GetLocalTime(&st);
        fprintf(f, "[%02d:%02d:%02d.%03d] %s\n",
            st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, buf);
        fclose(f);
    }

    LeaveCriticalSection(&g_logCs);
}

void LogW(const wchar_t* fmt, ...)
{
    wchar_t buf[2048];
    va_list args;
    va_start(args, fmt);
    vswprintf(buf, 2048, fmt, args);
    va_end(args);

    char utf8[4096];
    WideCharToMultiByte(CP_UTF8, 0, buf, -1, utf8, sizeof(utf8), nullptr, nullptr);
    Log("%s", utf8);
}

std::string ToHex(unsigned int v)
{
    char buf[16];
    sprintf_s(buf, "%08X", v);
    return std::string(buf);
}
