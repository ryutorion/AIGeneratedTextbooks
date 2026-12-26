#pragma once

#include <windows.h>
#include <d3d12.h>

#include <cstddef>
#include <filesystem>
#include <vector>

// 画像の一部の段を、描画と並行に読み込む係。読む方法は、派生クラスで決める。描画のスレッドから使う。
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

    struct Job
    {
        std::size_t index = 0;             // 画像の番号
        UINT firstMip = 0;                 // この段から
        UINT mipCount = 1;                 // この数だけ読む
        ID3D12Resource* texture = nullptr; // 書き込む先。すべての段を持ち、使い方はCommon
        ID3D12Fence* fence = nullptr;      // この印がfenceValueになるまで、書き込まない
        UINT64 fenceValue = 0;
    };
    // 読み込みを頼む。同じ画像は、受け取るまで重ねて頼まないこと。textureは、受け取るまで壊さないこと。
    virtual void Request(const Job& job) = 0;

    // ここまでに頼んだ分を始める。終わるのは待たない。
    virtual void Submit() = 0;

    // 取り消してみる。間に合わないこともある。どちらでも、終わったらTakeFinishedで受け取ること。
    virtual void Cancel(std::size_t index) = 0;

    struct Result
    {
        std::size_t index = 0;
        bool isCancelled = false; // trueなら、中身は途中かもしれないので、使わない
    };
    // 前に呼んでから終わった分を受け取る。失敗した物があれば、例外を投げる。
    virtual std::vector<Result> TakeFinished() = 0;
};
