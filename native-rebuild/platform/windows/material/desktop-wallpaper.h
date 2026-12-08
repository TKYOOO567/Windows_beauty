#pragma once

#include <windows.h>
#include <d3d11.h>
#include <shobjidl.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace lume_glass::wallpaper {
using Microsoft::WRL::ComPtr;

struct Monitor {
  RECT bounds{};
  std::wstring file;
  ULONGLONG modified = 0;
  ULONGLONG bytes = 0;
  bool operator==(const Monitor& other) const {
    return EqualRect(&bounds, &other.bounds) && file == other.file && modified == other.modified && bytes == other.bytes;
  }
};

struct Settings {
  COLORREF color = 0;
  DESKTOP_WALLPAPER_POSITION position = DWPOS_FILL;
  std::vector<Monitor> monitors;
  bool operator==(const Settings&) const = default;
};

struct TaskMemFree {
  void operator()(wchar_t* text) const { CoTaskMemFree(text); }
};

inline bool ReadSettings(Settings& result) {
  ComPtr<IDesktopWallpaper> desktop;
  if (FAILED(CoCreateInstance(__uuidof(DesktopWallpaper), nullptr, CLSCTX_ALL, IID_PPV_ARGS(&desktop)))) return false;
  UINT count = 0;
  if (FAILED(desktop->GetMonitorDevicePathCount(&count)) || !count || count > 32) return false;
  result.color = GetSysColor(COLOR_DESKTOP);
  desktop->GetBackgroundColor(&result.color);
  desktop->GetPosition(&result.position);
  for (UINT i = 0; i < count; ++i) {
    LPWSTR raw = nullptr;
    const HRESULT idResult = desktop->GetMonitorDevicePathAt(i, &raw);
    std::unique_ptr<wchar_t, TaskMemFree> id(raw);
    if (FAILED(idResult) || !id) continue;
    Monitor monitor;
    if (FAILED(desktop->GetMonitorRECT(id.get(), &monitor.bounds)) || IsRectEmpty(&monitor.bounds)) continue;
    raw = nullptr;
    const HRESULT imageResult = desktop->GetWallpaper(id.get(), &raw);
    std::unique_ptr<wchar_t, TaskMemFree> image(raw);
    if (FAILED(imageResult)) return false;
    // An empty path is also how Windows reports a solid or disabled background.
    if (image) monitor.file = image.get();
    WIN32_FILE_ATTRIBUTE_DATA stamp{};
    if (!monitor.file.empty() && GetFileAttributesExW(monitor.file.c_str(), GetFileExInfoStandard, &stamp)) {
      monitor.modified = (static_cast<ULONGLONG>(stamp.ftLastWriteTime.dwHighDateTime) << 32) | stamp.ftLastWriteTime.dwLowDateTime;
      monitor.bytes = (static_cast<ULONGLONG>(stamp.nFileSizeHigh) << 32) | stamp.nFileSizeLow;
    }
    result.monitors.push_back(std::move(monitor));
  }
  return !result.monitors.empty();
}

struct Image {
  UINT originalWidth = 0, originalHeight = 0;
  UINT width = 0, height = 0;
  std::vector<std::uint32_t> pixels;
};

inline WICBitmapTransformOptions ImageOrientation(IWICBitmapFrameDecode* frame) {
  ComPtr<IWICMetadataQueryReader> metadata;
  if (FAILED(frame->GetMetadataQueryReader(&metadata))) return WICBitmapTransformRotate0;
  unsigned orientation = 1;
  for (const auto* query : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}"}) {
    PROPVARIANT value{};
    const bool found = SUCCEEDED(metadata->GetMetadataByName(query, &value)) && value.vt == VT_UI2;
    if (found) orientation = value.uiVal;
    PropVariantClear(&value);
    if (found) break;
  }
  switch (orientation) {
    case 2: return WICBitmapTransformFlipHorizontal;
    case 3: return WICBitmapTransformRotate180;
    case 4: return WICBitmapTransformFlipVertical;
    case 5: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
    case 6: return WICBitmapTransformRotate90;
    case 7: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
    case 8: return WICBitmapTransformRotate270;
    default: return WICBitmapTransformRotate0;
  }
}

