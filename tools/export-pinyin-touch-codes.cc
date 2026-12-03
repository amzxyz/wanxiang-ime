// SPDX-License-Identifier: LGPL-2.1-or-later
// Build with the librime-evo source and generated headers plus its matching
// library. Pass the deployed Wanxiang *.prism.bin files as arguments in name
// order.
#include <rime/dict/prism.h>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

namespace {
constexpr std::string_view kKeys = "abcdefghijklmnopqrstuvwxyz0123456789;";
constexpr std::string_view kFilePrefix = "wanxiang.";
constexpr std::string_view kFileSuffix = ".prism.bin";

void Collect(rime::Prism& prism, std::size_t max_length, std::size_t node,
             std::string& code, std::vector<std::string>& spellings) {
  if (code.size() >= max_length) {
    return;
  }
  for (const char key : kKeys) {
    std::size_t next = node;
    std::size_t consumed = 0;
    const int id = prism.trie().traverse(&key, next, consumed, 1);
    if (id < -1) {
      continue;
    }
    code.push_back(key);
    if (id >= 0) {
      for (auto access = prism.QuerySpelling(id); !access.exhausted();
           access.Next()) {
        const auto properties = access.properties();
        if (properties.type == rime::kNormalSpelling &&
            !properties.is_correction && properties.fuzzy_mask == 0) {
          spellings.push_back(code);
          break;
        }
      }
    }
    Collect(prism, max_length, next, code, spellings);
    code.pop_back();
  }
}
}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: export-pinyin-touch-codes wanxiang.*.prism.bin ...\n";
    return 1;
  }
  std::cout << "# Wanxiang input_types values and their normal single-syllable "
               "Prism spellings.\n"
               "# Derived from Wanxiang (CC BY 4.0): "
               "https://github.com/amzxyz/rime-wanxiang/tree/"
               "rime-wanxiang-for-librime-evo\n";
  for (int index = 1; index < argc; ++index) {
    const std::filesystem::path file(argv[index]);
    const std::string name = file.filename().string();
    if (!name.starts_with(kFilePrefix) || !name.ends_with(kFileSuffix)) {
      std::cerr << "Unexpected Prism filename " << name << '\n';
      return 2;
    }
    rime::Prism prism{rime::path(file.string())};
    if (!prism.Load()) {
      return 3;
    }
    std::string code;
    std::vector<std::string> spellings;
    Collect(prism, prism.max_key_length(), 0, code, spellings);
    if (spellings.empty()) {
      continue;
    }
    std::sort(spellings.begin(), spellings.end());
    std::cout << '$'
              << name.substr(
                     kFilePrefix.size(),
                     name.size() - kFilePrefix.size() - kFileSuffix.size())
              << '\t' << spellings.front();
    for (std::size_t i = 1; i < spellings.size(); ++i) {
      std::cout << ' ' << spellings[i];
    }
    std::cout << '\n';
  }
}
