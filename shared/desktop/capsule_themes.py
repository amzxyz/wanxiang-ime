"""Generate desktop theme resources from the same sRGB palette as Weasel."""
from pathlib import Path
import sys

# id, name, surface, ink, secondary, selection, selected ink, selected secondary, accent
PRESETS = [
    ("morandi", "莫兰迪绿", "fdfefd", "1e352f", "526c63", "dceee8", "1e352f", "385e52", "197562"),
    ("mist", "雾霭蓝", "fcfdff", "233649", "536b82", "dfebf6", "233649", "395a77", "386a97"),
    ("wisteria", "藤萝紫", "fefdff", "352c43", "736585", "ece6f6", "352c43", "5c4971", "755692"),
    ("apricot", "杏仁茶", "fffefa", "423428", "79644e", "f7ead7", "423428", "735131", "99602e"),
    ("rose", "蔷薇粉", "fffdfd", "452f39", "815e6a", "f6e4e7", "452f39", "724253", "a24e68"),
    ("pine", "松林夜", "202c2a", "edf6f1", "acc2ba", "2e4842", "edf6f1", "c0dcd2", "88cdb6"),
]


def squirrel(source):
    def abgr(rgb):
        return "0x" + bytes.fromhex(rgb)[::-1].hex()

    lines = []
    for key, name, bg, fg, muted, active, ink, secondary, accent in PRESETS:
        lines.extend([f"  capsule_{key}:", f"    name: {name} · 渐变胶囊",
                      "    author: 万象拼音", "    color_space: srgb",
                      "    corner_radius: 10", "    hilited_corner_radius: 6",
                      "    border_width: 1", "    border_height: 0",
                      "    line_spacing: 8", "    spacing: 6",
                      '    candidate_format: "[label]  [candidate] [comment]"'])
        for field, value in {
            "back": bg, "text": fg, "candidate_text": fg, "label": muted,
            "comment_text": muted, "hilited_text": ink, "hilited_back": active,
            "hilited_candidate_back": active, "hilited_candidate_text": ink,
            "hilited_candidate_label": secondary, "hilited_comment_text": secondary,
            "auxiliary_mark": accent, "accent_text": accent,
        }.items():
            lines.append(f"    {field}_color: {abgr(value)}")
    marker = "preset_color_schemes:\n"
    if source.count(marker) != 1:
        raise ValueError("Invalid Squirrel preset map")
    return source.replace(marker, marker + "\n".join(lines) + "\n")


def classic(root):
    for key, name, bg, fg, muted, active, ink, secondary, accent in PRESETS:
        folder = root / ("wanxiang-" + key)
        folder.mkdir(parents=True, exist_ok=True)
        for stem, color, radius in [("panel", bg, 9), ("active", active, 5)]:
            mark = (f'<rect x="2" y="7" width="3" height="10" rx="1.5" fill="#{accent}"/>'
                    if stem == "active" else "")
            (folder / (stem + ".svg")).write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" width="24" height="24">'
                f'<rect width="24" height="24" rx="{radius}" fill="#{color}"/>{mark}</svg>')
        for stem, points in [("prev", "10 3 5 8 10 13"), ("next", "6 3 11 8 6 13")]:
            (folder / (stem + ".svg")).write_text(
                '<svg xmlns="http://www.w3.org/2000/svg" width="16" height="16">'
                f'<polyline points="{points}" fill="none" stroke="#{fg}" stroke-width="1.6"/></svg>')
        (folder / "theme.conf").write_text(f"""[Metadata]
Name=万象 · {name}
Version=1
Author=万象拼音
ScaleWithDPI=True

[InputPanel]
NormalColor=#{fg}
HighlightColor=#{ink}
HighlightBackgroundColor=#{active}
HighlightCandidateColor=#{ink}
CandidateLabelColor=#{muted}
HighlightCandidateLabelColor=#{secondary}
CandidateCommentColor=#{muted}
HighlightCandidateCommentColor=#{secondary}
LabelTextSizeFactor=80
CommentTextSizeFactor=85
PageButtonAlignment=Last Candidate

[InputPanel/TextMargin]
Left=10
Right=8
Top=6
Bottom=6

[InputPanel/ContentMargin]
Left=6
Right=6
Top=6
Bottom=6

[InputPanel/Background]
Image=panel.svg
Color=#{bg}

[InputPanel/Background/Margin]
Left=10
Right=10
Top=10
Bottom=10

[InputPanel/Highlight]
Image=active.svg
Color=#{active}

[InputPanel/Highlight/Margin]
Left=6
Right=6
Top=6
Bottom=6

[InputPanel/PrevPage]
Image=prev.svg

[InputPanel/NextPage]
Image=next.svg

[Menu]
NormalColor=#{fg}
HighlightCandidateColor=#{ink}

[Menu/Background]
Color=#{bg}

[Menu/Highlight]
Color=#{active}

[Menu/TextMargin]
Left=10
Right=10
Top=6
Bottom=6
""", encoding="utf-8")


if __name__ == "__main__":
    classic(Path(sys.argv[1]))
