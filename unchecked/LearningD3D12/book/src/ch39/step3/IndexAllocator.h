#pragma once

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <optional>

// 0から並ぶ番号を、続けて何個かまとめて貸し出す。返された番号は、隣とつなげて使い回す。
class IndexAllocator
{
public:
    explicit IndexAllocator(std::uint32_t capacity) : freeCount_(capacity) { free_.emplace(0u, capacity); }

    // 続いたcount個を貸し出し、先頭を返す。空きが足りないか、細切れで続いていなければ、空を返す。
    std::optional<std::uint32_t> Allocate(std::uint32_t count)
    {
        for (auto range = free_.begin(); range != free_.end(); ++range) // 前から探して、最初に収まる所を使う
        {
            const auto [first, size] = *range;
            if (size >= count)
            {
                free_.erase(range);
                if (size > count)
                {
                    free_.emplace(first + count, size - count);
                }
                freeCount_ -= count;
                return first;
            }
        }
        return std::nullopt;
    }

    void Free(std::uint32_t first, std::uint32_t count)
    {
        freeCount_ += count;
        const auto next = free_.lower_bound(first);
        if (next != free_.end() && first + count == next->first) // 後ろの空きとつながる
        {
            count += next->second;
            free_.erase(next);
        }
        const auto after = free_.lower_bound(first);
        if (after != free_.begin())
        {
            if (const auto before = std::prev(after); before->first + before->second == first) // 前の空きとつながる
            {
                before->second += count;
                return;
            }
        }
        free_.emplace(first, count);
    }

    std::uint32_t FreeCount() const { return freeCount_; }

    // 続いている空きのうち、いちばん長いもの。これより多くは、一度に貸せない。
    std::uint32_t LargestFree() const
    {
        std::uint32_t largest = 0;
        for (const auto& [first, size] : free_)
        {
            largest = std::max(largest, size);
        }
        return largest;
    }

private:
    std::map<std::uint32_t, std::uint32_t> free_; // 空いている範囲の、先頭と個数
    std::uint32_t freeCount_ = 0;
};
