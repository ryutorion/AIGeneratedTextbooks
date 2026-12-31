// 配列を0で初期化し、構造体を複製する。
struct Table {
    int values[500];
};

static int sum(const volatile Table& table) {
    int total = 0;
    for (int i = 0; i < 500; ++i) total += table.values[i];
    return total;
}

Table source;

extern "C" int entry() {
    Table table = {};
    table.values[3] = 42;
    source = table;
    return sum(source);
}
