#pragma section("my_long_section", read)
__declspec(allocate("my_long_section")) extern const int answer = 42;

static int counter;
extern int shared;

int exactly8() {
    return ++counter + shared + answer;
}
