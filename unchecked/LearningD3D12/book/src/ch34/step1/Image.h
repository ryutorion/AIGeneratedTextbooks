#pragma once

#include <windows.h>

#include <cstddef>
#include <string_view>
#include <vector>

// COMを使う間、生かしておく。使うスレッドごとに1つ要る。
class ComLibrary
{
public:
    ComLibrary();
    ~ComLibrary();
    ComLibrary(const ComLibrary&) = delete;
    ComLibrary& operator=(const ComLibrary&) = delete;
};

// CPUのメモリに展開した画像。1画素は、赤、緑、青、不透明度の順に1バイトずつ。
struct Image
{
    static constexpr UINT BytesPerPixel = 4;

    UINT width = 0;
    UINT height = 0;
    std::vector<std::byte> pixels; // 上の行から、隙間なく並ぶ
};

// 画像がない所に使う、1×1の白。掛けても色が変わらない。
Image WhiteImage();

// EXEの隣のAssetsフォルダーから、PNGなどの画像を読む。ComLibraryがあるスレッドで呼ぶ。
Image LoadImageFile(std::wstring_view fileName);
