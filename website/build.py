#!/usr/bin/env python3
"""Build the Rupaya website into dist/.

    python3 build.py                 # build with the flags in site.json
    python3 build.py --all-features  # turn every feature on (to preview empty states)
    python3 build.py --no-features   # turn every optional feature off
    python3 build.py --out DIR       # write somewhere else

Python 3.9+ standard library only. Output is deterministic for a given commit, so two mirrors
can compare their copies by hash.
"""
import argparse
import datetime as dt
import json
import os
import posixpath
import re
import shutil
import subprocess
import sys
from html import escape as e
from pathlib import Path

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))

from rupsite import art, facts, layout, md, pages  # noqa: E402

FEATURES = ["releases", "mirrors", "testnet", "security", "wallets", "library", "explorer", "translations",
            "faq", "brand"]
FEATURE_PAGES = {"testnet": ["testnet.html"], "releases": ["download.html"], "security": ["security.html"],
                 "wallets": ["wallets.html"], "mirrors": ["mirrors.html"], "explorer": ["explorer.html"],
                 "translations": ["translate.html"], "library": ["learn.html"], "faq": ["faq.html"],
                 "brand": ["brand.html"]}
I18N_KEYS = {"tagline", "lede", "checklist_title", "steps_left", "tasks_done", "read_more", "english", "gates"}


class BuildError(Exception):
    pass


def git(repo, *args):
    try:
        return subprocess.run(["git", "-C", str(repo), *args], capture_output=True, text=True,
                              check=True).stdout.strip()
    except (OSError, subprocess.CalledProcessError):
        return ""


def load_json(path):
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except FileNotFoundError:
        raise BuildError(f"missing data file: {path}")
    except json.JSONDecodeError as err:
        raise BuildError(f"{path}: not valid JSON: {err}")


def need(obj, keys, where):
    missing = [k for k in keys if k not in obj]
    if missing:
        raise BuildError(f"{where}: missing {', '.join(missing)}")


def validate(data, task_ids):
    """Check the shape of every data file, so a bad edit fails the build, not the page."""
    for r in data["releases"]["releases"]:
        need(r, ["version", "date", "files", "signers"], "data/releases.json")
        if len(r["signers"]) < 2:
            raise BuildError(f"release {r['version']}: needs at least two signers")
        for f in r["files"]:
            need(f, ["name", "size", "sha256"], f"release {r['version']}")
            if not re.fullmatch(r"[0-9a-f]{64}", f["sha256"]):
                raise BuildError(f"release {r['version']}: bad sha256 for {f['name']}")
    for m in data["mirrors"]["mirrors"]:
        need(m, ["kind", "address", "operator", "added"], "data/mirrors.json")
        if m["kind"] not in ("onion", "ipfs", "torrent", "https"):
            raise BuildError(f"data/mirrors.json: unknown kind {m['kind']!r}")
    snap = data["testnet"].get("snapshot")
    if snap:
        need(snap, ["height", "peers", "tip", "time", "source"], "data/testnet.json snapshot")
    snap = data["explorer"].get("snapshot")
    if snap:
        need(snap, ["network", "time", "source", "blocks"], "data/explorer.json snapshot")
    s = data["security"]
    need(s, ["audit", "fuzzing", "attestations"], "data/security.json")
    need(s["fuzzing"], ["goal", "runs", "source"], "data/security.json fuzzing")
    for a in s["attestations"]:
        need(a, ["builder", "version", "sha256sums", "match"], "data/security.json attestation")
    launch = data["launch"]
    for g in launch["gates"]:
        need(g, ["id", "title", "why"], "data/launch.json gate")
        if g["id"] not in task_ids:
            raise BuildError(f"data/launch.json: gate {g['id']} is not in tasks.md")
    for st in launch["stages"]:
        if st["until"] is not None and st["until"] not in task_ids:
            raise BuildError(f"data/launch.json: stage until {st['until']} is not in tasks.md")


