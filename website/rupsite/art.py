"""SVG art made in code: the mark, the tile pattern and the supply chart.

Everything uses currentColor or CSS variables, so both themes recolour it for free.
"""
import math

from .facts import MINT_BLOCKS, TOTAL_SUPPLY, COIN, issued


def _star_points(cx, cy, r, n=8, step=3):
    pts = [(cx + r * math.cos(2 * math.pi * k / n - math.pi / 2),
            cy + r * math.sin(2 * math.pi * k / n - math.pi / 2)) for k in range(n)]
    order, k = [], 0
    for _ in range(n):
        order.append(pts[k])
        k = (k + step) % n
    return " ".join(f"{x:.2f},{y:.2f}" for x, y in order)


def _octagram(cx, cy, r):
    """Two squares turned 45 degrees: the eight-pointed star."""
    a = [(cx + r * math.cos(math.pi / 4 * k), cy + r * math.sin(math.pi / 4 * k)) for k in range(8)]
    sq1 = " ".join(f"{x:.2f},{y:.2f}" for x, y in a[0::2])
    sq2 = " ".join(f"{x:.2f},{y:.2f}" for x, y in a[1::2])
    return sq1, sq2


# The Rupaya logo, from "Rupaya Logo Files" via the wallet's Art.kt (box 255.9 x 232.12).
LOGO_PATH = "M136.26,155.1L161.4,199.89L138.47,224.15C133.68,229.21 126.95,232.12 119.99,232.12C110.42,232.12 101.75,226.84 97.37,218.35L11.14,51.48L118.95,51.48C129.35,51.48 137.82,59.94 137.82,70.35C137.82,80.76 129.35,89.22 118.95,89.22L99.28,89.22L112.81,113.33L93.59,113.33L102.9,129.33L121.8,129.33L127.28,139.1L108.34,139.1L117.65,155.1ZM248.18,108.09L175.79,184.66L159.2,155.1L176.36,155.1L167.06,139.1L150.22,139.1L144.73,129.33L161.61,129.33L152.31,113.33L135.75,113.33L132.15,106.91C147.1,101.5 157.82,87.15 157.82,70.35C157.82,48.92 140.38,31.48 118.95,31.48L1.6,31.48C0,24.99 1.02,18.11 4.6,12.22C9.26,4.57 17.38,0 26.32,0C26.54,0 26.77,0 27,0.01L137.75,0L138.09,0L138.43,0.01C142.81,0.2 147.09,1.52 150.81,3.84L151.2,4.09L151.58,4.35L243.62,69.32C249.86,73.4 253.97,79.95 254.92,87.36C255.9,94.97 253.44,102.52 248.18,108.09Z"


def mark(size=40, title="Rupaya"):
    """The logo in currentColor; size is the width."""
    h = round(size * 232.12 / 255.9, 2)
    return (f'<svg class="mark" width="{size}" height="{h}" viewBox="0 0 255.9 232.12" role="img" '
            f'aria-label="{title}"><path fill="currentColor" d="{LOGO_PATH}"/></svg>')


def hero_star():
    """The large interlaced star used on the home page."""
    rings = []
    for r, w, cls in ((190, 2, "ln"), (150, 1.2, "ln2"), (110, 2, "ln")):
        s1, s2 = _octagram(200, 200, r)
        rings.append(f'<polygon class="{cls}" points="{s1}" stroke-width="{w}"/>'
                     f'<polygon class="{cls}" points="{s2}" stroke-width="{w}"/>')
    star = _star_points(200, 200, 180, 8, 3)
    inner = _star_points(200, 200, 70, 8, 3)
    return ('<svg class="hero-star" viewBox="0 0 400 400" aria-hidden="true">'
            '<g fill="none" stroke="currentColor" stroke-linejoin="round">'
            + "".join(rings)
            + f'<polygon class="acc" points="{star}" stroke-width="1.5"/>'
            + f'<polygon class="acc" points="{inner}" stroke-width="2.5"/>'
            + '<circle cx="200" cy="200" r="40" stroke-width="2"/>'
            + '<circle class="dot" cx="200" cy="200" r="10"/>'
            + '</g></svg>')


