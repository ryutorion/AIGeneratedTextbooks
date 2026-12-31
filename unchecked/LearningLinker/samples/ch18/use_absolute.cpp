extern "C" char answer;

// answer は「42番地」にあることになっている。番地を整数として取り出す。
extern "C" __int64 values[] = {reinterpret_cast<__int64>(&answer)};

extern "C" int entry() {
    return static_cast<int>(values[0]);
}
