#pragma once

#include "GpuMemory.h"

#include <cstddef>
#include <filesystem>
#include <vector>

// 画像を、描画と並行に読み込む係。読む方法は、派生クラスで決める。描画のスレッドから使う。
class TextureLoader
{
public:
    TextureLoader() = default;
    virtual ~TextureLoader() = default; // 頼んだ物が途中なら、終わるのを待つ

    TextureLoader(const TextureLoader&) = delete;
    TextureLoader& operator=(const TextureLoader&) = delete;

    // ログに出す名前。
    virtual const char* Name() const = 0;

    // ファイルを開いておく。後は、加えた順の番号（0から）で呼ぶ。
    virtual void Add(const std::filesystem::path& path) = 0;

    // 読み込みを頼む。終わるのは待たない。同じ画像は、受け取るまで重ねて頼まないこと。
    virtual void Request(std::size_t index) = 0;

    struct Result
    {
        std::size_t index = 0;
        GpuResource texture; // 転送も終わっていて、すぐに読める。使い方はCommon
    };
    // 前に呼んでから終わった分を受け取る。失敗した物があれば、例外を投げる。
    virtual std::vector<Result> TakeFinished() = 0;
};