inline Image ReadImage(const std::wstring& file) {
  if (file.empty()) return {};
  ComPtr<IWICImagingFactory> factory;
  ComPtr<IWICBitmapDecoder> decoder;
  ComPtr<IWICBitmapFrameDecode> frame;
  if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) ||
      FAILED(factory->CreateDecoderFromFilename(file.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) ||
      FAILED(decoder->GetFrame(0, &frame))) return {};
  ComPtr<IWICBitmapSource> source = frame;
  const auto orientation = ImageOrientation(frame.Get());
  if (orientation != WICBitmapTransformRotate0) {
    ComPtr<IWICBitmapFlipRotator> rotated;
    if (FAILED(factory->CreateBitmapFlipRotator(&rotated)) || FAILED(rotated->Initialize(source.Get(), orientation))) return {};
    source = rotated;
  }
  Image result;
  if (FAILED(source->GetSize(&result.originalWidth, &result.originalHeight)) ||
      !result.originalWidth || !result.originalHeight || result.originalWidth > 32768 || result.originalHeight > 32768 ||
      static_cast<ULONGLONG>(result.originalWidth) * result.originalHeight > 128ULL * 1024 * 1024) return {};
  constexpr double maxImageAxis = 2048;
  const double scale = (std::min)(1.0, maxImageAxis / (std::max)(result.originalWidth, result.originalHeight));
  result.width = (std::max)(1u, static_cast<UINT>(std::lround(result.originalWidth * scale)));
  result.height = (std::max)(1u, static_cast<UINT>(std::lround(result.originalHeight * scale)));
  if (scale < 1) {
    ComPtr<IWICBitmapScaler> scaler;
    if (FAILED(factory->CreateBitmapScaler(&scaler)) ||
        FAILED(scaler->Initialize(source.Get(), result.width, result.height, WICBitmapInterpolationModeFant))) return {};
    source = scaler;
  }
  ComPtr<IWICFormatConverter> converter;
  if (FAILED(factory->CreateFormatConverter(&converter)) ||
      FAILED(converter->Initialize(source.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone,
          nullptr, 0.0, WICBitmapPaletteTypeCustom))) return {};
  result.pixels.resize(static_cast<std::size_t>(result.width) * result.height);
  if (FAILED(converter->CopyPixels(nullptr, result.width * 4, result.width * result.height * 4,
                                  reinterpret_cast<BYTE*>(result.pixels.data())))) return {};
  return result;
}

struct Placement {
  double x = 0, y = 0, width = 0, height = 0;
  bool tiled = false;
};

inline Placement ImagePlacement(DESKTOP_WALLPAPER_POSITION mode, const RECT& monitor,
                                const RECT& desktop, UINT imageWidth, UINT imageHeight) {
  if (mode == DWPOS_TILE) return {static_cast<double>(desktop.left), static_cast<double>(desktop.top),
      static_cast<double>(imageWidth), static_cast<double>(imageHeight), true};
  const RECT& area = mode == DWPOS_SPAN ? desktop : monitor;
  const double width = area.right - area.left, height = area.bottom - area.top;
  if (mode == DWPOS_STRETCH) return {static_cast<double>(area.left), static_cast<double>(area.top), width, height};
  double scale = 1.0;
  if (mode == DWPOS_FIT) scale = (std::min)(width / imageWidth, height / imageHeight);
  if (mode == DWPOS_FILL || mode == DWPOS_SPAN) scale = (std::max)(width / imageWidth, height / imageHeight);
  const double placedWidth = imageWidth * scale, placedHeight = imageHeight * scale;
  return {area.left + (width - placedWidth) * 0.5, area.top + (height - placedHeight) * 0.5,
          placedWidth, placedHeight};
}

struct SampleAxis { UINT first = 0, second = 0, fraction = 0; bool covered = false; };

inline std::vector<SampleAxis> MapAxis(LONG minimum, LONG maximum, UINT samples, double start,
                                       double extent, UINT imageSamples, bool tiled) {
  std::vector<SampleAxis> result(samples);
  for (UINT i = 0; i < samples; ++i) {
    double uv = (minimum + (i + 0.5) * (maximum - minimum) / samples - start) / extent;
    if (tiled) uv -= std::floor(uv);
    if (uv < 0.0 || uv >= 1.0) continue;
    const double pixel = std::clamp(uv * imageSamples - 0.5, 0.0, static_cast<double>(imageSamples - 1));
    const UINT first = static_cast<UINT>(pixel);
    result[i] = {first, (std::min)(first + 1, imageSamples - 1), static_cast<UINT>((pixel - first) * 256), true};
  }
  return result;
}

