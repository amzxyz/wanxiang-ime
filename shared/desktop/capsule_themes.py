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
    if len(sys.argv) == 3:
        # Keep Linux's native renderer and the optional Classic UI themes in sync.
        Path(sys.argv[2]).write_text("".join(
            "    {" + ", ".join("0x" + color for color in row[2:]) + "},\n"
            for row in PRESETS), encoding="ascii")
