struct Counter {
    int value;
    explicit Counter(int start) : value(start) {}
};

int read_start();

// main より前に、コンストラクターの呼び出しが必要。
Counter counter(read_start());

int main() {
    return counter.value;
}