inline std::vector<std::uint32_t> MonitorPixels(const Image& image, COLORREF color, DESKTOP_WALLPAPER_POSITION position,
    const RECT& monitor, const RECT& desktop, UINT width, UINT height) {
  const std::uint32_t background = 0xff000000 | (GetRValue(color) << 16) | (GetGValue(color) << 8) | GetBValue(color);
  std::vector<std::uint32_t> pixels(static_cast<std::size_t>(width) * height, background);
  if (image.pixels.empty()) return pixels;
  const auto placement = ImagePlacement(position, monitor, desktop, image.originalWidth, image.originalHeight);
  const auto xs = MapAxis(monitor.left, monitor.right, width, placement.x, placement.width, image.width, placement.tiled);
  const auto ys = MapAxis(monitor.top, monitor.bottom, height, placement.y, placement.height, image.height, placement.tiled);
  const auto pixel = [&image](UINT x, UINT y) { return image.pixels[static_cast<std::size_t>(y) * image.width + x]; };
  for (UINT y = 0; y < height; ++y) {
    const auto& v = ys[y];
    if (!v.covered) continue;
    for (UINT x = 0; x < width; ++x) {
      const auto& u = xs[x];
      if (!u.covered) continue;
      const auto a = pixel(u.first, v.first), b = pixel(u.second, v.first);
      const auto c = pixel(u.first, v.second), d = pixel(u.second, v.second);
      const auto channel = [&](unsigned shift) {
        const UINT top = ((a >> shift) & 255u) * (256 - u.fraction) + ((b >> shift) & 255u) * u.fraction;
        const UINT bottom = ((c >> shift) & 255u) * (256 - u.fraction) + ((d >> shift) & 255u) * u.fraction;
        return (top * (256 - v.fraction) + bottom * v.fraction + 32768) >> 16;
      };
      const UINT alpha = channel(24);
      std::uint32_t composed = 0xff000000;
      for (unsigned shift : {0u, 8u, 16u}) {
        const auto base = (background >> shift) & 255u;
        composed |= (std::min)(255u, channel(shift) + (base * (255 - alpha) + 127) / 255) << shift;
      }
      pixels[static_cast<std::size_t>(y) * width + x] = composed;
    }
  }
  return pixels;
}

struct RasterKey {
  Monitor monitor;
  COLORREF color = 0;
  DESKTOP_WALLPAPER_POSITION position = DWPOS_FILL;
  RECT area{};
  UINT width = 1, height = 1;
  bool operator==(const RasterKey& other) const {
    return monitor == other.monitor && color == other.color && position == other.position &&
        EqualRect(&area, &other.area) && width == other.width && height == other.height;
  }
};

struct Surface {
  RasterKey key;
  ComPtr<ID3D11ShaderResourceView> view;
  const RECT& Bounds() const { return key.monitor.bounds; }
};
using Backdrop = std::vector<Surface>;

struct BackdropLoad {
  std::shared_ptr<Backdrop> surfaces = std::make_shared<Backdrop>();
  bool complete = true;
};

inline bool MakeSurface(ID3D11Device* device, const Image& image, Surface& surface) {
  const auto& key = surface.key;
  const auto pixels = MonitorPixels(image, key.color, key.position, key.monitor.bounds, key.area, key.width, key.height);
  D3D11_TEXTURE2D_DESC desc{};
  desc.Width = key.width; desc.Height = key.height; desc.MipLevels = desc.ArraySize = 1;
  desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM; desc.SampleDesc.Count = 1;
  desc.Usage = D3D11_USAGE_IMMUTABLE; desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  const D3D11_SUBRESOURCE_DATA initial{pixels.data(), key.width * 4, 0};
  ComPtr<ID3D11Texture2D> texture;
  return SUCCEEDED(device->CreateTexture2D(&desc, &initial, &texture)) &&
      SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, &surface.view));
}

