int add(int a, int b);
extern int offset;

static int helper(int x) {
    return x + offset;
}

extern "C" int entry() {
    return add(helper(30), 2);
}
