"""Build Fcitx choices and fallback palettes from shared desktop presets."""
import json
from pathlib import Path
import re
import sys

import yaml


def presets():
    config = yaml.load(Path(__file__).with_name("wanxiang_ime.yaml").read_text(encoding="utf-8"),
                       Loader=yaml.BaseLoader)
    themes = config["preset_color_schemes"]
    ids = list(dict.fromkeys(config["wanxiang_preset_order"] + list(themes)))
    for key in ids:
        if key == "native":
            continue
        theme = themes[key]
        if not re.fullmatch(r"[A-Za-z0-9_-]+", key) or theme.get("color_format", "abgr") != "abgr":
            raise ValueError(key)

        def rgb(field, fallback):
            value = theme.get(field)
            if not value:
                return fallback
            if not re.fullmatch("0x[0-9a-fA-F]{6}([0-9a-fA-F]{2})?", value):
                raise ValueError((key, field, value))
            return (value[-2:] + value[-4:-2] + value[-6:-4]).lower()

        bg = rgb("back_color", "ffffff")
        fg = rgb("candidate_text_color", rgb("text_color", "000000"))
        ink = rgb("hilited_candidate_text_color", rgb("hilited_text_color", fg))
        yield (key, theme.get("name", key), bg, fg, rgb("comment_text_color", fg),
               rgb("hilited_candidate_back_color", rgb("hilited_back_color", bg)), ink,
               rgb("hilited_comment_text_color", ink), rgb("hilited_mark_color", ink))


PRESETS = list(presets())


def choices(folder):
    ids = [row[0] for row in PRESETS]
    names = [key.removeprefix("capsule_") for key in ids]
    if len(names) != len(set(names)):
        raise ValueError("Duplicate Fcitx theme name")
    (folder / "wanxiang-theme-ids.inc").write_text(", ".join(map(json.dumps, ids)) + "\n")
    enums = ", ".join("Theme" + str(i) for i in range(len(ids)))
    options = ", ".join(f'N_("{name}")' for name in names)
    (folder / "wanxiang-theme-enum.inc").write_text(
        f"enum class PanelTheme {{ {enums} }};\n"
        f"FCITX_CONFIG_ENUM_NAME_WITH_I18N(PanelTheme, {options})\n"
        "inline constexpr const char *desktopThemeIds[] = {" + ", ".join(map(json.dumps, ids)) + "};\n")
    (folder / "wanxiang-theme-labels.inc").write_text("".join(
        '    {QStringLiteral("' + key + '"), QStringLiteral(' + json.dumps(row[1], ensure_ascii=False) + ')},\n'
        for key, row in zip(names, PRESETS)), encoding="utf-8")


def classic(root):
    for key, name, bg, fg, muted, active, ink, secondary, accent in PRESETS:
        folder = root / ("wanxiang-" + key.removeprefix("capsule_"))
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
        choices(Path(sys.argv[2]).parent)
        # Keep Linux's native renderer and the optional Classic UI themes in sync.
        Path(sys.argv[2]).write_text("".join(
            "    {" + ", ".join("0x" + color for color in row[2:]) + "},\n"
            for row in PRESETS), encoding="ascii")
