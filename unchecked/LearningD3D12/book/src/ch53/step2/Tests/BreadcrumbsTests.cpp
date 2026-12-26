#include "Breadcrumbs.h"

#include <CppUnitTest.h>

#include <array>
#include <string>
#include <vector>

using namespace Microsoft::VisualStudio::CppUnitTestFramework;

TEST_CLASS(BreadcrumbsTests)
{
public:
    TEST_METHOD(FindsMarkersAroundStop)
    {
        const BreadcrumbTrail trail{.count = 7, .completed = 5, .history = History.data(), .contexts = Contexts};
        Assert::AreEqual(std::string("シーン > 壺"), FindMarkerPath(trail));
    }

    TEST_METHOD(IgnoresClosedMarkers)
    {
        const BreadcrumbTrail trail{.count = 7, .completed = 3, .history = History.data(), .contexts = Contexts};
        Assert::AreEqual(std::string("シーン"), FindMarkerPath(trail)); // 「影」は、もう閉じている
        const BreadcrumbTrail started{.count = 7, .completed = 0, .history = History.data(), .contexts = Contexts};
        Assert::AreEqual(std::string(), FindMarkerPath(started));
    }

    TEST_METHOD(ShowsOperationsAroundStop)
    {
        const BreadcrumbTrail trail{.count = 7, .completed = 5, .history = History.data(), .contexts = Contexts};
        const std::vector<std::string> lines = DescribeBreadcrumbs(trail, 1);
        Assert::AreEqual(std::size_t{3}, lines.size());
        Assert::AreEqual(std::string("済 4 BeginEvent 「壺」"), lines[0]);
        Assert::AreEqual(std::string("→ 5 DrawIndexedInstanced"), lines[1]);
    }

    TEST_METHOD(ReadsWrappedHistory)
    {
        // 65,536個を超えた分は、先頭から上書きされる。
        std::vector<D3D12_AUTO_BREADCRUMB_OP> history(65536, D3D12_AUTO_BREADCRUMB_OP_DISPATCH);
        history[1] = D3D12_AUTO_BREADCRUMB_OP_COPYRESOURCE; // 65,537番の操作
        const BreadcrumbTrail trail{.count = 65540, .completed = 65537, .history = history.data()};
        const std::vector<std::string> lines = DescribeBreadcrumbs(trail, 0);
        Assert::AreEqual(std::string("→ 65537 CopyResource"), lines.front());
    }

private:
    static constexpr std::array History{
        D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT, // 影
        D3D12_AUTO_BREADCRUMB_OP_ENDEVENT,
        D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT, // シーン
        D3D12_AUTO_BREADCRUMB_OP_BARRIER,
        D3D12_AUTO_BREADCRUMB_OP_BEGINEVENT, // 壺
        D3D12_AUTO_BREADCRUMB_OP_DRAWINDEXEDINSTANCED,
        D3D12_AUTO_BREADCRUMB_OP_ENDEVENT,
    };
    static constexpr std::array Contexts{
        D3D12_DRED_BREADCRUMB_CONTEXT{0, L"影"},
        D3D12_DRED_BREADCRUMB_CONTEXT{2, L"シーン"},
        D3D12_DRED_BREADCRUMB_CONTEXT{4, L"壺"},
    };
};
