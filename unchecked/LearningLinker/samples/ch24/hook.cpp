// hook の定義がどこにもなければ、代わりに default_hook を使う。
#pragma comment(linker, "/ALTERNATENAME:hook=default_hook")

extern "C" int hook();
extern "C" int default_hook() {
    return 42;
}

extern "C" int entry() {
    return hook();
}
