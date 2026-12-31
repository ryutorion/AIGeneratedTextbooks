extern "C" void ExitProcess(unsigned code);  // dllimport なし

extern "C" void my_exit(unsigned code) {
    ExitProcess(code);
}
