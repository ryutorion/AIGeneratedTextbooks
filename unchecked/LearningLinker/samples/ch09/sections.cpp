extern "C" const int primes[] = {2, 3, 5, 7};
extern "C" int counter = 5;
extern "C" char buffer[0x3000] = {};

extern "C" int twice(int x) {
    return x * 2;
}

extern "C" int entry() {
    return 42;
}
