// SPDX-License-Identifier: GPL-3.0-only
#pragma once
#include <cstdint>
#include <iomanip>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace weasel {
enum class PanelCommand : unsigned {
  Select, Highlight, Auxiliary, Previous, Next, Emoji, Expand, Collapse
};

struct PanelRequest {
  uint64_t revision = 0;
  PanelCommand command = PanelCommand::Select;
  size_t index = 0;
};

struct PanelWord {
  std::wstring text, label, comment;
  size_t index = 0;
};

struct PanelData {
  uint64_t revision = 0;
  size_t columns = 1, first = 0;
  bool expanded = false, focused = false, emoji = false, can_expand = false;
  bool align_end = false;
  int inline_offset = 0;  // measured by the TSF client, never sent over IPC
  std::wstring tips;
  std::vector<PanelWord> auxiliary;
  bool has_info() const { return !tips.empty() || !auxiliary.empty(); }
};

inline std::wstring EncodePanelRequest(const PanelRequest& r) {
  return L"1 " + std::to_wstring(r.revision) + L" " +
         std::to_wstring(static_cast<unsigned>(r.command)) + L" " +
         std::to_wstring(r.index);
}

inline bool DecodePanelRequest(const std::wstring& value, PanelRequest& r) {
  std::wistringstream in(value);
  in.imbue(std::locale::classic());
  unsigned version, action;
  if (!(in >> version >> r.revision >> action >> r.index) || version != 1 ||
      !r.revision || action > static_cast<unsigned>(PanelCommand::Collapse) ||
      !in.eof()) return false;
  r.command = static_cast<PanelCommand>(action);
  return true;
}

// This payload occupies one line of the existing ctx protocol. Quoting handles
// spaces and quotes; CR/LF must be escaped before the line is sent.
inline std::wstring PanelField(const std::wstring& value) {
  std::wstring out;
  for (auto ch : value) {
    if (ch == L'\n') out += L"\\n";
    else if (ch == L'\r') out += L"\\r";
    else if (ch == L'\\') out += L"\\\\";
    else out += ch;
  }
  return out;
}

inline bool ReadPanelField(std::wistream& stream, std::wstring& result) {
  std::wstring value;
  if (!(stream >> std::quoted(value))) return false;
  result.clear();
  for (size_t i = 0; i < value.size(); ++i) {
    if (value[i] != L'\\') { result += value[i]; continue; }
    if (++i == value.size()) return false;
    switch (value[i]) {
      case L'n': result += L'\n'; break;
      case L'r': result += L'\r'; break;
      case L'\\': result += L'\\'; break;
      default: return false;
    }
  }
  return true;
}

inline std::wstring EncodePanel(const PanelData& p) {
  std::wostringstream out;
  out.imbue(std::locale::classic());
  out << 1 << ' ' << p.revision << ' ' << p.columns << ' ' << p.first << ' '
      << p.expanded << ' ' << p.focused << ' ' << p.emoji << ' '
      << p.can_expand << ' ' << p.align_end << ' ' << p.auxiliary.size()
      << ' ' << std::quoted(PanelField(p.tips));
  for (const auto& item : p.auxiliary)
    out << ' ' << item.index << ' ' << std::quoted(PanelField(item.text))
        << ' ' << std::quoted(PanelField(item.label))
        << ' ' << std::quoted(PanelField(item.comment));
  return out.str();
}

inline PanelData DecodePanel(const std::wstring& line) {
  std::wistringstream in(line);
  in.imbue(std::locale::classic());
  PanelData p;
  size_t version, count;
  if (!(in >> version >> p.revision >> p.columns >> p.first >> p.expanded >>
        p.focused >> p.emoji >> p.can_expand >> p.align_end >> count) ||
      version != 1 || !p.revision || !p.columns || count > line.size() ||
      !ReadPanelField(in, p.tips)) return {};
  for (size_t i = 0; i < count; ++i) {
    PanelWord item;
    if (!(in >> item.index) || item.index != i ||
        !ReadPanelField(in, item.text) || !ReadPanelField(in, item.label) ||
        !ReadPanelField(in, item.comment)) return {};
    p.auxiliary.push_back(std::move(item));
  }
  if (in.peek() != std::wistream::traits_type::eof()) return {};
  return p;
}
}  // namespace weasel
