// SPDX-License-Identifier: GPL-3.0-only
#include <PanelWire.h>
#include <cassert>

int main() {
  using namespace weasel;
  PanelData p;
  p.revision = (uint64_t{1} << 46) + 7;
  p.columns = 5;
  p.first = 15;
  p.focused = p.expanded = p.align_end = true;
  p.tips = L"无效日期\n\"a\\n\". =\r";
  p.auxiliary = {{L"👨‍👩‍👧‍👦", L"1", L"家庭", 0}, {L"a b", L"2", L"\\", 1}};
  const auto wire = EncodePanel(p);
  assert(wire.find_first_of(L"\r\n") == std::wstring::npos);
  const auto q = DecodePanel(wire);
  assert(q.revision == p.revision && q.focused && q.expanded && q.align_end);
  assert(q.first == 15 && q.columns == 5 && q.tips == p.tips);
  assert(q.auxiliary.size() == 2 && q.auxiliary[0].text == p.auxiliary[0].text);
  assert(q.auxiliary[1].comment == L"\\" && q.auxiliary[1].index == 1);
  assert(!DecodePanel(wire.substr(0, wire.size() - 1)).revision);
  assert(!DecodePanel(wire + L" corrupt").revision);
  PanelRequest out;
  assert(DecodePanelRequest(EncodePanelRequest({p.revision, PanelCommand::Select, 27}), out));
  assert(out.revision == p.revision && out.index == 27 && out.command == PanelCommand::Select);
  assert(!DecodePanelRequest(L"1 0 0 0", out));
  assert(!DecodePanelRequest(L"1 1 999 0", out));
  assert(!DecodePanelRequest(L"1 1 1 0 extra", out));
}
