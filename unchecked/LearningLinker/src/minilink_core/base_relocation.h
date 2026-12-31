#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace minilink {

// .reloc セクションの中身を作る。rvas は、番地そのもの（8バイト）を書いた場所。順番は問わない。
std::vector<std::byte> make_base_relocations(std::vector<std::uint32_t> rvas);

}  // namespace minilink