inline BackdropLoad BuildBackdrop(ID3D11Device* device, const Settings& settings, const Backdrop& previous) {
  BackdropLoad result;
  RECT desktop{};
  for (const auto& monitor : settings.monitors) UnionRect(&desktop, &desktop, &monitor.bounds);
  if (settings.monitors.empty()) return result;
  const double pixelsPerScreen = 5.0 * 1024 * 1024 / settings.monitors.size();
  std::wstring currentFile;
  Image image;
  for (const auto& monitor : settings.monitors) {
    const auto old = std::find_if(previous.begin(), previous.end(), [&](const Surface& surface) {
      return EqualRect(&surface.Bounds(), &monitor.bounds) != FALSE;
    });
    const bool spans = settings.position == DWPOS_SPAN || settings.position == DWPOS_TILE;
    Surface surface{{monitor, settings.color, settings.position, spans ? desktop : monitor.bounds}};
    if (!monitor.file.empty()) {
      const double w = monitor.bounds.right - monitor.bounds.left, h = monitor.bounds.bottom - monitor.bounds.top;
      const auto scale = (std::min)({1.0, 2048.0 / (std::max)(w, h), std::sqrt(pixelsPerScreen / (w * h))});
      surface.key.width = (std::max)(1u, static_cast<UINT>(std::floor(w * scale)));
      surface.key.height = (std::max)(1u, static_cast<UINT>(std::floor(h * scale)));
    }
    if (old != previous.end() && old->key == surface.key) {
      result.surfaces->push_back(*old);
      continue;
    }
    if (monitor.file != currentFile) {
      currentFile = monitor.file;
      image = ReadImage(currentFile);
    }
    if ((monitor.file.empty() || !image.pixels.empty()) && MakeSurface(device, image, surface)) {
      result.surfaces->push_back(std::move(surface));
      continue;
    }
    // A wallpaper may briefly be unreadable while Windows swaps the file.
    // Keep this monitor's committed frame, or use its solid color on first load.
    result.complete = false;
    if (old != previous.end()) {
      result.surfaces->push_back(*old);
      continue;
    }
    surface.key.monitor.file.clear();
    surface.key.monitor.modified = surface.key.monitor.bytes = 0;
    surface.key.width = surface.key.height = 1;
    if (MakeSurface(device, {}, surface)) result.surfaces->push_back(std::move(surface));
  }
  return result;
}

inline Settings SolidDesktop() {
  Settings result;
  result.color = GetSysColor(COLOR_DESKTOP);
  EnumDisplayMonitors(nullptr, nullptr, [](HMONITOR, HDC, LPRECT bounds, LPARAM state) -> BOOL {
    if (bounds && !IsRectEmpty(bounds)) reinterpret_cast<Settings*>(state)->monitors.push_back({*bounds});
    return TRUE;
  }, reinterpret_cast<LPARAM>(&result));
  return result;
}

class Cache {
public:
  std::shared_ptr<const Backdrop> Read(ID3D11Device* device) {
    // Only one scene fetches settings/decodes images for this device; peers
    // keep using the previous immutable textures while it does so.
    std::unique_lock lock(mutex_, std::try_to_lock);
    const auto now = GetTickCount64();
    if (!lock || now < pollAt_) return published_.load();
    pollAt_ = now + 1500;
    Settings current;
    const auto previous = published_.load();
    const bool known = ReadSettings(current);
    if (!known && previous && !previous->empty()) return previous;
    if (known && complete_ && current == settings_) return previous;
    if (!known) current = SolidDesktop();
    const Backdrop empty;
    const auto next = BuildBackdrop(device, current, previous ? *previous : empty);
    complete_ = known && next.complete;
    settings_ = std::move(current);
    if (previous && std::equal(previous->begin(), previous->end(), next.surfaces->begin(), next.surfaces->end(),
        [](const Surface& old, const Surface& candidate) {
          return old.view.Get() == candidate.view.Get() && EqualRect(&old.Bounds(), &candidate.Bounds());
        })) return previous;
    published_.store(next.surfaces);
    return next.surfaces;
  }

private:
  std::mutex mutex_;
  ULONGLONG pollAt_ = 0;
  Settings settings_;
  bool complete_ = false;
  std::atomic<std::shared_ptr<const Backdrop>> published_;
};
}  // namespace lume_glass::wallpaper
