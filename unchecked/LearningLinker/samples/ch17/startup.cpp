// CRTの代わりに、グローバルコンストラクターを呼んでから main を呼ぶ。
using Initializer = void (*)();

#pragma section(".CRT$XCA", long, read)
#pragma section(".CRT$XCZ", long, read)
extern "C" __declspec(allocate(".CRT$XCA")) Initializer initializers_begin[] = {nullptr};
extern "C" __declspec(allocate(".CRT$XCZ")) Initializer initializers_end[] = {nullptr};

int main();

extern "C" int entry() {
    for (Initializer* p = initializers_begin; p < initializers_end; ++p) {
        if (*p) (*p)();
    }
    return main();
}
