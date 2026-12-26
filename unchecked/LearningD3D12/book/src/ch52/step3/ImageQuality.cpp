#include "ImageQuality.h"

#include <cmath>
#include <cstddef>
#include <limits>
#include <stdexcept>

double Psnr(const Image& original, const Image& converted)
{
    if (original.pixels.size() != converted.pixels.size() || original.pixels.empty())
    {
        throw std::invalid_argument("大きさの違う画像は比べられません");
    }
    double sum = 0.0;
    for (std::size_t i = 0; i < original.pixels.size(); ++i)
    {
        if (i % Image::BytesPerPixel != 3) // 不透明度は比べない
        {
            const double difference = std::to_integer<int>(original.pixels[i]) - std::to_integer<int>(converted.pixels[i]);
            sum += difference * difference;
        }
    }
    if (sum == 0.0)
    {
        return std::numeric_limits<double>::infinity();
    }
    const double valueCount = static_cast<double>(original.pixels.size() / Image::BytesPerPixel * 3);
    return 10.0 * std::log10(255.0 * 255.0 * valueCount / sum);
}
