#pragma once

#include <windows.h>
#include <d3d12.h>

#include <cstddef>
#include <span>
#include <string>
#include <vector>

// DREDが残した、1つのコマンドリストの記録。
struct BreadcrumbTrail
{
    UINT count = 0;     // 記録した操作の数
    UINT completed = 0; // GPUが終えた数。次の操作の番号でもある
    const D3D12_AUTO_BREADCRUMB_OP* history = nullptr; // 65,536個で1周する
    std::span<const D3D12_DRED_BREADCRUMB_CONTEXT> contexts; // 目印の文字。番号の小さい順
};

// 止まった場所を囲む目印を、外側から並べる。例: "フレーム > シーン"。目印がなければ空。
std::string FindMarkerPath(const BreadcrumbTrail& trail);

// 止まった場所の前後の操作を、1行ずつ書く。aroundは、前と後ろに何個ずつ書くか。
std::vector<std::string> DescribeBreadcrumbs(const BreadcrumbTrail& trail, UINT around);
