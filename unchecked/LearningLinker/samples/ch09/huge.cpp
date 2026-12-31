// 合わせて2GBを超える、初期値のない変数。
extern "C" char huge1[0x7FFFFFFF] = {};
extern "C" char huge2[0x7FFFFFFF] = {};

extern "C" int entry() {
    return 42;
}
