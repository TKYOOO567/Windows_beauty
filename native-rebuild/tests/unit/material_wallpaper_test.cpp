#include "platform/windows/material/desktop-wallpaper.h"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>

namespace {
using namespace lume_glass::wallpaper;
void Check(bool ok, const char* message) {
    if (ok) return;
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
}

struct FixtureFiles {
    const std::filesystem::path folder = std::filesystem::temp_directory_path() /
        (L"LumeWallpaperScene-" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(GetTickCount64()));
    const std::filesystem::path first = folder / L"first.bmp", second = folder / L"second.bmp";
    FixtureFiles() { Check(std::filesystem::create_directory(folder), "isolated wallpaper fixture folder"); }
    ~FixtureFiles() {
        std::error_code ignored;
        std::filesystem::remove(first, ignored);
        std::filesystem::remove(second, ignored);
        std::filesystem::remove(folder, ignored);
    }
};

void WriteBitmap(const std::filesystem::path& file, std::uint32_t bgra) {
    BITMAPFILEHEADER header{};
    BITMAPINFOHEADER info{};
    header.bfType = 0x4d42;
    header.bfOffBits = sizeof(header) + sizeof(info);
    header.bfSize = header.bfOffBits + sizeof(bgra);
    info.biSize = sizeof(info);
    info.biWidth = info.biHeight = 1;
    info.biPlanes = 1;
    info.biBitCount = 24;
    info.biSizeImage = sizeof(bgra);
    std::ofstream out(file, std::ios::binary);
    out.write(reinterpret_cast<const char*>(&header), sizeof(header));
    out.write(reinterpret_cast<const char*>(&info), sizeof(info));
    out.write(reinterpret_cast<const char*>(&bgra), sizeof(bgra));
    Check(static_cast<bool>(out), "wallpaper BMP fixture written");
}

std::uint32_t Sample(ID3D11Device* device, ID3D11DeviceContext* context, const Surface& surface) {
    ComPtr<ID3D11Resource> image;
    surface.view->GetResource(&image);
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = desc.Height = desc.ArraySize = desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_STAGING;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    ComPtr<ID3D11Texture2D> readback;
    Check(SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &readback)), "wallpaper staging texture");
    const D3D11_BOX box{0, 0, 0, 1, 1, 1};
    context->CopySubresourceRegion(readback.Get(), 0, 0, 0, 0, image.Get(), 0, &box);
    D3D11_MAPPED_SUBRESOURCE mapped{};
    Check(SUCCEEDED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)), "read committed wallpaper texel");
    const auto result = *static_cast<const std::uint32_t*>(mapped.pData);
    context->Unmap(readback.Get(), 0);
    return result;
}

void VerifyWallpaperReplacement() {
    Check(SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED)), "COM for WIC fixture");
    struct Apartment { ~Apartment() { CoUninitialize(); } } apartment;
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    Check(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
        nullptr, 0, D3D11_SDK_VERSION, &device, nullptr, &context)), "offscreen wallpaper device");

    FixtureFiles files;
    constexpr std::uint32_t red = 0xffff0000, blue = 0xff0000ff, green = 0xff00ff00;
    WriteBitmap(files.first, red);
    Settings settings;
    settings.color = RGB(0, 255, 0);
    settings.monitors = {{{0, 0, 6, 6}, files.first.wstring()}, {{6, 0, 12, 6}, files.first.wstring()}};
    const auto first = BuildBackdrop(device.Get(), settings, {});
    Check(first.complete && first.surfaces->size() == 2 && Sample(device.Get(), context.Get(), (*first.surfaces)[0]) == red,
          "initial image is sampled once on both monitors");
    const auto unchanged = BuildBackdrop(device.Get(), settings, *first.surfaces);
    Check((*unchanged.surfaces)[0].view.Get() == (*first.surfaces)[0].view.Get(), "unchanged image retains its GPU texture");

    settings.monitors[0].file = files.second.wstring();
    const auto pending = BuildBackdrop(device.Get(), settings, *unchanged.surfaces);
    Check(!pending.complete && pending.surfaces->size() == 2 &&
        (*pending.surfaces)[0].view.Get() == (*first.surfaces)[0].view.Get() &&
        (*pending.surfaces)[1].view.Get() == (*first.surfaces)[1].view.Get(),
          "temporary decode failure preserves both committed monitor textures");
    const auto firstFailure = BuildBackdrop(device.Get(), settings, {});
    Check(!firstFailure.complete && firstFailure.surfaces->size() == 2 &&
        Sample(device.Get(), context.Get(), (*firstFailure.surfaces)[0]) == green,
          "unreadable first image leaves an opaque desktop-color fallback");

    WriteBitmap(files.second, blue);
    const auto replacement = BuildBackdrop(device.Get(), settings, *pending.surfaces);
    Check(replacement.complete && replacement.surfaces->size() == 2 &&
        Sample(device.Get(), context.Get(), (*replacement.surfaces)[0]) == blue &&
        (*replacement.surfaces)[1].view.Get() == (*first.surfaces)[1].view.Get(),
          "successful replacement updates just its monitor once");
}
}

int main() {
    constexpr std::uint32_t red = 0xffff0000, blue = 0xff0000ff, green = 0xff00ff00;
    const Image image{2, 1, 2, 1, {red, blue}};
    const RECT monitor{0, 0, 6, 6};
    const auto fill = ImagePlacement(DWPOS_FILL, monitor, monitor, 2, 1);
    Check(fill.x == -3 && fill.y == 0 && fill.width == 12 && fill.height == 6,
          "fill crops symmetrically before sampling the physical monitor");
    const auto fit = MonitorPixels(image, RGB(0, 255, 0), DWPOS_FIT, monitor, monitor, 6, 6);
    Check(fit.front() == green && fit.back() == green && fit[12] == red && fit[17] == blue,
          "fit preserves the image and the configured background bars");
    const auto center = MonitorPixels(image, RGB(0, 255, 0), DWPOS_CENTER, monitor, monitor, 6, 6);
    Check(center[13] == green && center[14] == red && center[15] == blue && center[16] == green,
          "center preserves native wallpaper dimensions");
    const RECT shifted{-2, 0, 2, 1}, virtualDesktop{-3, 0, 5, 1};
    const auto tiled = MonitorPixels(image, 0, DWPOS_TILE, shifted, virtualDesktop, 4, 1);
    Check(tiled == std::vector<std::uint32_t>{blue, red, blue, red},
          "tile position is continuous across a negative virtual desktop origin");
    const RECT left{-4, 0, 0, 4}, right{0, 0, 4, 4}, span{-4, 0, 4, 4};
    const auto spread = MonitorPixels(image, 0, DWPOS_SPAN, span, span, 8, 4);
    const auto a = MonitorPixels(image, 0, DWPOS_SPAN, left, span, 4, 4);
    const auto b = MonitorPixels(image, 0, DWPOS_SPAN, right, span, 4, 4);
    for (unsigned y = 0; y < 4; ++y) for (unsigned x = 0; x < 4; ++x)
        Check(a[y * 4 + x] == spread[y * 8 + x] && b[y * 4 + x] == spread[y * 8 + x + 4],
              "span has identical screen pixels at a monitor boundary");
    const auto translucent = MonitorPixels({1, 1, 1, 1, {0x80800000}}, RGB(0, 0, 255),
                                          DWPOS_STRETCH, monitor, monitor, 1, 1);
    Check(translucent.front() == 0xff80007f, "transparent picture pixels composite over the solid desktop color");
    VerifyWallpaperReplacement();
    std::cout << "material wallpaper placement and replacement passed\n";
}
