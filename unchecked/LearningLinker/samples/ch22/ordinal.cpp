// ws2_32.dll の htons は、名前ではなく序数で指定される。バイトの順番を入れ替える関数。
extern "C" __declspec(dllimport) unsigned short htons(unsigned short value);

extern "C" int entry() {
    return htons(0x2A00);
}
