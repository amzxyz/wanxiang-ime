#pragma once

#include <WanxiangThemeDocument.h>
#include <rime_api.h>
#include <windows.h>
#include <objbase.h>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>

#pragma comment(lib, "ole32.lib")

namespace weasel::theme {
namespace fs = std::filesystem;

inline std::string ReadThemeFile(const fs::path& path) {
  std::error_code ec;
  const auto status = fs::symlink_status(path, ec);
  if (status.type() == fs::file_type::not_found &&
      (!ec || ec == std::errc::no_such_file_or_directory)) return {};
  if (ec || !fs::is_regular_file(status) || fs::file_size(path) > 16 * 1024 * 1024)
    throw std::runtime_error("Cannot read theme configuration");
  std::ifstream input(path, std::ios::binary);
  if (!input) throw std::runtime_error("Cannot open theme configuration");
  std::string bytes{std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
  if (input.bad()) throw std::runtime_error("Cannot read theme configuration");
  return bytes;
}

inline bool SaveThemeFile(const fs::path& path, const YAML::Node& root) {
  GUID guid{};
  if (FAILED(CoCreateGuid(&guid))) return false;
  wchar_t suffix[40] = {};
  if (!StringFromGUID2(guid, suffix, _countof(suffix))) return false;
  auto pending = path;
  pending += suffix;
  const auto bytes = YAML::Dump(root) + "\n";
  HANDLE file = CreateFileW(pending.c_str(), GENERIC_WRITE, 0, nullptr,
                            CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (file == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const bool ok = bytes.size() <= 16 * 1024 * 1024 &&
      WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr) &&
      written == bytes.size() && FlushFileBuffers(file);
  CloseHandle(file);
  if (ok && MoveFileExW(pending.c_str(), path.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
  DeleteFileW(pending.c_str());
  return false;
}


// Native config_file_update compares source timestamps at second resolution.
// A successful return can therefore mean "skipped" after a rapid second save.
// Validate the actual built file, not a possibly cached RimeConfig handle.
// On a stale successful deployment, move the source timestamp by two seconds
// and retry once; leave unrelated source files and the compiled file intact.
template <typename Matches>
inline bool DeployVerified(RimeApi* api, const fs::path& custom,
                           const fs::path& compiled, Matches matches) {
  try {
    if (!api || !api->deploy_config_file) return false;
    const auto verified = [&] {
      std::error_code ec;
      if (!fs::is_regular_file(compiled, ec) || ec) return false;
      return matches(Parse(ReadThemeFile(compiled)));
    };
    if (!api->deploy_config_file("weasel.yaml", "config_version")) return false;
    if (verified()) return true;
    std::error_code ec;
    const auto stamp = fs::last_write_time(custom, ec);
    if (ec) return false;
    fs::last_write_time(custom, stamp + std::chrono::seconds(2), ec);
    if (ec) return false;
    return api->deploy_config_file("weasel.yaml", "config_version") && verified();
  } catch (...) {
    return false;
  }
}

inline bool SaveAndDeployFontOverride(RimeApi* api, const fs::path& custom,
                                      const fs::path& compiled, YAML::Node root,
                                      const YAML::Node& fonts) {
  StoreFontOverride(root, fonts);
  if (!SaveThemeFile(custom, root)) return false;
  return DeployVerified(api, custom, compiled, [&](const YAML::Node& output) {
    return FontOverrideMatches(output, fonts);
  });
}

}  // namespace weasel::theme
