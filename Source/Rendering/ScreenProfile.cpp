#include <string>
#include <QFile>
#include "Rellu/Rendering/ScreenProfile.hpp"
#ifdef Q_OS_WIN
#include <QtGui/qscreen_platform.h>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <icm.h>
#endif

using namespace Rellu;

#ifdef Q_OS_WIN
namespace {
  std::wstring trim(std::wstring text) {
    text.resize(std::wstring(text.c_str()).size());
    return text;
  }

  std::optional<std::wstring> find_profile_path(HMONITOR monitor) {
    auto information = MONITORINFOEXW();
    information.cbSize = sizeof(information);
    if(!GetMonitorInfoW(monitor, &information)) {
      return std::nullopt;
    }
    auto device = DISPLAY_DEVICEW();
    device.cb = sizeof(device);
    if(!EnumDisplayDevicesW(information.szDevice, 0, &device, 0)) {
      return std::nullopt;
    }
    auto is_per_user = BOOL(FALSE);
    if(!WcsGetUsePerUserProfiles(
        device.DeviceKey, CLASS_MONITOR, &is_per_user)) {
      is_per_user = FALSE;
    }
    auto scope = is_per_user ? WCS_PROFILE_MANAGEMENT_SCOPE_CURRENT_USER :
      WCS_PROFILE_MANAGEMENT_SCOPE_SYSTEM_WIDE;
    auto size = DWORD(0);
    if(!WcsGetDefaultColorProfileSize(scope, device.DeviceKey, CPT_ICC,
        CPST_NONE, 0, &size) || size == 0) {
      return std::nullopt;
    }
    auto name = std::wstring(size / sizeof(wchar_t) + 1, L'\0');
    if(!WcsGetDefaultColorProfile(scope, device.DeviceKey, CPT_ICC,
        CPST_NONE, 0, size, name.data())) {
      return std::nullopt;
    }
    name = trim(std::move(name));
    if(name.find(L'\\') != std::wstring::npos) {
      return name;
    }
    auto directory_size = DWORD(0);
    GetColorDirectoryW(nullptr, nullptr, &directory_size);
    if(directory_size == 0) {
      return std::nullopt;
    }
    auto directory =
      std::wstring(directory_size / sizeof(wchar_t) + 1, L'\0');
    if(!GetColorDirectoryW(nullptr, directory.data(), &directory_size)) {
      return std::nullopt;
    }
    return trim(std::move(directory)) + L"\\" + name;
  }
}
#endif

std::optional<DisplayProfile> Rellu::read_screen_profile(
    const QScreen& screen) {
#ifdef Q_OS_WIN
  auto native = screen.nativeInterface<QNativeInterface::QWindowsScreen>();
  if(!native) {
    return std::nullopt;
  }
  auto path = find_profile_path(native->handle());
  if(!path) {
    return std::nullopt;
  }
  auto file = QFile(QString::fromStdWString(*path));
  if(!file.open(QIODevice::ReadOnly)) {
    return std::nullopt;
  }
  return read_icc_profile(file.readAll());
#else
  return std::nullopt;
#endif
}
