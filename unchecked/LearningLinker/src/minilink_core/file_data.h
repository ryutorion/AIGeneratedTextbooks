#pragma once

#include <algorithm>
#include <cstddef>
#include <memory>
#include <span>
#include <utility>
#include <vector>

namespace minilink {

// 読み込んだファイルの中身。オブジェクトを複製しても、中身は複製せずに共有する。
// 最後の1つが壊されたときに、中身を解放する。
class FileData {
public:
    FileData() = default;
    FileData(std::vector<std::byte> bytes) {
        auto owner = std::make_shared<const std::vector<std::byte>>(std::move(bytes));
        bytes_ = *owner;
        owner_ = std::move(owner);
    }
    // bytes は、owner が残っている間だけ使える。
    FileData(std::shared_ptr<const void> owner, std::span<const std::byte> bytes)
        : owner_(std::move(owner)), bytes_(bytes) {}

    // 中身の一部だけを見せる。part は、この中を指していること。
    FileData share(std::span<const std::byte> part) const { return {owner_, part}; }

    operator std::span<const std::byte>() const { return bytes_; }
    const std::byte* data() const { return bytes_.data(); }
    std::size_t size() const { return bytes_.size(); }

    // 中身を比べる。
    friend bool operator==(const FileData& a, const FileData& b) {
        return std::ranges::equal(a.bytes_, b.bytes_);
    }

private:
    std::shared_ptr<const void> owner_;
    std::span<const std::byte> bytes_;
};

}  // namespace minilink
