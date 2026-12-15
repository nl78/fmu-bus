"""
Draw the logo of fmu-bus from one geometry, after the Material "lan" pictogram: a bus line crossing from edge to edge,
three hollow nodes in zigzag above and below it, a frame on its way.

- the tile (indigo square, white glyph): icon of the generated FMUs (FMI 3.0 §2.4.10: terminalsAndIcons/icon.png
  and icon.svg) and favicon of the documentation
- the glyph alone (white, transparent background): logo in the indigo header of the documentation
- the icons of the application fmu-bus-gui, as those of the FMU Manipulation Toolbox (400 × 400 pixels): the tile at
  85 % of the image on macOS and Linux (icon-app.png), a disk on Windows (icon-round.png)

    python tools/make_icon.py          # writes fmu_bus/icons/icon.svg, icon.png, docs/assets/logo.svg, favicon.svg,
                                       # fmu_bus/gui/images/icon-app.png, icon-round.png

Not shipped; the icons it writes are.
"""

from pathlib import Path

GRID = 24                       # units of the drawing, those of the Material icons
SIZE = 256                      # pixels of icon.png and declared size of the SVGs
BACKGROUND = "#3F51B5"          # indigo, the primary color of the documentation
FOREGROUND = "#FFFFFF"
FRAME = "#FFC107"               # amber

TILE_CORNER = 4.4
TILE_MARGIN, TILE_SCALE = 3.6, 0.7          # the glyph inside the tile
APP_SIZE = 400                              # pixels of the icons of the application
APP_TILE = 0.85                             # part of the image of icon-app.png covered by the tile
ROUND_SCALE = 0.62                          # the glyph inside the disk of icon-round.png, within the circle
BUS_Y, BUS_WIDTH = 12, 2                    # the bus crosses the whole width, of the glyph or of the tile
NODES = ((6, -1), (18, -1), (12, +1))       # center x, side of the bus (-1 above, +1 below)
NODE_W, NODE_H, NODE_CORNER, NODE_STROKE = 8, 7, 2.4, 2
NODE_GAP = 3                                # from the bus axis to the node
STUB_WIDTH = 2
FRAME_X, FRAME_W, FRAME_H, FRAME_CORNER = 8.2, 2.8, 4, 0.8

ROOT = Path(__file__).resolve().parents[1]
ICONS = ROOT / "fmu_bus" / "icons"
ASSETS = ROOT / "docs" / "assets"
GUI_IMAGES = ROOT / "fmu_bus" / "gui" / "images"


def glyph():
    """(color, x, y, width, height, corner, stroke) in a canvas of GRID × GRID, y downwards; no stroke: filled."""
    yield FOREGROUND, 0, BUS_Y - BUS_WIDTH / 2, GRID, BUS_WIDTH, 0, None
    for x, side in NODES:
        near = BUS_Y + side * NODE_GAP                      # edge of the node towards the bus
        y = near if side > 0 else near - NODE_H
        yield FOREGROUND, x - STUB_WIDTH / 2, min(BUS_Y, near) - 0.5, STUB_WIDTH, NODE_GAP + 1, 0, None
        yield FOREGROUND, x - NODE_W / 2, y, NODE_W, NODE_H, NODE_CORNER, NODE_STROKE
    yield FRAME, FRAME_X, BUS_Y - FRAME_H / 2, FRAME_W, FRAME_H, FRAME_CORNER, None


def tile(corner=TILE_CORNER, scale=TILE_SCALE):
    """The glyph scaled in an indigo tile; its bus still crosses from edge to edge. With `corner` GRID / 2: a disk."""
    yield BACKGROUND, 0, 0, GRID, GRID, corner, None
    s, margin = scale, GRID * (1 - scale) / 2
    for color, x, y, width, height, corner, stroke in glyph():
        if width == GRID:                                   # the bus
            yield color, 0, margin + y * s, GRID, height * s, 0, None
        else:
            yield (color, margin + x * s, margin + y * s, width * s, height * s, corner * s,
                   stroke and stroke * s)


def placed(shapes, part):
    """The shapes scaled to `part` of the canvas, centered."""
    offset = GRID * (1 - part) / 2
    for color, x, y, width, height, corner, stroke in shapes:
        yield (color, offset + x * part, offset + y * part, width * part, height * part, corner * part,
               stroke and stroke * part)


def svg(shapes) -> str:
    lines = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{SIZE}" height="{SIZE}" viewBox="0 0 {GRID} {GRID}">']
    for color, x, y, width, height, corner, stroke in shapes:
        if stroke:                                          # SVG strokes are centered: same outer box
            x, y, width, height, corner = (x + stroke / 2, y + stroke / 2, width - stroke, height - stroke,
                                           corner - stroke / 2)
            paint = f'fill="none" stroke="{color}" stroke-width="{stroke:.4g}"'
        else:
            paint = f'fill="{color}"'
        lines.append(f'  <rect x="{x:.4g}" y="{y:.4g}" width="{width:.4g}" height="{height:.4g}" rx="{corner:.4g}" '
                     f'{paint}/>')
    lines.append("</svg>")
    return "\n".join(lines) + "\n"


def png(shapes, path: Path, supersampling: int = 4, size: int = SIZE):
    from PIL import Image, ImageDraw

    k = size * supersampling / GRID
    image = Image.new("RGBA", (size * supersampling,) * 2, (0, 0, 0, 0))
    draw = ImageDraw.Draw(image)
    for color, x, y, width, height, corner, stroke in shapes:
        box = [round(x * k), round(y * k), round((x + width) * k) - 1, round((y + height) * k) - 1]
        if stroke:                                          # Pillow strokes inside the box
            draw.rounded_rectangle(box, radius=corner * k, outline=color, width=round(stroke * k))
        else:
            draw.rounded_rectangle(box, radius=corner * k, fill=color)
    image.resize((size, size), Image.LANCZOS).save(path, optimize=True)


def main():
    ICONS.mkdir(parents=True, exist_ok=True)
    written = {ICONS / "icon.svg": svg(tile()), ASSETS / "favicon.svg": svg(tile()), ASSETS / "logo.svg": svg(glyph())}
    for path, text in written.items():
        path.write_text(text, encoding="utf-8")
    png(list(tile()), ICONS / "icon.png")
    png(list(placed(tile(), APP_TILE)), GUI_IMAGES / "icon-app.png", size=APP_SIZE)
    png(list(tile(GRID / 2, ROUND_SCALE)), GUI_IMAGES / "icon-round.png", size=APP_SIZE)
    for path in [*written, ICONS / "icon.png", GUI_IMAGES / "icon-app.png", GUI_IMAGES / "icon-round.png"]:
        print(f"Written {path.relative_to(ROOT)}")


if __name__ == "__main__":
    main()
