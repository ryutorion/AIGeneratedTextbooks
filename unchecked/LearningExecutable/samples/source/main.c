extern int add(int, int);
int (*fp)(int, int) = add;
int main(void) { return fp(1, 2) + add(3, 4); }
