// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <boost/archive/text_woarchive.hpp>
#include <WeaselIPCData.h>
#include <locale>
#include <sstream>
#include <string>

// After an upgrade, running applications keep the old wanxiang.dll until they
// restart, and Boost rejects any class version newer than the one it was built
// with. The style archive therefore stays at version 0 with a frozen field list.
// Send new fields as separate "config." lines, which every client ignores when
// unknown. Do not use "style.": old clients parse any such value as an archive.
namespace weasel {
struct StyleArchiveV0 {
  UIStyle style;
};
}  // namespace weasel
BOOST_CLASS_VERSION(weasel::StyleArchiveV0, 0)

namespace boost {
namespace serialization {
template <typename Archive>
void serialize(Archive& ar, weasel::StyleArchiveV0& s, const unsigned int) {
  // Write the fields inline so the bytes match a version 0 UIStyle.
  serialize(ar, s.style, 0u);
}
}  // namespace serialization
}  // namespace boost

namespace weasel {
inline constexpr wchar_t kPanelButtonsKey[] = L"panel_buttons";
inline constexpr wchar_t kAuxiliaryColorsKey[] = L"auxiliary_colors";

// The colors must follow the archive: reading version 0 resets them.
inline std::wstring EncodeStyle(const UIStyle& style) {
  std::wostringstream stream;
  // The archive appends a line break when destroyed, so read the stream first.
  boost::archive::text_woarchive archive(stream);
  const StyleArchiveV0 wire{style};
  archive << wire;
  return L"style=" + stream.str() + L"\nconfig." + kAuxiliaryColorsKey + L"=" +
         std::to_wstring(style.auxiliary_back_color) + L"," +
         std::to_wstring(style.auxiliary_text_color) + L"," +
         std::to_wstring(style.auxiliary_mark_color) + L"\nconfig." + kPanelButtonsKey +
         L"=" + (style.show_paging ? L"1" : L"0") + (style.show_emoji_button ? L"1" : L"0") + L"\n";
}

inline bool DecodePanelButtons(const std::wstring& value, UIStyle& style) {
  if (value.size() != 2 || value.find_first_not_of(L"01") != std::wstring::npos)
    return false;
  style.show_paging = value[0] == L'1';
  style.show_emoji_button = value[1] == L'1';
  return true;
}

inline bool DecodeAuxiliaryColors(const std::wstring& value, UIStyle& style) {
  std::wistringstream stream(value);
  stream.imbue(std::locale::classic());
  int back = 0, text = 0, mark = 0;
  wchar_t first = 0, second = 0;
  if (!(stream >> back >> first >> text >> second >> mark) || first != L',' ||
      second != L',' || stream.peek() != std::wistringstream::traits_type::eof())
    return false;
  style.auxiliary_back_color = back;
  style.auxiliary_text_color = text;
  style.auxiliary_mark_color = mark;
  return true;
}
}  // namespace weasel
