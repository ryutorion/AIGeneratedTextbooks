#pragma once

#include <windows.h>
#include <PixApi.h>
#include <wrl/client.h>

#include <filesystem>

// インストールされている中で、最も新しいPIXのフォルダー。見つからなければ例外を投げる。
std::filesystem::path FindPixFolder();

// PIX APIの入り口を作る。pixapi.dllは、プロセスが終わるまで読み込んだままにする。
Microsoft::WRL::ComPtr<IPixFactory> CreatePixFactory(const std::filesystem::path& folder);