def tile_svg():
    """A seamless 8-fold tile (served as static/tile.svg, used as a faint background)."""
    parts = []
    for cx, cy in ((0, 0), (120, 0), (0, 120), (120, 120), (60, 60)):
        parts.append(f'<polygon points="{_star_points(cx, cy, 42, 8, 3)}"/>')
        s1, s2 = _octagram(cx, cy, 24)
        parts.append(f'<polygon points="{s1}"/><polygon points="{s2}"/>')
    return ('<svg xmlns="http://www.w3.org/2000/svg" width="120" height="120" viewBox="0 0 120 120">'
            '<g fill="none" stroke="#000" stroke-width="1" stroke-linejoin="round">'
            + "".join(parts) + "</g></svg>\n")


def supply_chart(launched_height=None):
    """Issued supply against block height, with the end of the mint marked.

    `launched_height` (None before mainnet) draws a 'you are here' marker.
    """
    W, H, L, R, T, B = 720, 360, 64, 24, 24, 48
    xmax = 700_000
    pw, ph = W - L - R, H - T - B

    def x(h):
        return L + pw * h / xmax

    def y(p):
        return T + ph * (1 - p / TOTAL_SUPPLY)

    pts = [(h, issued(h)) for h in range(0, xmax + 1, 17_520)] + [(MINT_BLOCKS, issued(MINT_BLOCKS))]
    pts = sorted(set(pts))
    line = " ".join(f"{x(h):.1f},{y(p):.1f}" for h, p in pts)
    area = f"{x(0):.1f},{y(0):.1f} " + line + f" {x(xmax):.1f},{y(0):.1f}"
    grid, labels = [], []
    for m in range(0, 101, 25):
        p = TOTAL_SUPPLY * m // 100
        grid.append(f'<line x1="{L}" x2="{W - R}" y1="{y(p):.1f}" y2="{y(p):.1f}" class="grid"/>')
        labels.append(f'<text x="{L - 10}" y="{y(p) + 4:.1f}" text-anchor="end">{m}M</text>')
    for yr, h in ((0, 0), (1, 262_800), (2, 525_600)):
        labels.append(f'<text x="{x(h):.1f}" y="{H - B + 20}" text-anchor="middle">'
                      f'{"launch" if yr == 0 else f"year {yr}"}</text>')
    xm = x(MINT_BLOCKS)
    marker = ""
    if launched_height is not None:
        hx, hy = x(min(launched_height, xmax)), y(issued(launched_height))
        marker = f'<circle cx="{hx:.1f}" cy="{hy:.1f}" r="6" class="here"/>'
    total = TOTAL_SUPPLY // COIN
    return (f'<svg class="chart" viewBox="0 0 {W} {H}" role="img" aria-labelledby="chart-t chart-d">'
            f'<title id="chart-t">RUPX issued by block height</title>'
            f'<desc id="chart-d">A straight line from 0 at launch to {total:,} RUPX at block '
            f'{MINT_BLOCKS:,}, about two years, then flat forever.</desc>'
            + "".join(grid)
            + f'<polygon points="{area}" class="area"/>'
            + f'<polyline points="{line}" class="line"/>'
            + f'<line x1="{xm:.1f}" x2="{xm:.1f}" y1="{T}" y2="{H - B}" class="end"/>'
            + f'<text x="{xm + 8:.1f}" y="{T + 34}" class="note">block {MINT_BLOCKS:,}:</text>'
            + f'<text x="{xm + 8:.1f}" y="{T + 52}" class="note">no new coins, ever</text>'
            + "".join(labels) + marker + "</svg>")


def ring(done, total, size=132):
    """A progress ring for the launch checklist."""
    r, c = 52, 2 * math.pi * 52
    frac = done / total if total else 0
    return (f'<svg class="ring" width="{size}" height="{size}" viewBox="0 0 120 120" aria-hidden="true">'
            f'<circle cx="60" cy="60" r="{r}" class="track"/>'
            f'<circle cx="60" cy="60" r="{r}" class="fill" stroke-dasharray="{c * frac:.1f} {c:.1f}" '
            f'transform="rotate(-90 60 60)"/></svg>')