def parse_post(path):
    text = path.read_text(encoding="utf-8")
    m = re.match(r"^---\n(.*?)\n---\n(.*)$", text, re.S)
    if not m:
        raise BuildError(f"{path}: needs a front matter block between --- lines")
    meta = {}
    for line in m.group(1).splitlines():
        if ":" in line:
            k, v = line.split(":", 1)
            meta[k.strip()] = v.strip()
    need(meta, ["title", "date", "summary"], str(path))
    try:
        date = dt.date.fromisoformat(meta["date"])
    except ValueError:
        raise BuildError(f"{path}: date must be YYYY-MM-DD")
    slug = path.stem
    if not re.fullmatch(r"[a-z0-9-]+", slug):
        raise BuildError(f"{path}: file name must be lowercase letters, digits and hyphens")
    return {"slug": slug, "title": meta["title"], "summary": meta["summary"], "date": meta["date"],
            "date_long": f"{date.day} {date:%B %Y}", "draft": meta.get("draft") == "true",
            "body": m.group(2)}


def parse_seeds(text):
    return [ln.strip() for ln in text.splitlines() if ln.strip() and not ln.lstrip().startswith("#")]


def make_link_for(library, planned):
    """Rewrite Markdown links: repo files in the library point to their page; links to pages
    this build does not make (a feature is off, a file is not on the site) become plain text."""
    by_src = {d["src"]: d["slug"] for d in library if f"library/{d['slug']}.html" in planned}

    def link_for(page, src_path=None):
        base = posixpath.dirname(src_path) if src_path else ""

        def link(url):
            if re.match(r"^(https?:|mailto:)", url) or url.startswith("#"):
                return url
            target, _, frag = url.partition("#")
            if not target:
                return url
            path = posixpath.normpath(posixpath.join(base, target))
            if path in by_src:
                return page.rel(f"library/{by_src[path]}.html") + (f"#{frag}" if frag else "")
            if src_path is None and path in planned:
                return page.rel(path) + (f"#{frag}" if frag else "")  # a site page, from a post
            return None
        return link
    return link_for


def load_languages(paths, gate_ids):
    """Published translations, checked for every key and every launch gate."""
    langs = []
    for path in paths:
        lang = load_json(path)
        need(lang, ["code", "name", "status", "strings", "reviewed_by"], str(path))
        if lang["status"] != "published":
            continue
        if not re.fullmatch(r"[a-z]{2,3}(-[a-z0-9]+)?", lang["code"]):
            raise BuildError(f"{path}: bad language code {lang['code']!r}")
        missing = I18N_KEYS - set(lang["strings"])
        missing |= {f"gates.{g}" for g in gate_ids if g not in lang["strings"].get("gates", {})}
        if missing:
            raise BuildError(f"{path}: missing strings {sorted(missing)}")
        if not lang["reviewed_by"]:
            raise BuildError(f"{path}: a published translation needs a named reviewer")
        langs.append(lang)
    return langs


