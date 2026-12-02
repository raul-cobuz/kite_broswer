"""Generate embedded tracking rules and the native and CSS avatar palettes."""
import json
from pathlib import Path
import sys


def tracking_header(rules):
    lines = ["#pragma once", "#include <array>"]
    for key, symbol in (("exact_names", "kTrackingNames"), ("prefixes", "kTrackingPrefixes")):
        values = rules[key]
        if any(not isinstance(value, str) or not value for value in values):
            raise ValueError(f"{key} must contain nonempty strings")
        lines.append(f"inline constexpr std::array<const char *, {len(values)}> {symbol} = {{")
        lines.extend(f"    {json.dumps(value)}," for value in values)
        lines.append("};")
    encoded = json.dumps(rules, separators=(",", ":"))
    lines.append(f"inline constexpr char kTrackingParamsJson[] = {json.dumps(encoded)};")
    return "\n".join(lines) + "\n"


def avatar_assets(colors):
    rows = []
    css = []
    guest = None
    for color in colors:
        channels = [color[key] for key in ("r", "g", "b")]
        if not all(0 <= channel <= 1 for channel in channels):
            raise ValueError(f"invalid RGB components for {color['name']}")
        initializer = "{" + ", ".join(map(str, channels)) + "}"
        if color["name"] == "guest":
            if guest is not None:
                raise ValueError("duplicate guest avatar")
            guest = initializer
            selector = ".avatar-guest"
        else:
            selector = f".avatar-color-{len(rows)}"
            rows.append(f"    {initializer},")
        rgb = "".join(f"{int(channel * 255 + 0.5):02x}" for channel in channels)
        css.append(f".kite-toolbar label{selector}, .profile-card .ext-icon{selector}, {selector} "
                   f"{{ background-color: #{rgb}; color: #fff; }}")
    if not rows or guest is None:
        raise ValueError("avatar palette requires named colors and a guest color")
    stylesheet = "\n".join(css) + "\n"
    header = ("#pragma once\nstruct AvatarColor { double red, green, blue; };\n"
              "inline constexpr AvatarColor kAvatarColors[] = {\n" + "\n".join(rows) + "\n};\n"
              f"inline constexpr AvatarColor kGuestAvatarColor = {guest};\n"
              'inline constexpr char kAvatarCss[] = R"CSS(\n' + stylesheet + ')CSS";\n')
    return header, stylesheet


if __name__ == "__main__":
    tracking, avatars, output = map(Path, sys.argv[1:])
    header, css = avatar_assets(json.loads(avatars.read_text()))
    output.mkdir(parents=True, exist_ok=True)
    (output / "tracking_params.inc").write_text(tracking_header(json.loads(tracking.read_text())))
    (output / "avatar_colors_gen.h").write_text(header)
    (output / "avatar_colors_gen.css").write_text(css)
