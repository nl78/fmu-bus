"""
Draw the logo of fmu-bus, the icon of the generated FMUs (FMI 3.0 §2.4.10: terminalsAndIcons/icon.png and icon.svg),
from one geometry: three nodes on a bus line, a frame on its way.

    python tools/make_icon.py          # writes fmu_bus/icons/icon.svg and icon.png (needs Pillow)

Not shipped; the icons it writes are.
"""

from pathlib import Path

SIZE = 256
BACKGROUND = "#3F51B5"          # indigo, the primary color of the documentation
FOREGROUND = "#FFFFFF"
FRAME = "#FFC107"               # amber

CORNER = 44
BUS_Y, BUS_X1, BUS_X2, BUS_WIDTH = 168, 36, 220, 16
NODES_X = (68, 128, 188)        # centers
NODE_W, NODE_H, NODE_Y, NODE_CORNER = 46, 40, 64, 8
STUB_WIDTH = 10
FRAME_X, FRAME_W, FRAME_H = 84, 28, 24

OUTPUT = Path(__file__).resolve().parents[1] / "fmu_bus" / "icons"


def shapes():
    """(kind, color, x, y, width, height, corner) in a canvas of SIZE × SIZE, y downwards."""
    yield "rect", BACKGROUND, 0, 0, SIZE, SIZE, CORNER
    for x in NODES_X:
        yield "rect", FOREGROUND, x - STUB_WIDTH / 2, NODE_Y + NODE_H - 2, STUB_WIDTH, BUS_Y - NODE_Y - NODE_H + 2, 0
        yield "rect", FOREGROUND, x - NODE_W / 2, NODE_Y, NODE_W, NODE_H, NODE_CORNER
    yield "rect", FOREGROUND, BUS_X1, BUS_Y - BUS_WIDTH / 2, BUS_X2 - BUS_X1, BUS_WIDTH, BUS_WIDTH / 2
    yield "rect", FRAME, FRAME_X, BUS_Y - FRAME_H / 2, FRAME_W, FRAME_H, 6


def svg() -> str:
    lines = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{SIZE}" height="{SIZE}" viewBox="0 0 {SIZE} {SIZE}">']
    for _, color, x, y, width, height, corner in shapes():
        lines.append(f'  <rect x="{x:g}" y="{y:g}" width="{width:g}" height="{height:g}" rx="{corner:g}" '
                     f'fill="{color}"/>')
    lines.append("</svg>")
    return "\n".join(lines) + "\n"


def png(path: Path, scale: int = 4):
    from PIL import Image, ImageDraw

    image = Image.new("RGBA", (SIZE * scale, SIZE * scale), (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    for _, color, x, y, width, height, corner in shapes():
        draw.rounded_rectangle([x * scale, y * scale, (x + width) * scale - 1, (y + height) * scale - 1],
                               radius=corner * scale, fill=color)
    image.resize((SIZE, SIZE), Image.LANCZOS).save(path, optimize=True)


def main():
    OUTPUT.mkdir(parents=True, exist_ok=True)
    (OUTPUT / "icon.svg").write_text(svg(), encoding="utf-8")
    png(OUTPUT / "icon.png")
    print(f"Written {OUTPUT / 'icon.svg'} and {OUTPUT / 'icon.png'}")


if __name__ == "__main__":
    main()
