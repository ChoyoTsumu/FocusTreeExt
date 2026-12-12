#include "PcxLoader.h"

#include <fstream>
#include <iterator>

// PCX 文件格式：
//   头 128 字节：[0]=0x0A, [3]=bitsPerPixel, [4..11]=xmin,ymin,xmax,ymax, [65]=nPlanes, [66..67]=bytesPerLine
//   图像数据：RLE（高 2 位 0xC0 = 重复次数，低 6 位）
//   8 位单平面时，末尾 768 字节为 256 色调色板
//   24 位（3 平面）时，每行依次 R/G/B 三个平面
bool LoadPcxFromMemory(const unsigned char* data, size_t size,
                       int& outW, int& outH,
                       std::vector<unsigned short>& outPixels)
{
    if (!data || size < 128 || data[0] != 0x0A)
        return false;

    const int xmin = data[4] | (data[5] << 8);
    const int ymin = data[6] | (data[7] << 8);
    const int xmax = data[8] | (data[9] << 8);
    const int ymax = data[10] | (data[11] << 8);
    const int bpp = data[3];
    const int planes = data[65];
    const int bytesPerLine = data[66] | (data[67] << 8);

    const int w = xmax - xmin + 1;
    const int h = ymax - ymin + 1;

    if (w <= 0 || h <= 0 || w > 2048 || h > 2048)
        return false;

    if (bpp != 8 || (planes != 1 && planes != 3) || bytesPerLine < w)
        return false;

    // RLE 解码到索引缓冲（每个平面每行 bytesPerLine 字节）
    const size_t total = (size_t)bytesPerLine * planes * h;
    std::vector<unsigned char> idx(total, 0);

    size_t pos = 128;
    size_t out = 0;

    while (out < total && pos < size)
    {
        unsigned char b = data[pos++];

        if ((b & 0xC0) == 0xC0)
        {
            int run = b & 0x3F;
            if (pos >= size)
                break;
            unsigned char v = data[pos++];
            for (int i = 0; i < run && out < total; ++i)
                idx[out++] = v;
        }
        else
        {
            idx[out++] = b;
        }
    }

    if (out < total)
        return false;

    outW = w;
    outH = h;
    outPixels.resize((size_t)w * h);

    if (planes == 3)
    {
        // 24 位：每行 R 平面、G 平面、B 平面
        for (int y = 0; y < h; ++y)
        {
            const unsigned char* rowR = &idx[((size_t)y * 3 + 0) * bytesPerLine];
            const unsigned char* rowG = &idx[((size_t)y * 3 + 1) * bytesPerLine];
            const unsigned char* rowB = &idx[((size_t)y * 3 + 2) * bytesPerLine];

            for (int x = 0; x < w; ++x)
            {
                unsigned char r = rowR[x];
                unsigned char g = rowG[x];
                unsigned char b = rowB[x];

                outPixels[(size_t)y * w + x] =
                    (unsigned short)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
            }
        }
    }
    else
    {
        // 8 位：末尾 768 字节调色板
        const unsigned char* pal = nullptr;
        if (size >= 128 + 768)
            pal = data + size - 768;

        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                unsigned char c = idx[(size_t)y * bytesPerLine + x];

                unsigned char r, g, b;
                if (pal)
                {
                    r = pal[c * 3 + 0];
                    g = pal[c * 3 + 1];
                    b = pal[c * 3 + 2];
                }
                else
                {
                    r = g = b = c;
                }

                outPixels[(size_t)y * w + x] =
                    (unsigned short)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3));
            }
        }
    }

    return true;
}

bool LoadPcx(const std::string& path, int& outW, int& outH, std::vector<unsigned short>& outPixels)
{
    std::ifstream f(path.c_str(), std::ios::binary);
    if (!f)
        return false;

    std::vector<unsigned char> data((std::istreambuf_iterator<char>(f)),
                                     std::istreambuf_iterator<char>());

    return LoadPcxFromMemory(data.data(), data.size(), outW, outH, outPixels);
}
