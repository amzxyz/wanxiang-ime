#pragma once

#include <WeaselIPCData.h>
#include <WanxiangColorValue.h>

namespace weasel {

// Maps a color key to the corresponding UIStyle field, or nullptr when the key
// is unknown. This is the single source of truth for key-to-field resolution.
inline const int* GetStyleColorField(const UIStyle& style,
                                     const std::string& key) {
  if (key == "back_color")
    return &style.back_color;
  if (key == "shadow_color")
    return &style.shadow_color;
  if (key == "prevpage_color")
    return &style.prevpage_color;
  if (key == "nextpage_color")
    return &style.nextpage_color;
  if (key == "text_color")
    return &style.text_color;
  if (key == "candidate_text_color")
    return &style.candidate_text_color;
  if (key == "candidate_back_color")
    return &style.candidate_back_color;
  if (key == "border_color")
    return &style.border_color;
  if (key == "hilited_text_color")
    return &style.hilited_text_color;
  if (key == "hilited_back_color")
    return &style.hilited_back_color;
  if (key == "hilited_candidate_text_color")
    return &style.hilited_candidate_text_color;
  if (key == "hilited_candidate_back_color")
    return &style.hilited_candidate_back_color;
  if (key == "hilited_candidate_shadow_color")
    return &style.hilited_candidate_shadow_color;
  if (key == "hilited_shadow_color")
    return &style.hilited_shadow_color;
  if (key == "candidate_shadow_color")
    return &style.candidate_shadow_color;
  if (key == "candidate_border_color")
    return &style.candidate_border_color;
  if (key == "hilited_candidate_border_color")
    return &style.hilited_candidate_border_color;
  if (key == "label_color")
    return &style.label_text_color;
  if (key == "hilited_label_color")
    return &style.hilited_label_text_color;
  if (key == "comment_text_color")
    return &style.comment_text_color;
  if (key == "hilited_comment_text_color")
    return &style.hilited_comment_text_color;
  if (key == "hilited_mark_color")
    return &style.hilited_mark_color;
  if (key == "auxiliary_back_color")
    return &style.auxiliary_back_color;
  if (key == "auxiliary_text_color")
    return &style.auxiliary_text_color;
  if (key == "auxiliary_mark_color")
    return &style.auxiliary_mark_color;
  return nullptr;
}

inline int* GetStyleColorField(UIStyle& style, const std::string& key) {
  return const_cast<int*>(
      GetStyleColorField(static_cast<const UIStyle&>(style), key));
}

}  // namespace weasel
