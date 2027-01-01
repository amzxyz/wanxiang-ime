// Decode the exact native candidate wire format, not a UI text approximation.
#include <windows.h>
#include <boost/archive/text_wiarchive.hpp>
#include <WeaselIPCData.h>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <sstream>
#include <stdexcept>

std::wstring ReadUtf16(const wchar_t* path) {
  std::ifstream input(std::filesystem::path(path), std::ios::binary);
  if (!input) throw std::runtime_error("Cannot read native candidate archive");
  const std::string bytes((std::istreambuf_iterator<char>(input)), {});
  if (bytes.empty() || bytes.size() % sizeof(wchar_t))
    throw std::runtime_error("Invalid UTF-16 candidate archive");
  std::wstring text(bytes.size() / sizeof(wchar_t), L'\0');
  std::memcpy(text.data(), bytes.data(), bytes.size());
  return text;
}

// The full preview lists the highlighted row. Each word must be followed by its
// own comment, not by the comment in the same slot of the first row.
void CheckPreview(const std::wstring& preview, const weasel::CandidateInfo& info,
                  size_t row_size) {
  const size_t first = info.highlighted / row_size * row_size;
  if (!first || first + row_size > info.candies.size())
    throw std::runtime_error("Expected a full highlighted row below the first one");
  size_t pos = preview.find(L"  [");
  if (pos == std::wstring::npos) throw std::runtime_error("Missing full preview");
  bool distinct = false;
  for (size_t i = first; i < first + row_size; ++i) {
    const auto& word = info.candies[i].str;
    const auto& comment = info.comments[i].str;
    distinct |= comment != info.comments[i - first].str;
    pos = preview.find(word, pos);
    if (pos == std::wstring::npos)
      throw std::runtime_error("Preview is missing candidate " + std::to_string(i));
    pos += word.size();
    const auto expected = L" " + comment + L" ";
    if (preview.compare(pos, expected.size(), expected))
      throw std::runtime_error("Preview shows a wrong comment for candidate " +
                               std::to_string(i));
    pos += expected.size() - 1;
  }
  if (!distinct)
    throw std::runtime_error("Both rows have the same comments, nothing was tested");
}

int wmain(int argc, wchar_t** argv) {
  if (argc != 4 && argc != 6) return 2;
  try {
    std::wistringstream stream(ReadUtf16(argv[1]));
    boost::archive::text_wiarchive archive(stream);
    weasel::CandidateInfo candidates;
    archive >> candidates;
    if (argc == 4 && std::wstring(argv[2]) == L"--first") {
      if (candidates.candies.empty() || candidates.candies.front().str != argv[3])
        throw std::runtime_error("Committed text differs from the first displayed candidate");
      return 0;
    }
    const auto expected = static_cast<size_t>(std::stoi(argv[2]));
    if (candidates.candies.size() != expected || candidates.labels.size() != expected ||
        candidates.currentPage != std::stoi(argv[3]))
      throw std::runtime_error("Unexpected candidate count or page number");
    if (argc == 6) CheckPreview(ReadUtf16(argv[4]), candidates, std::stoul(argv[5]));
    std::cout << "Native candidate page: " << candidates.candies.size()
              << " entries, page " << candidates.currentPage << '\n';
    return 0;
  } catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
  }
}
