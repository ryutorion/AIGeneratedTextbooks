#pragma once

#include <optional>

#include "minilink_core/command_line.h"
#include "minilink_core/diagnostics.h"
#include "minilink_core/image.h"
#include "minilink_core/layout.h"
#include "minilink_core/resolver.h"
#include "minilink_core/stage_timer.h"

namespace minilink {

struct LinkResult {
    Image image;
    Layout layout;  // resolver の中のオブジェクトを指す
};

// 集めた入力をつなぎ、実行可能ファイルの内容を作る。失敗したら値を返さない。
// 不要なセクションの live を false に変え、リンカーが作るオブジェクトを入力に加える。
// 段階ごとの時間を timer に加える。
std::optional<LinkResult> link_objects(Resolver& resolver, const Options& options,
                                       StageTimer& timer, Diagnostics& diagnostics);

}  // namespace minilink
