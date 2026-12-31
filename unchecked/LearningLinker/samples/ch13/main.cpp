int add(int a, int b);
int multiply(int a, int b);
extern int offset;

static int twice(int x) {
    return add(x, x);
}

extern "C" int entry() {
    return add(twice(10), multiply(4, 5)) + offset;
}
