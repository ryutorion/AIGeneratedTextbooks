#include "minilink_core/msf.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <span>

#include "minilink_core/bytes.h"

namespace minilink {
namespace {

constexpr std::uint32_t kBlockSize = 4096;

struct SuperBlock {
    char magic[32];
    std::uint32_t block_size;
    std::uint32_t free_block_map;  // 使っている空きブロック表。1か2
    std::uint32_t block_count;
    std::uint32_t directory_size;
    std::uint32_t unknown;
    std::uint32_t directory_map;  // ディレクトリーのあるブロックの番号を並べたブロック
};
static_assert(sizeof(SuperBlock) == 56);

// 文字列の後ろに NUL が1つ加わり、ちょうど32バイトになる。
constexpr char kMagic[] =
    "Microsoft C/C++ MSF 7.00\r\n\x1A"
    "DS\0\0";
static_assert(sizeof(kMagic) == sizeof(SuperBlock::magic));

class MsfWriter {
public:
    // data を、空いているブロックに分けて書く。使ったブロックの番号を返す。
    std::vector<std::uint32_t> add(std::span<const std::byte> data) {
        std::vector<std::uint32_t> blocks;
        for (std::size_t i = 0; i < data.size(); i += kBlockSize) {
            const auto part = data.subspan(i, std::min<std::size_t>(kBlockSize, data.size() - i));
            blocks.push_back(allocate());
            std::ranges::copy(part, block(blocks.back()));
        }
        return blocks;
    }

    std::vector<std::byte> finish(std::uint32_t directory_size, std::uint32_t directory_map) {
        const auto count = static_cast<std::uint32_t>(out_.size() / kBlockSize);
        SuperBlock super{.block_size = kBlockSize,
                         .free_block_map = 1,
                         .block_count = count,
                         .directory_size = directory_size,
                         .directory_map = directory_map};
        std::memcpy(super.magic, kMagic, sizeof(kMagic));
        std::ranges::copy(std::as_bytes(std::span(&super, 1)), out_.begin());

        // 空きブロック表は、1ビットが1ブロック。0が使用中で、1が空き。
        std::vector<std::byte> map((count + kBlockSize - 1) / kBlockSize * kBlockSize,
                                   std::byte{0xFF});
        for (std::uint32_t i = 0; i < count; ++i) map[i / 8] &= ~(std::byte{1} << (i % 8));
        for (std::uint32_t i = 0; std::size_t{i} * kBlockSize + 1 < count; ++i) {
            const std::uint32_t first = i * kBlockSize + 1;
            std::ranges::copy(std::span(map).subspan(std::size_t{i} * kBlockSize, kBlockSize),
                              block(first));
            // 2つ目の表は、更新するときのもの。1回で書き終えるので使わない。
            if (first + 1 < count) std::fill_n(block(first + 1), kBlockSize, std::byte{0xFF});
        }
        return std::move(out_);
    }

private:
    std::vector<std::byte>::iterator block(std::uint32_t number) {
        return out_.begin() + static_cast<std::ptrdiff_t>(std::size_t{number} * kBlockSize);
    }

    std::uint32_t allocate() {
        // 4096ブロックごとに、2番目と3番目は空きブロック表のために空けておく。
        std::size_t number = out_.size() / kBlockSize;
        while (number % kBlockSize == 1 || number % kBlockSize == 2) ++number;
        out_.resize((number + 1) * kBlockSize);
        return static_cast<std::uint32_t>(number);
    }

    std::vector<std::byte> out_ = std::vector<std::byte>(kBlockSize * std::size_t{3});
};

}  // namespace

std::expected<std::vector<std::byte>, std::string> write_msf(
    const std::vector<std::vector<std::byte>>& streams) {
    if (streams.size() > UINT16_MAX) return std::unexpected("the PDB has too many streams");
    MsfWriter writer;
    std::vector<std::byte> directory;
    append(directory, static_cast<std::uint32_t>(streams.size()));
    for (const auto& stream : streams) {
        if (stream.size() > INT32_MAX) return std::unexpected("a PDB stream is larger than 2 GB");
        append(directory, static_cast<std::uint32_t>(stream.size()));
    }
    for (const auto& stream : streams) {
        for (const std::uint32_t number : writer.add(stream)) append(directory, number);
    }

    std::vector<std::byte> map;
    for (const std::uint32_t number : writer.add(directory)) append(map, number);
    // 番号の並びは、1ブロックに収まらなければならない。
    if (map.size() > kBlockSize) return std::unexpected("the PDB has too many blocks");
    const std::uint32_t directory_map = writer.add(map).front();
    return writer.finish(static_cast<std::uint32_t>(directory.size()), directory_map);
}

}  // namespace minilink
