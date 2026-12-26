#include <gtest/gtest.h>

#include <cstdlib>

int main(int argc, char** argv)
{
    // abort() が呼ばれたときに、デバッグ版 CRT がダイアログを出したり
    // エラー報告を送ったりしないようにする。Death Test の子プロセスが止まらなくなるのを防ぐ。
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);

    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}
