// case が多い switch 文は、飛び先の表に変わる。
static volatile int input = 5;

extern "C" int entry() {
    switch (input) {
        case 0:
            return 10;
        case 1:
            return 57;
        case 2:
            return 31;
        case 3:
            return 99;
        case 4:
            return 64;
        case 5:
            return 42;
        case 6:
            return 73;
        case 7:
            return 12;
        default:
            return 0;
    }
}
