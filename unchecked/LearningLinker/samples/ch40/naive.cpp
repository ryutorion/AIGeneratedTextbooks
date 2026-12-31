// 素朴に並列化したリンカー。解析が終わった順に、オブジェクトを加えてしまう。
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "minilink_core/command_line.h"
#include "minilink_core/file_system.h"
#include "minilink_core/image.h"
#include "minilink_core/linker.h"
#include "minilink_core/parallel.h"

using namespace minilink;

int main(int argc, char** argv) {
    const std::vector<std::string> args(argv + 1, argv + argc);
    Diagnostics diagnostics;
    DiskFileSystem files;
    const Options options = parse_command_line(args, files, diagnostics);
    Resolver resolver(options, files, diagnostics);
    std::mutex mutex;
    parallel_for(options.inputs.size(), choose_thread_count(options.threads), [&](std::size_t i) {
        const std::string& path = options.inputs[i];
        Diagnostics own;
        auto object = parse_object(path, files.read(path).value(), own);
        const std::scoped_lock lock(mutex);  // 壊れはしない。しかし、順序が毎回違う
        resolver.add_object(std::make_unique<ObjectFile>(std::move(object.value())));
    });
    StageTimer timer;
    const auto result = link_objects(resolver, options, timer, diagnostics);
    if (!result || !files.write(options.output, write_image(result->image))) return 1;
}
