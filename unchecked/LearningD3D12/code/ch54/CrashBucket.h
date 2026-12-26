#pragma once

#include <string>
#include <string_view>

// 1つのダンプから取り出した、分類に使う事実。分からない物は空。
struct CrashFacts
{
    unsigned errorCode = 0; // D3D12_DEVICE_ERROR_CODE
    std::string pixBucket;  // PIXが付けた種類
    std::string shader;     // 止まっていたシェーダーの名前。名前が分からなければハッシュ
    std::string marker;     // 止まった場所を囲む目印
};

// 同じ原因と思われるダンプを、同じ文字にする。
std::string MakeBucketKey(const CrashFacts& facts);

// 回ごとに変わる数字と番地を、#に置き換える。例: "負荷 12 ms, 0x1F00" → "負荷 # ms, #"
std::string RemoveChangingNumbers(std::string_view text);
