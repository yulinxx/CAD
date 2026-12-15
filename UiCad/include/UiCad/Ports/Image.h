#pragma once

#include <QString>

#include <vector>

namespace CadUi
{
// 图片文件元数据：宽高为像素，dpi 取自文件里的物理分辨率（缺失时为 0）。
struct ImageInfo
{
    int width = 0;
    int height = 0;
    float dpiX = 0.0f;
    float dpiY = 0.0f;
    bool dpiValid = false;
    bool isValid = false;
};

// 读取图片元数据（PNG pHYs / JPEG JFIF 等）。
ImageInfo readImageInfo(const QString& filePath);

// 解码图片为 RGBA8 像素。QImage 解码失败时的兜底路径；
// 支持 webp/tiff 以及 stb_image 覆盖的常见格式。
bool loadImageToRgba(const QString& filePath, std::vector<unsigned char>& outRgba,
                     int& outWidth, int& outHeight);

// 像素尺寸按 DPI 换算成毫米；dpi 为 0 时按 96 DPI 兜底（与引擎一致）。
float pixelsToMillimeters(int pixelSize, float dpi);
} // namespace CadUi
