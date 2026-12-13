#include "radio-logo.h"
#include <wincodec.h>
#include <wrl/client.h>
#include <stdexcept>

namespace radio_subtitles::local {
namespace {

void verify(HRESULT hr, const char* stage) {
    if (FAILED(hr)) throw std::runtime_error(std::string(stage) + " HRESULT=" + std::to_string(hr));
}

struct Apartment {
    HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    ~Apartment() { if (SUCCEEDED(result)) CoUninitialize(); }
};

}

void readLogo(const fs::path& file, LogoPixels& pixels) {
    using Microsoft::WRL::ComPtr;
    Apartment com;
    if (com.result != RPC_E_CHANGED_MODE) verify(com.result, "COM");
    ComPtr<IWICImagingFactory> factory;
    verify(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
        IID_PPV_ARGS(&factory)), "WIC");
    ComPtr<IWICBitmapDecoder> decoder;
    verify(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ,
        WICDecodeMetadataCacheOnDemand, &decoder), "Logo open");
    GUID format{};
    verify(decoder->GetContainerFormat(&format), "Logo type");
    if (format != GUID_ContainerFormatPng) throw std::runtime_error("Logo must be PNG");
    ComPtr<IWICBitmapFrameDecode> frame;
    verify(decoder->GetFrame(0, &frame), "Logo frame");
    UINT width{}, height{};
    verify(frame->GetSize(&width, &height), "Logo size");
    if (!width || width != height || width > 4096) throw std::runtime_error("Expected square PNG up to 4096");
    ComPtr<IWICBitmapScaler> scaler;
    verify(factory->CreateBitmapScaler(&scaler), "Logo scaler");
    verify(scaler->Initialize(frame.Get(), LOGO_WIDTH, LOGO_WIDTH, WICBitmapInterpolationModeFant), "Logo scale");
    ComPtr<IWICFormatConverter> converter;
    verify(factory->CreateFormatConverter(&converter), "Logo converter");
    verify(converter->Initialize(scaler.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone,
        nullptr, 0, WICBitmapPaletteTypeCustom), "Logo RGBA");
    verify(converter->CopyPixels(nullptr, LOGO_WIDTH * 4, static_cast<UINT>(pixels.size()), pixels.data()),
        "Logo pixels");
}

}
