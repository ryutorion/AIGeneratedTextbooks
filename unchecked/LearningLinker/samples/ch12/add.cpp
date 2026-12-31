int offset = 10;

// main.cpp の helper と同じ名前だが、別の関数。
static int helper(int x) {
    return x;
}

int add(int a, int b) {
    return helper(a) + helper(b);
}
