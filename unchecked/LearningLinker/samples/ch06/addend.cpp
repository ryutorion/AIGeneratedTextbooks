int numbers[4] = {10, 20, 30, 40};
int* third = &numbers[2];
int flag;

int read_second() {
    return numbers[1];
}

void set_flag() {
    flag = 100000;
}

bool is_seven() {
    return flag == 7;
}
