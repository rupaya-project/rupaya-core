"""The page shell: head, header, status strip and footer. Every link is relative."""
import json
from html import escape as e

from . import art

THEME_BOOT = ("<script>try{var t=localStorage.getItem('rupx-theme');"
              "if(t==='paper'||t==='night')document.documentElement.setAttribute('data-theme',t)}"
              "catch(e){}</script>")


class Page:
    """One output file. `path` is relative to dist/, e.g. 'updates/index.html'."""

    def __init__(self, path, title, body, nav=None, desc="", lang="en", direction="ltr"):
        self.path, self.title, self.body, self.nav = path, title, body, nav
        self.desc, self.lang, self.direction = desc, lang, direction
        self.jsonld = []        # schema.org objects for search engines and answer engines
        self.og_type = "website"
        self.noindex = False
        self.seo_title = None   # the search title, from site.json "seo"; replaces "<title> · <site>"

    @property
    def depth(self):
        return self.path.count("/")

    def rel(self, target):
        """Relative URL from this page to `target` (a dist/ path, optional #fragment)."""
        return "../" * self.depth + target


def url(site, path):
    """Absolute URL of a dist/ path on the main domain. Only search metadata uses it: links stay relative.

    The host (Cloudflare Pages) answers `x.html` with a redirect to `x` and `d/index.html` with one to
    `d/`, so search engines are given the address that answers 200, not one that redirects."""
    if path == "index.html" or path.endswith("/index.html"):
        path = path[:-len("index.html")]
    elif path.endswith(".html"):
        path = path[:-len(".html")]
    return site["base_url"].rstrip("/") + "/" + path


def jsonld(obj):
    # `</` cannot end the script block early once escaped.
    return ('<script type="application/ld+json">'
            + json.dumps(obj, ensure_ascii=False, separators=(",", ":")).replace("</", "<\\/") + "</script>\n")


def nav_items(site):
    f = site["features"]
    items = [("updates/index.html", "Updates", "updates"), ("roadmap.html", "Roadmap", "roadmap"),
             ("supply.html", "Supply", "supply")]
    if f.get("testnet"):
        items.append(("testnet.html", "Testnet", "testnet"))
    if f.get("releases"):
        items.append(("download.html", "Download", "download"))
    if f.get("explorer"):
        items.append(("explorer.html", "Explorer", "explorer"))
    if f.get("library"):
        items.append(("learn.html", "Learn", "learn"))
    if f.get("faq"):
        items.append(("faq.html", "Questions", "faq"))
    return items


def footer_links(site):
    f = site["features"]
    cols = {
        "Project": [("updates/index.html", "Updates"), ("roadmap.html", "Roadmap"),
                    ("feed.xml", "Atom feed")],
        "Use it": [("supply.html", "Supply")],
        "Trust": [],
    }
    if f.get("testnet"):
        cols["Use it"].append(("testnet.html", "Testnet"))
    if f.get("wallets"):
        cols["Use it"].append(("wallets.html", "Wallets"))
    if f.get("releases"):
        cols["Use it"].append(("download.html", "Download"))
    if f.get("explorer"):
        cols["Use it"].append(("explorer.html", "Explorer"))
    if f.get("security"):
        cols["Trust"].append(("security.html", "Security"))
    if f.get("mirrors"):
        cols["Trust"].append(("mirrors.html", "Mirrors"))
    if f.get("library"):
        cols["Trust"] += [("learn.html", "Read the rules"), ("library/spec.html", "SPEC.md")]
    if f.get("translations"):
        cols["Project"].append(("translate.html", "Translations"))
    if f.get("brand"):
        cols["Project"].append(("brand.html", "Brand"))
    return cols


