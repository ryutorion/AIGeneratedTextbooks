#include "CrashBucket.h"

#include <CppUnitTest.h>

#include <string>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(CrashBucketTests)
{
public:
    TEST_METHOD(SameCauseGetsSameKey)
    {
        const CrashFacts a{.errorCode = 7, .pixBucket = "Hang at 0x1F00", .shader = "DrillWalk", .marker = "負荷 4 ms"};
        CrashFacts b = a;
        b.pixBucket = "Hang at 0xABCDEF";
        b.marker = "負荷 12 ms";
        Assert::AreEqual(MakeBucketKey(a), MakeBucketKey(b));
    }

    TEST_METHOD(DifferentShaderGetsDifferentKey)
    {
        const CrashFacts a{.errorCode = 7, .shader = "MaterialPS1"};
        const CrashFacts b{.errorCode = 7, .shader = "MaterialPS2"};
        Assert::IsTrue(MakeBucketKey(a) != MakeBucketKey(b));
    }

    TEST_METHOD(ShowsMissingFacts)
    {
        Assert::AreEqual(std::string("9|不明|不明|不明"), MakeBucketKey({.errorCode = 9}));
    }

    TEST_METHOD(ReplacesNumbers)
    {
        Assert::AreEqual(std::string("負荷 # ms, #"), RemoveChangingNumbers("負荷 12 ms, 0x1F00"));
    }
};
