#include "minilink_core/pdb_hash.h"

#include <algorithm>
#include <cstring>
#include <string>
#include <tuple>

#include "minilink_core/bytes.h"
#include "minilink_core/pdb_format.h"

namespace minilink {
namespace {

constexpr std::uint32_t kBucketCount = 4096;

std::string to_lower_ascii(std::string_view text) {
    std::string lower(text);
    for (char& c : lower) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return lower;
}

}  // namespace

std::uint32_t hash_pdb_string(std::string_view text) {
    std::uint32_t hash = 0;
    while (text.size() >= 4) {
        std::uint32_t word = 0;
        std::memcpy(&word, text.data(), 4);
        hash ^= word;
        text.remove_prefix(4);
    }
    if (text.size() >= 2) {
        std::uint16_t half = 0;
        std::memcpy(&half, text.data(), 2);
        hash ^= half;
        text.remove_prefix(2);
    }
    if (!text.empty()) hash ^= static_cast<std::uint8_t>(text[0]);
    hash |= 0x20202020;  // 英字の大文字と小文字を、同じ値にする
    hash ^= hash >> 11;
    return hash ^ (hash >> 16);
}

std::vector<std::byte> make_symbol_hash(std::span<const SymbolName> symbols) {
    struct Item {
        std::uint32_t bucket;
        std::string name;
        std::uint32_t offset;
    };
    std::vector<Item> items;
    items.reserve(symbols.size());
    for (const SymbolName& s : symbols) {
        items.push_back({hash_pdb_string(s.name) % kBucketCount, to_lower_ascii(s.name), s.offset});
    }
    // 同じ組の中は、短い名前から順に並べる。読む側は、この順を頼りに探すのをやめる。
    std::ranges::sort(items, {}, [](const Item& i) {
        return std::tuple(i.bucket, i.name.size(), std::string_view(i.name), i.offset);
    });

    // 使っている組を表すビットと、その組の最初の位置。
    std::vector<std::uint32_t> present(kBucketCount / 32 + 1);
    std::vector<std::uint32_t> starts;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i != 0 && items[i].bucket == items[i - 1].bucket) continue;
        present[items[i].bucket / 32] |= 1u << (items[i].bucket % 32);
        // 32ビット版のプログラムがメモリー上で使っていた、12バイトの構造体で数える。
        starts.push_back(static_cast<std::uint32_t>(i * 12));
    }

    std::vector<std::byte> out;
    append(out, pdb::SymbolHashHeader{.signature = 0xFFFFFFFF,
                                      .version = pdb::kSymbolHashVersion,
                                      .records_size = static_cast<std::uint32_t>(items.size() * 8),
                                      .buckets_size = static_cast<std::uint32_t>(
                                          (present.size() + starts.size()) * 4)});
    for (const Item& item : items) {
        append(out, item.offset + 1);   // 0は「なし」を表す
        append(out, std::uint32_t{1});  // 参照の数
    }
    out.append_range(std::as_bytes(std::span(present)));
    out.append_range(std::as_bytes(std::span(starts)));
    return out;
}

std::vector<std::byte> make_named_stream_map(std::span<const NamedStream> streams) {
    std::vector<std::byte> names;
    // 3分の1以上は空けておく。
    const auto capacity = static_cast<std::uint32_t>(std::max<std::size_t>(8, streams.size() * 2));
    struct Slot {
        bool used = false;
        std::uint32_t key = 0;
        std::uint32_t value = 0;
    };
    std::vector<Slot> slots(capacity);
    for (const NamedStream& stream : streams) {
        std::uint32_t i = static_cast<std::uint16_t>(hash_pdb_string(stream.name)) % capacity;
        while (slots[i].used) i = (i + 1) % capacity;  // 埋まっていれば、次を使う
        slots[i] = {true, static_cast<std::uint32_t>(names.size()), stream.number};
        append_string(names, stream.name);
    }

    std::vector<std::byte> out;
    append(out, static_cast<std::uint32_t>(names.size()));
    out.append_range(names);
    append(out, static_cast<std::uint32_t>(streams.size()));
    append(out, capacity);
    std::vector<std::uint32_t> present((capacity + 31) / 32);
    for (std::uint32_t i = 0; i < capacity; ++i) {
        if (slots[i].used) present[i / 32] |= 1u << (i % 32);
    }
    append(out, static_cast<std::uint32_t>(present.size()));
    out.append_range(std::as_bytes(std::span(present)));
    append(out, std::uint32_t{0});  // 削除した印の数
    for (const Slot& slot : slots) {
        if (!slot.used) continue;
        append(out, slot.key);
        append(out, slot.value);
    }
    append(out, std::uint32_t{0});
    return out;
}

}  // namespace minilink
