// 100KBのローカル配列を使う。
extern "C" int entry() {
    volatile char buffer[100 * 1024];
    buffer[0] = 40;
    buffer[sizeof(buffer) - 1] = 2;
    return buffer[0] + buffer[sizeof(buffer) - 1];
}
