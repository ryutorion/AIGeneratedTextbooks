int a();
int b();

extern "C" int entry() {
    return a() + b();
}
