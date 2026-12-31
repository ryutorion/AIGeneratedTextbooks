extern int shared;
int numbers[2] = {40, 2};

int sum() {
    return numbers[0] + numbers[1] + shared;
}
