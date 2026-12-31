#include <gtest/gtest.h>

// main は、gtest_main.lib にある。
TEST(Sum, OnePlusTwo) {
    EXPECT_EQ(1 + 2, 3);
}
