#include "CsfLoader.h"
#include "StringUtil.h"
#include "Log.h"

#ifdef USE_YRPP
#include <YRpp.h>
#include <CCFileClass.h>
#include <vector>
#endif

CsfLoader& CsfLoader::Instance()
{
    static CsfLoader inst;
    return inst;
}

#ifdef USE_YRPP

bool CsfLoader::Load(const std::string& path)
{
    m_strings.clear();
    m_loaded = false;

    CCFileClass file(path.c_str());
    const int size = file.GetFileSize();

    if (size <= 24)
    {
        Log("CsfLoader: '%s' not found or too small (size=%d)", path.c_str(), size);
        return false;
    }

    std::vector<unsigned char> data((size_t)size);
    if (file.ReadBytes(data.data(), size) != size)
    {
        Log("CsfLoader: failed to read '%s'", path.c_str());
        return false;
    }

    if (memcmp(data.data(), " FSC", 4) != 0)
    {
        Log("CsfLoader: '%s' is not a CSF file", path.c_str());
        return false;
    }

    const int numLabels = *(int*)(data.data() + 12);
    size_t pos = 24;

    for (int i = 0; i < numLabels; ++i)
    {
        if (pos + 12 > data.size())
            break;

        if (memcmp(data.data() + pos, " LBL", 4) != 0)
            break;

        pos += 4;

        // label 4 字节
        char label[5] = { 0 };
        memcpy(label, data.data() + pos, 4);
        pos += 4;

        const int valueLen = *(int*)(data.data() + pos);
        pos += 4;

        if (pos + 8 > data.size())
            break;

        if (memcmp(data.data() + pos, " RTS", 4) != 0)
            break;

        pos += 4;

        const int strLen = *(int*)(data.data() + pos);
        pos += 4;

        if (strLen < 0 || pos + (size_t)strLen * 2 > data.size())
            break;

        // UTF-16LE，含结尾 null
        std::wstring text;
        if (strLen > 0)
            text.assign((const wchar_t*)(data.data() + pos), (size_t)(strLen - 1));

        pos += (size_t)strLen * 2;

        m_strings[label] = text;

        (void)valueLen;
    }

    m_loaded = !m_strings.empty();

    Log("CsfLoader: loaded '%s', %d strings", path.c_str(), (int)m_strings.size());
    return m_loaded;
}

std::wstring CsfLoader::Get(const std::string& key) const
{
    auto it = m_strings.find(key);
    if (it != m_strings.end())
        return it->second;

    return std::wstring();
}

std::wstring CsfLoader::Resolve(const std::string& text) const
{
    // Name: / TXT_ 开头视为 CSF 键
    if (text.size() > 5 &&
        (text.compare(0, 5, "Name:") == 0 || text.compare(0, 4, "TXT_") == 0))
    {
        std::wstring s = Get(text);
        if (!s.empty())
            return s;
    }

    return Utf8ToWide(text);
}

#else

bool CsfLoader::Load(const std::string& path)
{
    (void)path;
    return false;
}

std::wstring CsfLoader::Get(const std::string& key) const
{
    (void)key;
    return std::wstring();
}

std::wstring CsfLoader::Resolve(const std::string& text) const
{
    return Utf8ToWide(text);
}

#endif
