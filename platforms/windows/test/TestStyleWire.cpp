// Clients loaded before an upgrade must still be able to read the style.
#include <boost/archive/text_wiarchive.hpp>
#include <StyleWire.h>
#include <iostream>
#include <stdexcept>

// Same field list as v0.1.38, with the class version those clients support.
struct OldClientStyle {
  weasel::UIStyle style;
};
namespace boost {
namespace serialization {
template <typename Archive>
void serialize(Archive& ar, OldClientStyle& s, const unsigned int version) {
  serialize(ar, s.style, version);
}
}  // namespace serialization
}  // namespace boost

void Check(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

template <typename T>
void Read(const std::wstring& archive, T& value) {
  std::wistringstream stream(archive);
  boost::archive::text_wiarchive input(stream);
  input >> value;
}

int main() {
  try {
    weasel::UIStyle style;
    style.font_face = L"Test Font";
    style.linespacing = 37;
    style.auxiliary_back_color = static_cast<int>(0xffe0f0d0u);
    style.auxiliary_text_color = 0x10203040;
    style.auxiliary_mark_color = -1;

    Check(!style.show_paging && style.show_emoji_button, "Wrong default buttons");
    style.show_paging = true;
    style.show_emoji_button = false;
    const auto body = weasel::EncodeStyle(style);
    const auto split = body.find(L'\n');
    const std::wstring prefix = L"style=";
    const std::wstring extra = L"config.auxiliary_colors=";
    Check(body.compare(0, prefix.size(), prefix) == 0, "Missing style line");
    Check(body.compare(split + 1, extra.size(), extra) == 0, "Missing color line");
    Check(body.back() == L'\n', "Missing line end");
    const auto archive = body.substr(prefix.size(), split - prefix.size());
    const auto colorStart = split + 1 + extra.size();
    const auto colorEnd = body.find(L'\n', colorStart);
    const auto colors = body.substr(colorStart, colorEnd - colorStart);
    const std::wstring buttons = L"config.panel_buttons=";
    Check(body.substr(colorEnd + 1) == buttons + L"10\n", "Missing panel buttons");

    OldClientStyle old;
    Read(archive, old);
    Check(old.style.font_face == style.font_face && old.style.linespacing == 37,
          "Old client read wrong fields");

    weasel::UIStyle current;
    Read(archive, current);
    Check(current != style, "Colors should not be in the archive");
    Check(weasel::DecodeAuxiliaryColors(colors, current), "Cannot decode colors");
    Check(current != style, "Buttons should not be in the archive");
    Check(weasel::DecodePanelButtons(body.substr(colorEnd + 1 + buttons.size(), 2), current),
          "Cannot decode panel buttons");
    Check(!(current != style), "Style changed after a round trip");
    for (const auto* bad : {L"", L"1", L"100", L"0x"})
      Check(!weasel::DecodePanelButtons(bad, current) && !(current != style),
            "Malformed buttons were accepted");

    for (const auto* bad : {L"", L"1,2", L"1;2;3", L"1,2,3,4", L"1,2,x", L"1,2,99999999999"})
      Check(!weasel::DecodeAuxiliaryColors(bad, current) && !(current != style),
            "Malformed colors were accepted");

    // Servers from v0.1.39 and v0.1.40 send version 1.
    style.show_paging = false;
    style.show_emoji_button = true;
    std::wostringstream stream;
    {
      boost::archive::text_woarchive output(stream);
      output << static_cast<const weasel::UIStyle&>(style);
    }
    weasel::UIStyle upgraded;
    Read(stream.str(), upgraded);
    Check(!(upgraded != style), "Cannot read a version 1 style");
    bool rejected = false;
    try {
      Read(stream.str(), old);
    } catch (const boost::archive::archive_exception& e) {
      rejected = e.code == boost::archive::archive_exception::unsupported_class_version;
    }
    Check(rejected, "Version 1 no longer reproduces the original failure");
    std::cout << "Style wire compatibility passed\n";
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
