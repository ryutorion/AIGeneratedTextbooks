#include "gmem/Version.h"

#include <gtest/gtest.h>

#include <format>

TEST(VersionTest, MatchesVersionConstants)
{
    const auto expected = std::format("{}.{}", gmem::kVersionMajor, gmem::kVersionMinor);
    EXPECT_EQ(gmem::GetVersionString(), expected);
}