def build(out, flags=None, repo=None, drafts=False, languages=None):
    site = load_json(HERE / "site.json")
    repo = (HERE / site.get("repo", "..")).resolve() if repo is None else Path(repo)
    if flags is not None:
        site["features"] = {k: flags(k, v) for k, v in site["features"].items()}
    unknown = set(site["features"]) - set(FEATURES)
    if unknown:
        raise BuildError(f"site.json: unknown features {sorted(unknown)}")

    tasks_path = repo / "specs/001-rupx-protocol-v1/tasks.md"
    phases = facts.parse_tasks(tasks_path.read_text(encoding="utf-8"))
    for ph in phases:
        ph["short"] = re.sub(r"^User Story \d+ - |\s*\(Priority: P\d\)|\s*—\s*complete$", "", ph["title"]).strip()
    tracker = facts.tracker(phases)
    by_id = {t["id"]: t for ph in phases for t in ph["tasks"]}

    data = {n: load_json(HERE / "data" / f"{n}.json") for n in
            ["launch", "network", "releases", "mirrors", "testnet", "security", "wallets", "explorer", "translations",
             "notice"]}
    validate(data, by_id)

    gates = [dict(g, task=by_id[g["id"]]) for g in data["launch"]["gates"]]
    # An open task with no plain-language entry in launch.json still shows and counts, under its tasks.md text.
    named = {g["id"] for g in gates}
    gates += [{"id": t["id"], "title": t["text"], "why": "Open in tasks.md.", "task": t}
              for ph in phases for t in ph["tasks"] if not t["done"] and t["id"] not in named]
    fz = data["security"]["fuzzing"]
    met = sum(r["inputs"] >= fz["goal"] and r["crashes"] == 0 for r in fz["runs"])
    crashes = sum(r["crashes"] for r in fz["runs"])
    for g in gates:
        if g["id"] == "T126" and not g["task"]["done"]:
            g["progress"] = f"So far: {met} of {len(fz['runs'])} parsers done, {crashes} crash{'' if crashes == 1 else 'es'}."
    stage = next(s for s in data["launch"]["stages"] if s["until"] is None or not by_id[s["until"]]["done"])

    posts = sorted((parse_post(p) for p in (HERE / "content/updates").glob("*.md")),
                   key=lambda p: (p["date"], p["slug"]), reverse=True)
    posts = [p for p in posts if drafts or not p["draft"]]

    library = []
    for d in site["library"]:
        src = repo / d["src"]
        if not src.exists():
            raise BuildError(f"site.json library: {d['src']} not found in the repo")
        library.append(dict(d, text=src.read_text(encoding="utf-8"),
                            dirty=bool(git(repo, "status", "--porcelain", "--", d["src"]))))

    f = site["features"]
    langs = []
    if f.get("translations"):
        paths = sorted((HERE / "i18n").glob("*.json")) if languages is None else languages
        langs = load_languages(paths, [g["id"] for g in data["launch"]["gates"]])
    notice = data["notice"].get("notice")
    planned = {"index.html", "updates/index.html", "roadmap.html", "supply.html", "404.html"}
    planned |= {f"updates/{p['slug']}.html" for p in posts}
    for key, paths in FEATURE_PAGES.items():
        if f.get(key):
            planned.update(paths)
    if f.get("library"):
        planned |= {f"library/{d['slug']}.html" for d in library}
    planned |= {f"{lang['code']}/index.html" for lang in langs}

    commit = git(repo, "rev-parse", "--short", "HEAD") or "unknown"
    # Only files the site reads count; unrelated work in the repo does not mark the build dirty.
    read = [os.path.relpath(HERE, repo), "SPEC.md", "specs/001-rupx-protocol-v1/tasks.md", "contrib/seeds",
            "docs/testnet.md"] + [d["src"] for d in site["library"]]
    tree_dirty = bool(git(repo, "status", "--porcelain", "--untracked-files=no", "--", *read))
    epoch = os.environ.get("SOURCE_DATE_EPOCH") or git(repo, "log", "-1", "--format=%ct") or "0"
    built = dt.datetime.fromtimestamp(int(epoch), dt.timezone.utc).strftime("%Y-%m-%d")
    tasks_ct = git(repo, "log", "-1", "--format=%cs", "--", "specs/001-rupx-protocol-v1/tasks.md") or built
    dirty = bool(git(repo, "status", "--porcelain", "--", "specs/001-rupx-protocol-v1/tasks.md"))

    ctx = {
        "site": site, "tracker": tracker, "gates": gates, "stage": stage, "posts": posts,
        "data": data, "commit": commit, "built": built, "dirty": tree_dirty,
        "tasks_date": tasks_ct + (" (plus uncommitted edits)" if dirty else ""),
        "task": lambda tid: by_id[tid],
        "seeds": {n: parse_seeds((repo / f"contrib/seeds/{n}.txt").read_text(encoding="utf-8"))
                  for n in ("testnet", "mainnet")},
        "library": library, "link_for": make_link_for(library, planned), "planned": planned,
        "faq": (HERE / "content/faq.md").read_text(encoding="utf-8"),
        "notice": notice if notice and (not notice.get("until") or notice["until"] >= built) else None,
    }

    out_pages = pages.home(ctx) + pages.updates(ctx) + pages.roadmap(ctx) + pages.supply(ctx) + pages.not_found(ctx)
    optional = [("testnet", pages.testnet), ("releases", pages.download), ("security", pages.security),
                ("wallets", pages.wallets), ("mirrors", pages.mirrors), ("explorer", pages.explorer),
                ("translations", pages.translate), ("library", pages.learn), ("faq", pages.faq),
                ("brand", pages.brand)]
    for key, fn in optional:
        if f.get(key):
            out_pages += fn(ctx)
    if f.get("library"):
        for d in library:
            out_pages += pages.library_doc(ctx, d)
    for lang in langs:
        out_pages += pages.home_translated(ctx, lang)

    seo = site.get("seo", {})
    for pg in out_pages:
        pg.seo_title = seo.get(pg.path, {}).get("title")
        pg.desc = seo.get(pg.path, {}).get("desc") or pg.desc
        parent = {"updates": ("updates/index.html", "Updates"), "library": ("learn.html", "Learn")}.get(pg.path.partition("/")[0])
        if parent and pg.path != parent[0]:
            crumbs = [(site["name"], "index.html"), (parent[1], parent[0]), (pg.title, pg.path)]
            pg.jsonld.append({"@context": "https://schema.org", "@type": "BreadcrumbList", "itemListElement": [
                {"@type": "ListItem", "position": i, "name": n, "item": layout.url(site, path)}
                for i, (n, path) in enumerate(crumbs, 1)]})

    made = {pg.path for pg in out_pages}
    if made != planned:
        raise BuildError(f"page plan out of step: {sorted(made ^ planned)}")

    out = Path(out)
    if out.exists() and any(out.iterdir()):
        # Only ever delete a folder this script made, never a folder passed by mistake.
        if not (out / ".rupaya-site").exists():
            raise BuildError(f"{out} is not empty and was not made by build.py; refusing to replace it")
        shutil.rmtree(out)
    out.mkdir(parents=True, exist_ok=True)
    (out / ".rupaya-site").write_text("made by website/build.py; safe to delete\n", encoding="utf-8")
    for pg in out_pages:
        dest = out / pg.path
        dest.parent.mkdir(parents=True, exist_ok=True)
        dest.write_text(layout.render(pg, site, ctx), encoding="utf-8")
    for name in ("style.css", "site.js", "share.png"):
        shutil.copyfile(HERE / "static" / name, out / name)
    shutil.copytree(HERE / "static" / "fonts", out / "fonts")
    (out / "tile.svg").write_text(art.tile_svg(), encoding="utf-8")
    (out / "favicon.svg").write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 64 64"><rect width="64" height="64" rx="14" fill="#231861"/>'
        + art.mark(44).replace('<svg class="mark"', '<svg x="10" y="12"', 1).replace("currentColor", "#FFFFFF") + "</svg>\n", encoding="utf-8")
    if f.get("brand"):
        for path, svg in pages.brand_files():
            (out / path).parent.mkdir(exist_ok=True)
            (out / path).write_text(svg, encoding="utf-8")
    (out / "feed.xml").write_text(feed(site, posts, built), encoding="utf-8")
    (out / "sitemap.xml").write_text(sitemap(site, out_pages, posts), encoding="utf-8")
    (out / "robots.txt").write_text(
        f"# Every crawler is welcome, search and AI alike.\nUser-agent: *\nAllow: /\n\n"
        f"Sitemap: {layout.url(site, 'sitemap.xml')}\n", encoding="utf-8")
    (out / "llms.txt").write_text(llms_txt(site, out_pages, ctx), encoding="utf-8")
    (out / "status.json").write_text(pages.as_json({
        "commit": commit, "dirty": tree_dirty, "built": built, "stage": stage["label"],
        "tasks": {"done": tracker["done"], "total": tracker["total"]},
        "open": [t["id"] for t in tracker["open_tasks"]],
        "supply_paisa": facts.TOTAL_SUPPLY, "features": f,
    }) + "\n", encoding="utf-8")
    return {"pages": len(out_pages), "posts": len(posts), "tracker": tracker, "out": out}


