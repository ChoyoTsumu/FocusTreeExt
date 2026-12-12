#pragma once
#include <string>
#include <vector>

// 从内存数据解码 PCX（8 位 256 色 + RLE）
bool LoadPcxFromMemory(const unsigned char* data, size_t size,
                       int& outW, int& outH,
                       std::vector<unsigned short>& outPixels);

// 从磁盘文件解码 PCX
bool LoadPcx(const std::string& path, int& outW, int& outH, std::vector<unsigned short>& outPixels);
