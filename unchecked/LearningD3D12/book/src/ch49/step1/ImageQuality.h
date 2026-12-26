#pragma once

#include "Image.h"

// 元の画像と、非可逆の変換をした後の画像の近さ。単位はデシベルで、大きいほど近い。まったく同じなら無限大。
// 赤、緑、青の値を、sRGBのまま比べる。
double Psnr(const Image& original, const Image& converted);
