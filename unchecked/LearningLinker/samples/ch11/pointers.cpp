int values[3] = {40, 2, 7};
int* first = &values[0];
int* second = &values[1];

int add(int a, int b) {
    return a + b;
}

int (*operations[])(int, int) = {add};

extern "C" int entry() {
    return operations[0](*first, *second);
}
