int c();
int d();

extern "C" int entry() {
    return c() + d();
}
