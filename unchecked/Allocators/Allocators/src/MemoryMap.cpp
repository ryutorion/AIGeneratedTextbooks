#include "gmem/MemoryMap.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdio>

namespace gmem {

std::size_t MemoryMap::UsedBytes() const noexcept
{
    std::size_t bytes = 0;
    for (const MemoryMapBlock& block : m_blocks)
    {
        bytes += block.used ? block.size : 0;
    }
    return bytes;
}

std::size_t MemoryMap::FreeBytes() const noexcept
{
    std::size_t bytes = 0;
    for (const MemoryMapBlock& block : m_blocks)
    {
        bytes += block.used ? 0 : block.size;
    }
    return bytes;
}

std::size_t MemoryMap::FreeBlockCount() const noexcept
{
    return static_cast<std::size_t>(std::ranges::count(m_blocks, false, &MemoryMapBlock::used));
}

std::size_t MemoryMap::LargestFreeBlock() const noexcept
{
    std::size_t largest = 0;
    for (const MemoryMapBlock& block : m_blocks)
    {
        if (!block.used)
        {
            largest = std::max(largest, block.size);
        }
    }
    return largest;
}

double MemoryMap::Fragmentation() const noexcept
{
    const std::size_t freeBytes = FreeBytes();
    return freeBytes == 0 ? 0.0 : 1.0 - static_cast<double>(LargestFreeBlock()) / static_cast<double>(freeBytes);
}

std::vector<float> MemoryMap::Occupancy(std::size_t cells) const
{
    std::vector<double> usedBytes(cells, 0.0);
    if (cells == 0 || m_capacity == 0)
    {
        return {};
    }
    const double cellSize = static_cast<double>(m_capacity) / static_cast<double>(cells);

    // 使用中のブロックが重なる区画に、重なったバイト数を足す
    for (const MemoryMapBlock& block : m_blocks)
    {
        if (!block.used)
        {
            continue;
        }
        const double begin = static_cast<double>(block.offset);
        const double end = static_cast<double>(block.offset + block.size);
        auto first = static_cast<std::size_t>(begin / cellSize);
        auto last = std::min(static_cast<std::size_t>(end / cellSize), cells - 1);
        for (std::size_t cell = first; cell <= last; ++cell)
        {
            const double cellBegin = static_cast<double>(cell) * cellSize;
            const double overlap = std::min(end, cellBegin + cellSize) - std::max(begin, cellBegin);
            usedBytes[cell] += std::max(overlap, 0.0);
        }
    }

    std::vector<float> occupancy(cells);
    for (std::size_t cell = 0; cell < cells; ++cell)
    {
        occupancy[cell] = static_cast<float>(std::min(usedBytes[cell] / cellSize, 1.0));
    }
    return occupancy;
}

std::string MemoryMap::RenderText(std::size_t columns, std::size_t rows) const
{
    const std::vector<float> occupancy = Occupancy(columns * rows);
    std::string text;
    text.reserve((columns + 1) * rows);
    for (std::size_t row = 0; row < rows; ++row)
    {
        for (std::size_t column = 0; column < columns; ++column)
        {
            const float value = occupancy[row * columns + column];
            // 少しでも使われていれば '.' にしない（小さなブロックを見落とさない）
            text += value >= 0.999f ? '#' : value >= 0.5f ? '+' : value > 0.0f ? ':' : '.';
        }
        text += '\n';
    }
    return text;
}

bool MemoryMap::WriteBmp(const char* path, std::size_t width, std::size_t height) const
{
    const std::vector<float> occupancy = Occupancy(width * height);
    const std::size_t rowBytes = (width * 3 + 3) & ~std::size_t{3}; // 各行は 4 バイトの倍数にそろえる
    const std::size_t imageBytes = rowBytes * height;

    std::FILE* file = nullptr;
    if (fopen_s(&file, path, "wb") != 0 || file == nullptr)
    {
        return false;
    }

    auto put16 = [file](std::uint16_t v) { std::fwrite(&v, sizeof(v), 1, file); };
    auto put32 = [file](std::uint32_t v) { std::fwrite(&v, sizeof(v), 1, file); };

    // BITMAPFILEHEADER（14 バイト）と BITMAPINFOHEADER（40 バイト）
    put16(0x4D42); // "BM"
    put32(static_cast<std::uint32_t>(54 + imageBytes));
    put32(0);
    put32(54);
    put32(40);
    put32(static_cast<std::uint32_t>(width));
    put32(static_cast<std::uint32_t>(-static_cast<std::int32_t>(height))); // 負の高さ：上の行から順に並べる
    put16(1);
    put16(24);
    put32(0); // 圧縮なし
    put32(static_cast<std::uint32_t>(imageBytes));
    put32(2835); // 72 DPI
    put32(2835);
    put32(0);
    put32(0);

    // 空きは暗い青、使用中は橙。使用率で色を混ぜる
    std::vector<std::uint8_t> row(rowBytes, 0);
    for (std::size_t y = 0; y < height; ++y)
    {
        for (std::size_t x = 0; x < width; ++x)
        {
            const float t = occupancy[y * width + x];
            auto mix = [t](float freeValue, float usedValue) {
                return static_cast<std::uint8_t>(freeValue + (usedValue - freeValue) * t);
            };
            row[x * 3 + 0] = mix(80.0f, 40.0f);   // B
            row[x * 3 + 1] = mix(40.0f, 140.0f);  // G
            row[x * 3 + 2] = mix(30.0f, 240.0f);  // R
        }
        std::fwrite(row.data(), 1, rowBytes, file);
    }
    std::fclose(file);
    return true;
}

std::array<std::size_t, 64> MemoryMap::FreeSizeHistogram() const noexcept
{
    std::array<std::size_t, 64> histogram{};
    for (const MemoryMapBlock& block : m_blocks)
    {
        if (!block.used && block.size != 0)
        {
            ++histogram[static_cast<std::size_t>(std::bit_width(block.size) - 1)];
        }
    }
    return histogram;
}

} // namespace gmem
