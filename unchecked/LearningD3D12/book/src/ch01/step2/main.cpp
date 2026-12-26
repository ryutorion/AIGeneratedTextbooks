#include <windows.h>
#include <d3d12.h>

#include <print>

static_assert(D3D12_SDK_VERSION == 621, "Agility SDK 1.621のヘッダーが使われていません");

int main()
{
    std::println("_MSC_VER      : {}", _MSC_VER);
    std::println("_MSVC_LANG    : {}", _MSVC_LANG);
    std::println("Agility SDK   : 1.{}.x", D3D12_SDK_VERSION);
}
