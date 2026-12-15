#include "UiCad/Ports/Image.h"

#include "FileIO/ImageUtils.h"

namespace CadUi
{
ImageInfo readImageInfo(const QString& filePath)
{
    const Fio::ImageInfo info = Fio::readImageInfo(filePath.toUtf8().constData());
    ImageInfo result;
    result.width = info.width;
    result.height = info.height;
    result.dpiX = info.dpiX;
    result.dpiY = info.dpiY;
    result.dpiValid = info.dpiValid;
    result.isValid = info.isValid;
    return result;
}

bool loadImageToRgba(const QString& filePath, std::vector<unsigned char>& outRgba,
                     int& outWidth, int& outHeight)
{
    return Fio::loadImageToRgba(filePath.toUtf8().constData(), outRgba, outWidth, outHeight);
}

float pixelsToMillimeters(int pixelSize, float dpi)
{
    return Fio::pixelsToUnit(pixelSize, dpi, Fio::UnitType::Millimeter);
}
} // namespace CadUi
