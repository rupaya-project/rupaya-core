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


def mark(size=40, title="Rupaya"):
    s1, s2 = _octagram(50, 50, 44)
    return (f'<svg class="mark" width="{size}" height="{size}" viewBox="0 0 100 100" role="img" '
            f'aria-label="{title}"><g fill="none" stroke="currentColor" stroke-width="5" '
            f'stroke-linejoin="round"><polygon points="{s1}"/><polygon points="{s2}"/></g>'
            f'<circle cx="50" cy="50" r="17" fill="none" stroke="var(--accent)" stroke-width="5"/>'
            f'<circle cx="50" cy="50" r="5" fill="var(--accent)"/></svg>')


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
