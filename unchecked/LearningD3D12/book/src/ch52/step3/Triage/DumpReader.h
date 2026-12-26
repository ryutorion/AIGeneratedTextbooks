#pragma once

#include "CrashBucket.h"

#include <windows.h>
#include <PixApi.h>

#include <filesystem>
#include <string>

// 1つのダンプから読み取った結果。
struct DumpReport
{
    CrashFacts facts;
    std::string executable; // どのビルドか。アプリ独自の情報から
    std::string driver;     // ドライバーの版
    std::string summary;    // PIXの短い診断
};

// storeは、StoreSymbolsの保管場所。シェーダーの名前を調べるために使う。
DumpReport ReadDump(IPixFactory* factory, const std::filesystem::path& file, const std::filesystem::path& store);
