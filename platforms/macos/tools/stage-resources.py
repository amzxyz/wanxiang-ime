#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
import hashlib
import json
from pathlib import Path
import plistlib
import re
import shutil
import sys
import zipfile

import yaml

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "shared/tools"))
from desktop_scheme import desktop_english


def squirrel(source, weasel):
    # Preserve ABGR literals (including transparent alpha) and macOS-specific settings.
    config = yaml.load(weasel, Loader=yaml.BaseLoader)
    windows = config["preset_color_schemes"]
    defaults = config.get("style", {})
    before, rest = source.split("preset_color_schemes:\n")
    presets, after = rest.split("\napp_options:")
    blocks = re.split(r"(?m)(?=^  [\w-]+:\s*$)", presets)
    extra = [block for block in blocks if block.partition(":")[0].strip() not in windows]
    aliases = {"hilited_label_color": "hilited_candidate_label_color"}
    lines = ["wanxiang_theme_order: " + json.dumps(" ".join(windows)), "preset_color_schemes:"]
    for key, scheme in windows.items():
        if not re.fullmatch(r"[\w-]+", key) or scheme.get("color_format", "abgr") != "abgr":
            raise ValueError(f"Unsupported Windows theme: {key}")
        # Windows presets may override only colors or a subset of layout fields.
        style = {**defaults, **scheme.get("style", {})}
        layout = {**defaults.get("layout", {}), **style.get("layout", {})}
        lines.append(f"  {key}:")
        for field in ("name", "author"):
            if field in scheme:
                lines.append(f"    {field}: " + json.dumps(scheme[field], ensure_ascii=False))
        lines.append("    color_space: srgb")
        for field, value in scheme.items():
            if not field.endswith("_color"):
                continue
            if not re.fullmatch(r"0x[0-9a-fA-F]{6}(?:[0-9a-fA-F]{2})?", value):
                raise ValueError(f"Invalid {key}/{field}")
            lines.append(f"    {aliases.get(field, field)}: {value}")
        # AppKit uses logical points. Keep the native 16 pt body and scale the other roles.
        for role in ("label_font_point", "comment_font_point"):
            size = round(16 * int(style[role]) / int(style["font_point"]))
            lines.append(f"    {role}: {size}")
        lines.extend([f"    corner_radius: {int(layout['corner_radius'])}",
                      f"    hilited_corner_radius: {int(layout['round_corner'])}",
                      "    border_width: 1", "    border_height: 0",
                      "    line_spacing: 8", "    spacing: 6",
                      '    candidate_format: "[label]  [candidate] [comment]"'])
    return before + "\n".join(lines) + "\n" + "".join(extra) + "\napp_options:" + after


def stage(project, sdk, scheme, app, version):
    if not re.fullmatch(r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)", version):
        raise ValueError(f"Invalid product version {version!r}")
    contents = app / "Contents"
    resources = contents / "Resources"
    shared = contents / "SharedSupport"
    shared.mkdir(parents=True)
    notices = resources / "Notices"
    shutil.copytree(sdk / "notices", notices)
    shutil.copy2(project / "LICENSE.txt", notices / "Squirrel-GPL.txt")
    shutil.copy2(sdk / "evo-receipt.json", resources)
    shutil.copy2(project / "../../shared/manifests/macos-upstream.json", resources)

    info = plistlib.loads((project / "resources/Info.plist").read_bytes())
    info["CFBundleVersion"] = version
    info["CFBundleShortVersionString"] = version
    (contents / "Info.plist").write_bytes(plistlib.dumps(info))

    for catalog in (project / "resources").glob("*.xcstrings"):
        languages = {}
        for key, item in json.loads(catalog.read_text())["strings"].items():
            for locale, value in item.get("localizations", {}).items():
                if unit := value.get("stringUnit"):
                    languages.setdefault(locale, {})[key] = unit["value"]
        for locale, strings in languages.items():
            folder = resources / f"{locale}.lproj"
            folder.mkdir(exist_ok=True)
            (folder / (catalog.stem + ".strings")).write_bytes(plistlib.dumps(strings, fmt=plistlib.FMT_BINARY))

    manifest = json.loads((scheme / "manifest.json").read_text())
    with (scheme / "wanxiang.zip").open("rb") as stream:
        if hashlib.file_digest(stream, "sha256").hexdigest() != manifest["sha256"]:
            raise ValueError("Bundled scheme checksum mismatch")
    with zipfile.ZipFile(scheme / "wanxiang.zip") as archive:
        # Use the same shared scheme as Windows, with the mobile keyboards excluded.
        mobile = {f"wanxiang_{n}key.schema.yaml" for n in (9, 14, 17, 18)}
        desktop = {"wanxiang.schema.yaml", "wanxiang_english.schema.yaml"}
        if not desktop.issubset(archive.namelist()) or not desktop.issubset(manifest["file_hashes"]):
            raise ValueError("Desktop input requires both Wanxiang and standalone English")
        archive.extractall(shared, [n for n in archive.namelist() if n not in mobile])
    packaged = {key: value for key, value in manifest["file_hashes"].items() if key not in mobile}
    english = "wanxiang_english.schema.yaml"
    manifest["source_english"] = packaged[english]
    data = desktop_english((shared / english).read_text(encoding="utf-8")).encode("utf-8")
    (shared / english).write_bytes(data)
    packaged[english] = {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
    manifest["file_hashes"] = packaged
    manifest["files"] = len(packaged)
    manifest["source_zip_sha256"] = manifest.pop("sha256")
    (resources / "wanxiang-scheme-manifest.json").write_text(json.dumps(manifest, indent=2) + "\n")
    source = (project / "data/squirrel.yaml").read_text(encoding="utf-8")
    (shared / "squirrel.yaml").write_text(squirrel(source, (shared / "weasel.yaml").read_text(encoding="utf-8")), encoding="utf-8")


if __name__ == "__main__":
    stage(*(Path(item) for item in sys.argv[1:5]), sys.argv[5])
