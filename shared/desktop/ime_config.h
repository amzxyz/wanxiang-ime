// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>

// Include after the platform's rime_api.h (int and stdbool ABIs).
namespace wanxiang::ime {
template<class Api>
bool copyItem(Api* api, RimeConfig* source, const std::string& from,
              RimeConfig* view, const std::string& to) {
  RimeConfig item{};
  const bool ok = api->config_get_item(source, from.c_str(), &item) &&
                  api->config_set_item(view, to.c_str(), &item);
  if (item.ptr) api->config_close(&item);
  return ok;
}

// Traverse only the source. Rime uses copy-on-write for changed paths.
// Lists replace lists. A missing key inherits, while false and zero override.
template<class Api>
bool overlay(Api* api, RimeConfig* source, const std::string& from,
             RimeConfig* view, const std::string& to, unsigned depth = 0) {
  if (depth > 64) return false;
  RimeConfigIterator it{};
  if (!api->config_begin_map(&it, source, from.c_str()))
    return !depth || copyItem(api, source, from, view, to);
  bool ok = true;
  while (ok && api->config_next(&it)) {
    const std::string key(it.key);
    if (key.empty() || key.find('/') != std::string::npos || key.front() == '@' ||
        (!depth && to.empty() && (key == "app_options" || key == "platform")))
      continue;
    ok = overlay(api, source, from + "/" + key, view,
                 to.empty() ? key : to + "/" + key, depth + 1);
  }
  api->config_end(&it);
  return ok;
}

template<class Api>
bool projectView(Api* api, RimeConfig& source, RimeConfig* view, const std::string& os) {
  const auto platform = "platform/" + os;
  bool ok = api->config_get_item(&source, "", view) &&
            copyItem(api, &source, "app_options/" + os, view, "app_options") &&
            overlay(api, &source, platform, view, "");
  // Each native renderer can switch light/dark or preview an arbitrary preset.
  // Give every preset the same final platform layer without writing it back.
  RimeConfigIterator styles{}, themes{};
  if (ok && api->config_begin_map(&styles, &source, (platform + "/style").c_str())) {
    api->config_end(&styles);
    if (api->config_begin_map(&themes, &source, "preset_color_schemes")) {
      while (ok && api->config_next(&themes)) {
        const std::string id(themes.key);
        if (!id.empty() && id.front() != '@' && id.find('/') == std::string::npos)
          ok = overlay(api, &source, platform + "/style", view,
                       "preset_color_schemes/" + id + "/style");
      }
      api->config_end(&themes);
    }
  }
  // config_open can return a handle for a missing or empty document.
  RimeConfigIterator style{};
  if (ok) {
    ok = api->config_begin_map(&style, view, "style");
    if (ok) {
      ok = api->config_next(&style);
      api->config_end(&style);
    }
  }
  if (!ok && view->ptr) api->config_close(view);
  return ok;
}

// A broken appearance patch must not disable input. Keep the compiled view
// when usable, otherwise read the installed defaults without touching user data.
template<class Api>
bool openView(Api* api, RimeConfig* view, const std::string& os) {
  RimeConfig source{};
  if (api->config_open("wanxiang_ime", &source)) {
    const bool ok = projectView(api, source, view, os);
    api->config_close(&source);
    if (ok) return true;
  }
  char shared[4096]{};
  api->get_shared_data_dir_s(shared, sizeof(shared));
  if (!shared[0]) return false;
  std::string yaml;
  try {
    const auto path = std::filesystem::u8path(shared) / "wanxiang_ime.yaml";
    if (!std::filesystem::is_regular_file(path)) return false;
    std::ifstream file(path, std::ios::binary);
    if (!file) return false;
    yaml.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    if (file.bad() || yaml.empty()) return false;
  } catch (const std::exception&) {
    return false;
  }
  RimeConfig defaults{};
  const bool ok = api->config_load_string(&defaults, yaml.c_str()) &&
                  projectView(api, defaults, view, os);
  if (defaults.ptr) api->config_close(&defaults);
  return ok;
}

// Only for workspace activation. An explicit settings save must still report
// deployment failures so the editor can roll back the rejected change.
template<class Api>
bool canLoadAppearance(Api* api, const std::string& os) {
  RimeConfig view{};
  const bool ok = openView(api, &view, os);
  if (view.ptr) api->config_close(&view);
  return ok;
}
}  // namespace wanxiang::ime
