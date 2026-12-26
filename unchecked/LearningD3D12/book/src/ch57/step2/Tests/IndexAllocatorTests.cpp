#include "IndexAllocator.h"

#include <CppUnitTest.h>

#include <cstdint>
#include <random>
#include <utility>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(IndexAllocatorTests)
{
public:
    TEST_METHOD(ReusesFreedRange)
    {
        IndexAllocator allocator(8);
        Assert::IsTrue(allocator.Allocate(3) == 0u);
        Assert::IsTrue(allocator.Allocate(5) == 3u);
        Assert::IsFalse(allocator.Allocate(1).has_value());
        allocator.Free(0, 3);
        Assert::IsTrue(allocator.Allocate(2) == 0u);
        Assert::IsTrue(allocator.Allocate(1) == 2u);
    }

    TEST_METHOD(JoinsNeighbors)
    {
        IndexAllocator allocator(9);
        allocator.Allocate(3);
        allocator.Allocate(3);
        allocator.Allocate(3);
        allocator.Free(0, 3);
        allocator.Free(6, 3);
        Assert::AreEqual(6u, allocator.FreeCount());
        Assert::AreEqual(3u, allocator.LargestFree());
        Assert::IsFalse(allocator.Allocate(4).has_value()); // 6個空いているが、続いていない
        allocator.Free(3, 3);                               // 真ん中が返り、3つの範囲がつながる
        Assert::IsTrue(allocator.Allocate(9) == 0u);
    }

    TEST_METHOD(NeverOverlaps)
    {
        IndexAllocator allocator(256);
        std::mt19937 random(1);
        std::vector<bool> used(256);
        std::vector<std::pair<std::uint32_t, std::uint32_t>> ranges;
        for (int step = 0; step < 5000; ++step)
        {
            if (random() % 2 == 0)
            {
                const std::uint32_t count = 1 + random() % 16;
                if (const auto first = allocator.Allocate(count))
                {
                    for (std::uint32_t i = *first; i < *first + count; ++i)
                    {
                        Assert::IsFalse(used.at(i));
                        used[i] = true;
                    }
                    ranges.emplace_back(*first, count);
                }
            }
            else if (!ranges.empty())
            {
                std::swap(ranges[random() % ranges.size()], ranges.back());
                const auto [first, count] = ranges.back();
                ranges.pop_back();
                allocator.Free(first, count);
                for (std::uint32_t i = first; i < first + count; ++i)
                {
                    used[i] = false;
                }
            }
        }
        for (const auto& [first, count] : ranges)
        {
            allocator.Free(first, count);
        }
        Assert::AreEqual(256u, allocator.FreeCount());
        Assert::IsTrue(allocator.Allocate(256) == 0u); // 全部返せば、1つの範囲に戻る
    }
};
