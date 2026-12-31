/* 初期値も extern もない宣言（仮定義）。 */
int total;
int table[10];

void add(int value);

int entry(void) {
    add(40);
    add(2);
    return total + table[9];
}