def feed(site, posts, built):
    base = site["base_url"].rstrip("/") + "/"
    entries = []
    for p in posts:
        url = layout.url(site, f"updates/{p['slug']}.html")
        uid = f"{base}updates/{p['slug']}.html"  # an Atom id never changes, or readers show the post again
        entries.append(
            f"<entry><title>{e(p['title'])}</title><link href=\"{e(url)}\"/><id>{e(uid)}</id>"
            f"<updated>{p['date']}T00:00:00Z</updated><summary>{e(p['summary'])}</summary></entry>")
    updated = posts[0]["date"] if posts else built
    return ('<?xml version="1.0" encoding="utf-8"?>\n<feed xmlns="http://www.w3.org/2005/Atom">'
            f"<title>{e(site['name'])} updates</title><link href=\"{e(base)}\"/>"
            f"<link rel=\"self\" href=\"{e(base)}feed.xml\"/><id>{e(base)}</id>"
            f"<updated>{updated}T00:00:00Z</updated><author><name>{e(site['name'])} developers</name></author>"
            + "".join(entries) + "</feed>\n")


def sitemap(site, out_pages, posts):
    dates = {f"updates/{p['slug']}.html": p["date"] for p in posts}
    rows = "".join(
        f"<url><loc>{e(layout.url(site, pg.path))}</loc>"
        + (f"<lastmod>{dates[pg.path]}</lastmod>" if pg.path in dates else "") + "</url>\n"
        for pg in sorted(out_pages, key=lambda pg: (pg.path != "index.html", pg.path)) if not pg.noindex)
    return ('<?xml version="1.0" encoding="utf-8"?>\n'
            '<urlset xmlns="http://www.sitemaps.org/schemas/sitemap/0.9">\n' + rows + "</urlset>\n")


