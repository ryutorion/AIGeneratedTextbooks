int numbers[4] = {10, 20, 30, 40};
int offset = 2;
int counter;

int add(int a, int b) {
    return a + b;
}

extern "C" int entry() {
    counter = 100000;                // REL32_4
    if (counter == 7) return 1;      // REL32_1
    return add(numbers[3], offset);  // REL32
}
