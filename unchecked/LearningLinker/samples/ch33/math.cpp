extern "C" __declspec(dllexport) int add(int a, int b) {
    return a + b;
}

int make_answer() {
    return 42;
}

// 初期値を計算する関数は、DLLが読み込まれたときに、CRTが呼び出す。
extern "C" __declspec(dllexport) int answer = make_answer();

__declspec(dllexport) int twice(int value) {
    return value * 2;
}

extern "C" int hidden(int value) {
    return -value;
}
