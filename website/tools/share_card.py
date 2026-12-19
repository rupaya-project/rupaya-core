#!/usr/bin/env python3
"""Draw the link-preview image (static/share.png, 1200 x 630) with headless Chrome.

    python3 tools/share_card.py [--chrome PATH] [--html-only]

The PNG is committed, so a site build needs neither Chrome nor this script. Run it again when
the mark, the colours or the headline change. It uses the site's own fonts and art, so the card
matches the pages. --html-only writes the card's HTML beside the PNG and stops, to preview it.
"""
import argparse
import shutil
import subprocess
import sys
import tempfile
from pathlib import Path

HERE = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(HERE))

from rupsite import art, facts  # noqa: E402

CHROMES = ["/Applications/Google Chrome.app/Contents/MacOS/Google Chrome", "google-chrome", "chromium", "chromium-browser"]


def card_html():
    supply = facts.fmt_rupx(facts.TOTAL_SUPPLY, 0)
    return f"""<!doctype html><html><head><meta charset="utf-8"><style>
@font-face {{ font-family: "Barlow"; src: url(fonts/barlow_regular.woff2); font-weight: 400; }}
@font-face {{ font-family: "Barlow Semi Condensed"; src: url(fonts/barlow_sc_semibold.woff2); font-weight: 600; }}
@font-face {{ font-family: "JetBrains Mono"; src: url(fonts/jetbrains_mono.woff2); }}
html, body {{ margin: 0; width: 1200px; height: 630px; overflow: hidden; }}
body {{ background: radial-gradient(circle at 88% 40%, #231861 0, #0F0B24 62%); color: #EFECFB;
  font-family: "Barlow", sans-serif; position: relative; }}
.star {{ position: absolute; right: -110px; top: -40px; width: 700px; color: #EFECFB; opacity: .55; }}
.star .hero-star {{ width: 100%; height: auto; }}
.star .ln2 {{ opacity: .4; }} .star .acc {{ stroke: #B9B0FF; }} .star .dot {{ fill: #B9B0FF; stroke: none; }}
.c {{ position: absolute; left: 84px; top: 76px; width: 720px; }}
.brand {{ display: flex; align-items: center; gap: 22px; color: #FFFFFF; }}
.brand b {{ font: 600 64px/1 "Barlow Semi Condensed"; letter-spacing: .06em; }}
.brand i {{ font: 400 24px/1 "JetBrains Mono"; font-style: normal; color: #B9B0FF; border: 2px solid #B9B0FF;
  border-radius: 8px; padding: 6px 10px; }}
h1 {{ font: 600 62px/1.06 "Barlow Semi Condensed"; margin: 64px 0 0; }}
h1 em {{ font-style: normal; color: #B9B0FF; }}
.f {{ position: absolute; left: 84px; bottom: 64px; font: 400 25px/1 "JetBrains Mono"; color: #A8A1CF; }}
.f b {{ color: #EFECFB; font-weight: 400; }}
</style></head><body>
<div class="star">{art.hero_star()}</div>
<div class="c">
<div class="brand">{art.mark(96)}<b>RUPAYA</b><i>RUPX</i></div>
<h1>A fixed-supply cryptocurrency built on <em>Islamic principles</em></h1>
</div>
<div class="f"><b>{supply} RUPX</b> · no rulers · no pre-mine · <b>rupaya.io</b></div>
</body></html>
"""


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--chrome", help="path to Chrome or Chromium")
    ap.add_argument("--html-only", action="store_true")
    a = ap.parse_args(argv)
    out = HERE / "static" / "share.png"
    with tempfile.TemporaryDirectory(prefix="rupx-card-") as tmp:
        tmp = Path(tmp)
        shutil.copytree(HERE / "static" / "fonts", tmp / "fonts")
        (tmp / "card.html").write_text(card_html(), encoding="utf-8")
        if a.html_only:
            shutil.copyfile(tmp / "card.html", out.with_suffix(".html"))
            return 0
        chrome = a.chrome or next((c for c in CHROMES if shutil.which(c) or Path(c).exists()), None)
        if not chrome:
            print("no Chrome or Chromium found; pass --chrome PATH", file=sys.stderr)
            return 1
        subprocess.run([chrome, "--headless=new", "--disable-gpu", "--hide-scrollbars", "--mute-audio",
                        "--force-device-scale-factor=1", "--window-size=1200,630",
                        f"--screenshot={tmp / 'card.png'}", "--virtual-time-budget=3000",
                        (tmp / "card.html").as_uri()], check=True, capture_output=True)
        shutil.copyfile(tmp / "card.png", out)
    print(f"wrote {out}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
