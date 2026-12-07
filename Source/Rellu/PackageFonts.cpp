#include "PackageFonts.hpp"
#include <algorithm>
#include <string>
#ifdef _WIN32
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000006
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwrite_3.h>
#endif

using namespace Rellu;

#ifdef _WIN32
namespace {
  template<typename T>
  void release(T*& object) {
    if(object) {
      object->Release();
      object = nullptr;
    }
  }

  std::filesystem::path get_path(IDWriteFontFaceReference& reference) {
    auto path = std::filesystem::path();
    auto file = static_cast<IDWriteFontFile*>(nullptr);
    auto loader = static_cast<IDWriteFontFileLoader*>(nullptr);
    auto local = static_cast<IDWriteLocalFontFileLoader*>(nullptr);
    auto key = static_cast<const void*>(nullptr);
    auto size = UINT32(0);
    if(SUCCEEDED(reference.GetFontFile(&file)) &&
        SUCCEEDED(file->GetReferenceKey(&key, &size)) &&
        SUCCEEDED(file->GetLoader(&loader)) &&
        SUCCEEDED(loader->QueryInterface(__uuidof(IDWriteLocalFontFileLoader),
          reinterpret_cast<void**>(&local)))) {
      auto length = UINT32(0);
      if(SUCCEEDED(local->GetFilePathLengthFromKey(key, size, &length))) {
        auto name = std::wstring(length + 1, L'\0');
        if(SUCCEEDED(local->GetFilePathFromKey(
            key, size, name.data(), length + 1))) {
          name.resize(length);
          path = std::filesystem::path(name);
        }
      }
    }
    release(local);
    release(loader);
    release(file);
    return path;
  }
}

std::vector<std::filesystem::path> Rellu::list_package_fonts() {
  auto paths = std::vector<std::filesystem::path>();
  auto factory = static_cast<IDWriteFactory3*>(nullptr);
  auto fonts = static_cast<IDWriteFontSet*>(nullptr);
  auto sources = static_cast<IDWriteFontSet3*>(nullptr);
  if(SUCCEEDED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
      __uuidof(IDWriteFactory3), reinterpret_cast<IUnknown**>(&factory))) &&
      SUCCEEDED(factory->GetSystemFontSet(&fonts)) &&
      SUCCEEDED(fonts->QueryInterface(__uuidof(IDWriteFontSet3),
        reinterpret_cast<void**>(&sources)))) {
    auto count = sources->GetFontCount();
    for(auto i = UINT32(0); i != count; ++i) {
      if(sources->GetFontSourceType(i) !=
          DWRITE_FONT_SOURCE_TYPE_APPX_PACKAGE) {
        continue;
      }
      auto reference = static_cast<IDWriteFontFaceReference*>(nullptr);
      if(SUCCEEDED(sources->GetFontFaceReference(i, &reference))) {
        auto path = get_path(*reference);
        if(!path.empty() &&
            std::find(paths.begin(), paths.end(), path) == paths.end()) {
          paths.push_back(std::move(path));
        }
      }
      release(reference);
    }
  }
  release(sources);
  release(fonts);
  release(factory);
  return paths;
}
#else
std::vector<std::filesystem::path> Rellu::list_package_fonts() {
  return std::vector<std::filesystem::path>();
}
#endif
