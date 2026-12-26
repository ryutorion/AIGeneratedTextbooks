int counter = 7;
int *pc = &counter;
int add(int a, int b) { return a + b + *pc; }
int addtwo(int a) { return add(a, 2); }