def llms_txt(site, out_pages, ctx):
    """The site in brief for language models (llmstxt.org): the facts to quote and where each is shown."""
    t = ctx["tracker"]
    reward = facts.fmt_rupx(facts.SUBSIDY)
    lines = [
        f"# {site['name']} ({site['ticker']})", "", f"> {site['description']}", "",
        "Facts, read from the project's own files at build time:", "",
        f"- Status: {ctx['stage']['label']}. Mainnet has not launched and no {site['ticker']} exist yet. "
        f"Launch checklist: {t['done']} of {t['total']} tasks done.",
        f"- Supply: exactly {facts.fmt_rupx(facts.TOTAL_SUPPLY, 0)} {site['ticker']}, mined over blocks 1 to "
        f"{facts.MINT_BLOCKS:,} (about two years at one block every {facts.BLOCK_SECONDS // 60} minutes), then no new coins ever.",
        f"- Every block in that window pays the same reward: {reward} {site['ticker']}. There is no pre-mine, no sale "
        "and no founder allocation.",
        "- No admin keys, pause, freeze, blacklist, reversal or checkpoints. Nobody controls it.",
        "- Its rules leave out interest (riba), gambling (maysir) and hidden terms (gharar). There is no Shariah board; "
        "the reasoning is published for anyone to judge.",
        "- This site never shows a price or an exchange. Anyone selling RUPX before mainnet is not dealing in Rupaya.",
        "- Not related to the 2018 Rupaya chain: new code, new chain, no balances carried over.",
        f"- Source code: {site['source']} (MIT licence).", "",
        "## Pages", "",
    ]
    skip = {"404.html"}
    for pg in sorted(out_pages, key=lambda pg: (pg.path != "index.html", pg.path)):
        if pg.path in skip or pg.noindex or pg.path.startswith("library/"):
            continue
        lines.append(f"- [{pg.title}]({layout.url(site, pg.path)}): {pg.desc or site['description']}")
    if any(pg.path.startswith("library/") for pg in out_pages):
        lines += ["", "## The rules in full", ""]
        lines += [f"- [{d['title']}]({layout.url(site, 'library/' + d['slug'] + '.html')}): {d['blurb']}"
                  for d in ctx["library"] if f"library/{d['slug']}.html" in ctx["planned"]]
    if site.get("contact"):
        lines += ["", "## Contact", "", f"- {site['contact']}"]
    return "\n".join(lines) + "\n"


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--out", default=str(HERE / "dist"))
    ap.add_argument("--repo", help="the Rupaya repo (default: site.json 'repo', relative to this folder)")
    ap.add_argument("--drafts", action="store_true", help="include posts marked draft: true")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--all-features", action="store_true")
    g.add_argument("--no-features", action="store_true")
    a = ap.parse_args(argv)
    flags = (lambda k, v: True) if a.all_features else (lambda k, v: False) if a.no_features else None
    try:
        r = build(a.out, flags=flags, repo=a.repo, drafts=a.drafts)
    except (BuildError, OSError, ValueError, TypeError, KeyError) as err:
        print(f"build failed: {type(err).__name__}: {err}", file=sys.stderr)
        return 1
    t = r["tracker"]
    print(f"built {r['pages']} pages, {r['posts']} updates into {r['out']} "
          f"(tasks {t['done']}/{t['total']} done)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