def render(page, site, ctx):
    t = ctx["tracker"]
    navs = "".join(
        f'<a href="{page.rel(p)}"{" aria-current=page" if key == page.nav else ""}>{e(label)}</a>'
        for p, label, key in nav_items(site))
    cols = "".join(
        f'<div><h2>{e(h)}</h2><ul>' + "".join(f'<li><a href="{page.rel(p)}">{e(x)}</a></li>' for p, x in links)
        + "</ul></div>" for h, links in footer_links(site).items() if links)
    full_title = page.seo_title or (f"{page.title} · {site['name']}" if page.title != site["name"]
                  else site.get("home_title") or f"{site['name']} ({site['ticker']})")
    desc = page.desc or site["description"]
    canonical = url(site, page.path)
    seo = ('<meta name="robots" content="noindex">\n' if page.noindex else
           f'<link rel="canonical" href="{e(canonical)}">\n<meta property="og:url" content="{e(canonical)}">\n')
    seo += "".join(jsonld(o) for o in page.jsonld)
    stage = ctx["stage"]
    # On phones the strip keeps only the part after " · " (the news); the rest is for wider screens.
    head_, sep, tail = stage["label"].rpartition(" · ")
    stage_html = f'<span class="stage-lead">{e(head_)} · </span>{e(tail)}' if sep else e(stage["label"])
    notice = ""
    if ctx.get("notice"):
        from . import md
        notice = f'<div class="notice"><div class="wrap">{md.inline(ctx["notice"]["text"], link=ctx["link_for"](page))}</div></div>\n'
    return f"""<!doctype html>
<html lang="{e(page.lang)}" dir="{e(page.direction)}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{e(full_title)}</title>
<meta name="description" content="{e(desc)}">
<meta name="referrer" content="no-referrer">
{seo}<meta property="og:title" content="{e(full_title)}">
<meta property="og:description" content="{e(desc)}">
<meta property="og:type" content="{e(page.og_type)}">
<meta property="og:site_name" content="{e(site['name'])}">
<meta property="og:image" content="{e(url(site, 'share.png'))}">
<meta property="og:image:width" content="1200">
<meta property="og:image:height" content="630">
<meta property="og:image:alt" content="Rupaya (RUPX): a fixed-supply cryptocurrency built on Islamic principles">
<meta name="twitter:card" content="summary_large_image">
<meta name="theme-color" content="#0F0B24">
<meta name="color-scheme" content="dark light">
<link rel="icon" href="{page.rel('favicon.svg')}" type="image/svg+xml">
<link rel="stylesheet" href="{page.rel('style.css')}">
<link rel="alternate" type="application/atom+xml" title="{e(site['name'])} updates" href="{page.rel('feed.xml')}">
{THEME_BOOT}
</head>
<body>
<a class="skip" href="#main">Skip to content</a>
<div class="strip"><div class="wrap">
<span class="stage"><span class="dot" aria-hidden="true"></span><b>{stage_html}</b></span>
<span{' class="dup"' if page.path == 'index.html' else ''}>Launch checklist: <b>{t['done']} of {t['total']}</b> tasks done</span>
<span class="more">Mainnet: <b>not launched</b>. No coins exist yet. <a href="{page.rel('roadmap.html#launch')}">What is left</a></span>
</div></div>
{notice}<header class="top"><div class="wrap">
<a class="brand" href="{page.rel('index.html')}">{art.mark(34)}<span>{e(site['name'])}</span><span class="tick">{e(site['ticker'])}</span></a>
<button class="menu" type="button" aria-expanded="false" aria-controls="nav-main"><svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" aria-hidden="true"><path class="bars" d="M4 7h16M4 12h16M4 17h16"/><path class="cross" d="M6 6l12 12M18 6L6 18"/></svg><span>Menu</span></button>
<button class="theme" type="button" aria-label="Switch theme"></button>
<nav class="main" id="nav-main" aria-label="Main">{navs}</nav>
</div></header>
<main id="main">
{page.body}
</main>
<footer class="site"><div class="wrap">
<div class="cols">
<div><p><b>{e(site['name'])}</b>: {e(site['tagline'])}</p>
<p>This site is a convenience, not a dependency. The network needs no website, domain or company. If this page is gone, Rupaya is not. Anyone may mirror it; trust files by their signatures, not by where you found them.</p></div>
{cols}
</div>
{f'<p class="fine">Contact: <a href="mailto:{e(site["contact"])}">{e(site["contact"])}</a></p>' if site.get("contact") else ""}
{f'<p class="fine">Source code: <a href="{e(site["source"])}">{e(site["source"].split("://", 1)[-1])}</a></p>' if site.get("source") else ""}
<p class="fine">Built from commit {e(ctx['commit'])}{' plus uncommitted changes' if ctx.get('dirty') else ''} on {e(ctx['built'])}. No cookies, no trackers, no third-party requests.</p>
</div></footer>
<script src="{page.rel('site.js')}" defer></script>
</body>
</html>
"""
