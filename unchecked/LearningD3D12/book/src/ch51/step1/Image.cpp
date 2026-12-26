#include "Image.h"

#include "Error.h"
#include "Files.h"
#include "Log.h"
#include "Text.h"

#include <objbase.h>
#include <wincodec.h>
#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

ComLibrary::ComLibrary()
{
    ThrowIfFailed(CoInitializeEx(nullptr, COINIT_MULTITHREADED), "CoInitializeEx");
}

ComLibrary::~ComLibrary()
{
    CoUninitialize();
}

Image LoadImageFile(std::wstring_view fileName)
{
    const std::filesystem::path path = ExecutableFolder() / L"Assets" / fileName;

    ComPtr<IWICImagingFactory> factory;
    ThrowIfFailed(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory)),
                  "CoCreateInstance(WICImagingFactory)");
    ComPtr<IWICBitmapDecoder> decoder;
    ThrowIfFailed(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                     &decoder),
                  "CreateDecoderFromFilename: " + ToUtf8(path.native()));
    ComPtr<IWICBitmapFrameDecode> frame; // アニメーションでなければ、0番だけがある
    ThrowIfFailed(decoder->GetFrame(0, &frame), "IWICBitmapDecoder::GetFrame");

    // ファイルごとに違う形式を、1つにそろえる。
    ComPtr<IWICBitmapSource> converted;
    ThrowIfFailed(WICConvertBitmapSource(GUID_WICPixelFormat32bppRGBA, frame.Get(), &converted),
                  "WICConvertBitmapSource");

    Image image;
    ThrowIfFailed(converted->GetSize(&image.width, &image.height), "IWICBitmapSource::GetSize");
    const UINT rowSize = image.width * Image::BytesPerPixel;
    image.pixels.resize(std::size_t{rowSize} * image.height);
    ThrowIfFailed(converted->CopyPixels(nullptr, rowSize, static_cast<UINT>(image.pixels.size()),
                                        reinterpret_cast<BYTE*>(image.pixels.data())),
                  "IWICBitmapSource::CopyPixels");
    Log("画像          : {} ({} x {})", ToUtf8(fileName), image.width, image.height);
    return image;
}

Image WhiteImage()
{
    return {.width = 1, .height = 1, .pixels = std::vector(Image::BytesPerPixel, std::byte{0xFF})};
}
