// &target を7万個並べ、1つのセクションに7万件の再配置を作る。
int target;

#define TEN(...)                                                                               \
    __VA_ARGS__, __VA_ARGS__, __VA_ARGS__, __VA_ARGS__, __VA_ARGS__, __VA_ARGS__, __VA_ARGS__, \
        __VA_ARGS__, __VA_ARGS__, __VA_ARGS__
#define P1 &target, &target, &target, &target, &target, &target, &target
#define P2 TEN(P1)
#define P3 TEN(P2)
#define P4 TEN(P3)
#define P5 TEN(P4)

int* pointers[] = {P5};
