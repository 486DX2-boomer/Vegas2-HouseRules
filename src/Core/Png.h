// PNG files, through the Windows Imaging Component.
#pragma once
#include "Platform.h"
#include <objbase.h>
#include <string>
#include <vector>
#include <wincodec.h>

namespace Png
{
namespace Detail
{
template <typename T>
inline void SafeRelease(T*& p)
{
    if (p)
        p->Release();
    p = nullptr;
}

// COM for the length of a call, on a thread that may or may not have it already.
struct Com
{
    HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Com()
    {
        if (SUCCEEDED(init))
            CoUninitialize();
    }
};

inline IWICImagingFactory* CreateFactory()
{
    IWICImagingFactory* factory = nullptr;
    CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory));
    return factory;
}

inline std::wstring Wide(const std::string& path)
{
    std::wstring wide(MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, nullptr, 0), L'\0');
    MultiByteToWideChar(CP_ACP, 0, path.c_str(), -1, &wide[0], (int)wide.size());
    return wide;
}
}  // namespace Detail

// 24-bit BGR pixels, top row first. False if it failed.
inline bool Write(const std::string& path, const std::vector<uint8_t>& bgr, UINT width, UINT height)
{
    using namespace Detail;
    Com com;
    IWICImagingFactory* factory = CreateFactory();
    IWICStream* stream = nullptr;
    IWICBitmapEncoder* encoder = nullptr;
    IWICBitmapFrameEncode* frame = nullptr;
    IPropertyBag2* options = nullptr;
    WICPixelFormatGUID format = GUID_WICPixelFormat24bppBGR;
    const UINT stride = width * 3;
    const bool ok =
        factory && SUCCEEDED(factory->CreateStream(&stream)) &&
        SUCCEEDED(stream->InitializeFromFilename(Wide(path).c_str(), GENERIC_WRITE)) &&
        SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
        SUCCEEDED(encoder->Initialize(stream, WICBitmapEncoderNoCache)) &&
        SUCCEEDED(encoder->CreateNewFrame(&frame, &options)) && SUCCEEDED(frame->Initialize(options)) &&
        SUCCEEDED(frame->SetSize(width, height)) && SUCCEEDED(frame->SetPixelFormat(&format)) &&
        IsEqualGUID(format, GUID_WICPixelFormat24bppBGR) &&
        SUCCEEDED(frame->WritePixels(height, stride, stride * height, (BYTE*)bgr.data())) &&
        SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
    SafeRelease(options);
    SafeRelease(frame);
    SafeRelease(encoder);
    SafeRelease(stream);
    SafeRelease(factory);
    return ok;
}

// The same the other way. False if there's no readable picture. Bigger ones than maxSize on a side are refused.
inline bool Read(const std::string& path, std::vector<uint8_t>& bgr, UINT& width, UINT& height, UINT maxSize)
{
    using namespace Detail;
    Com com;
    IWICImagingFactory* factory = CreateFactory();
    IWICBitmapDecoder* decoder = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* converter = nullptr;
    width = height = 0;
    bool ok = factory &&
              SUCCEEDED(factory->CreateDecoderFromFilename(Wide(path).c_str(), nullptr, GENERIC_READ,
                                                           WICDecodeMetadataCacheOnDemand, &decoder)) &&
              SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
              SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat24bppBGR, WICBitmapDitherTypeNone, nullptr, 0,
                                              WICBitmapPaletteTypeCustom)) &&
              SUCCEEDED(converter->GetSize(&width, &height)) && width && height && width <= maxSize && height <= maxSize;
    if (ok)
    {
        bgr.resize((size_t)width * height * 3);
        ok = SUCCEEDED(converter->CopyPixels(nullptr, width * 3, (UINT)bgr.size(), bgr.data()));
    }
    SafeRelease(converter);
    SafeRelease(frame);
    SafeRelease(decoder);
    SafeRelease(factory);
    return ok;
}
}  // namespace Png
