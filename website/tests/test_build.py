import json
import re
import shutil
import subprocess
import sys
import tempfile
import unittest
import xml.dom.minidom
from html.parser import HTMLParser
from pathlib import Path
from urllib.parse import unquote, urlsplit

HERE = Path(__file__).resolve().parent
SITE = HERE.parent
sys.path.insert(0, str(SITE))
import build  # noqa: E402
from rupsite import facts  # noqa: E402


class Refs(HTMLParser):
    def __init__(self):
        super().__init__()
        self.refs, self.ids, self.scripts_inline = [], set(), 0

    def handle_starttag(self, tag, attrs):
        a = dict(attrs)
        if "id" in a:
            self.ids.add(a["id"])
        for k in ("href", "src"):
            if a.get(k) is not None:
                self.refs.append((tag, k, a[k], a.get("rel")))


def scan(out):
    pages = {}
    for f in out.rglob("*.html"):
        p = Refs()
        p.feed(f.read_text(encoding="utf-8"))
        pages[f] = p
    return pages


def check_links(out):
    """Return (broken internal links, external resource loads)."""
    pages, broken, external = scan(out), [], []
    for f, p in pages.items():
        for tag, attr, url, rel in p.refs:
            parts = urlsplit(url)
            if parts.scheme in ("http", "https") or url.startswith("//"):
                # Clicking out is fine, and so is naming the canonical URL; loading anything from another host is not.
                if tag != "a" and rel != "canonical":
                    external.append((f.relative_to(out), url))
                continue
            if parts.scheme in ("mailto",):
                continue
            if f.name == "404.html":
                continue  # shortcut: a 404 is served at any path, so its relative links are best-effort
            target = (f.parent / unquote(parts.path)).resolve() if parts.path else f
            if not target.exists():
                broken.append((f.relative_to(out), url))
                continue
            if parts.fragment and target.suffix == ".html":
                tp = pages.get(target)
                if tp is not None and parts.fragment not in tp.ids:
                    broken.append((f.relative_to(out), url))
    return broken, external


def pretty(base, p):
    """The address the host serves a dist/ file at: no `.html`, no `index.html`."""
    return base + re.sub(r"(^|/)index\.html$", r"\1", p).removesuffix(".html")


class Build(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = Path(tempfile.mkdtemp(prefix="rupx-site-"))
        cls.outs = {}
        for name, flags in (("default", None), ("all", lambda k, v: True), ("none", lambda k, v: False)):
            out = cls.tmp / name
            build.build(out, flags=flags)
            cls.outs[name] = out

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp)

    def test_no_broken_links_no_external_loads(self):
        for name, out in self.outs.items():
            broken, external = check_links(out)
            self.assertEqual(broken, [], f"{name}: broken internal links")
            self.assertEqual(external, [], f"{name}: resources loaded from other hosts")

    def test_no_external_hosts_in_css_or_js(self):
        out = self.outs["default"]
        for f in ("style.css", "site.js"):
            text = (out / f).read_text()
            self.assertIsNone(re.search(r"https?://|@import|//[a-z0-9.-]+\.[a-z]{2,}/", text), f)

    def test_each_feature_alone_has_no_broken_links(self):
        for key in build.FEATURES:
            out = self.tmp / f"only-{key}"
            build.build(out, flags=lambda k, v, key=key: k == key)
            broken, external = check_links(out)
            self.assertEqual((broken, external), ([], []), key)

    def test_feed_parses(self):
        doc = xml.dom.minidom.parse(str(self.outs["default"] / "feed.xml"))
        entries = doc.getElementsByTagName("entry")
        self.assertGreaterEqual(len(entries), 1)
        for en in entries:
            link = en.getElementsByTagName("link")[0].getAttribute("href")
            self.assertTrue(link.startswith("https://"), link)

    def test_search_metadata(self):
        out, base = self.outs["default"], "https://rupaya.io/"
        locs = [n.firstChild.data for n in xml.dom.minidom.parse(str(out / "sitemap.xml")).getElementsByTagName("loc")]
        pages = sorted(f.relative_to(out).as_posix() for f in out.rglob("*.html"))
        self.assertEqual(sorted(locs), sorted(pretty(base, p) for p in pages if p != "404.html"))
        self.assertIn(f"Sitemap: {base}sitemap.xml", (out / "robots.txt").read_text())
        for p in pages:
            html = (out / p).read_text()
            canon = re.findall(r'<link rel="canonical" href="([^"]+)">', html)
            self.assertEqual(canon, [] if p == "404.html" else [pretty(base, p)], p)
            for blob in re.findall(r'<script type="application/ld\+json">(.*?)</script>', html, re.S):
                self.assertEqual(json.loads(blob)["@context"], "https://schema.org", p)
        self.assertIn('content="noindex"', (out / "404.html").read_text())
        titles, descs = {}, {}
        for p in pages:
            html = (out / p).read_text()
            titles[p] = re.search(r"<title>(.*?)</title>", html).group(1)
            descs[p] = re.search(r'name="description" content="(.*?)"', html).group(1)
            self.assertLessEqual(len(titles[p]), 65, p)
            self.assertLessEqual(len(descs[p]), 170, p)
            hs = [int(h) for h in re.findall(r"<h([1-6])", html)]
            self.assertNotIn(4, hs[-3:] if p != "explorer.html" else [], f"{p}: footer headings skip a level")
        self.assertEqual(len(set(titles.values())), len(titles), "duplicate titles")
        self.assertEqual(len(set(descs.values())), len(descs), "duplicate descriptions")
        self.assertIn('"@type":"BreadcrumbList"', (out / "library/spec.html").read_text())
        self.assertEqual((out / "share.png").read_bytes()[16:24], (1200).to_bytes(4, "big") + (630).to_bytes(4, "big"))
        self.assertIn(f'<meta property="og:image" content="{base}share.png">', (out / "index.html").read_text())
        faq = json.loads(re.search(r'ld\+json">(.*?)</script>', (out / "faq.html").read_text()).group(1))
        qs = faq["mainEntity"]
        self.assertEqual(len(qs), (SITE / "content/faq.md").read_text().count("\n## ") + 1)
        self.assertTrue(all(q["name"].endswith("?") and "](" not in q["acceptedAnswer"]["text"] for q in qs))
        llms = (out / "llms.txt").read_text()
        self.assertIn("100,000,000 RUPX", llms)
        self.assertIn(facts.fmt_rupx(facts.SUBSIDY), llms)
        for link in re.findall(r"\]\((https://[^)]+)\)", llms):
            rel = link[len(base):]
            rel = rel + "index.html" if rel == "" or rel.endswith("/") else rel if "." in rel.rsplit("/", 1)[-1] else rel + ".html"
            self.assertTrue((out / rel).exists(), link)

    def test_feature_flags_add_and_remove_pages(self):
        optional = ["testnet.html", "download.html", "security.html", "wallets.html", "mirrors.html",
                    "explorer.html", "translate.html", "learn.html", "library/spec.html", "faq.html", "brand.html",
                    "brand/rupaya-mark.svg"]
        for page in optional:
            self.assertTrue((self.outs["all"] / page).exists(), page)
            self.assertFalse((self.outs["none"] / page).exists(), page)
        for page in ("index.html", "roadmap.html", "supply.html", "updates/index.html", "feed.xml"):
            self.assertTrue((self.outs["none"] / page).exists(), page)

    def test_empty_states_are_honest(self):
        out = self.outs["all"]
        for page, words in (("download.html", "No release yet"), ("mirrors.html", "No mirrors listed yet"),
                            ("security.html", "Not started")):
            self.assertIn(words, (out / page).read_text(), page)

    def test_tracker_on_home_matches_tasks_md(self):
        t = facts.tracker(facts.parse_tasks((build.HERE / ".." / "specs/001-rupx-protocol-v1/tasks.md").read_text()))
        home = (self.outs["default"] / "index.html").read_text()
        self.assertIn(f"{t['done']} of {t['total']} tasks done", home)
        for task in t["open_tasks"]:
            self.assertIn(f">{task['id']}</a>", home, task["id"])
        status = json.loads((self.outs["default"] / "status.json").read_text())
        self.assertEqual(status["open"], [x["id"] for x in t["open_tasks"]])

    def test_supply_page_numbers(self):
        s = (self.outs["default"] / "supply.html").read_text()
        for words in ("100,000,000", "190.25875190", "525,600", "0.00136000", "10,000,000,000,000,000 paisa"):
            self.assertIn(words, s)

    def test_network_params_still_match_testnet_guide(self):
        guide = (build.HERE / ".." / "docs/testnet.md").read_text()
        net = json.loads((SITE / "data/network.json").read_text())
        for k, v in net["params"].items():
            for side in ("testnet", "mainnet"):
                for token in re.findall(r"`([^`]+)`|(\d[\d,.]*)", v[side]):
                    token = token[0] or token[1]
                    self.assertIn(token.rstrip("…"), guide.replace("…", ""), f"{k} {side}: {token}")

    def test_pages_work_without_javascript(self):
        # Every fact a page states is in its HTML; scripts are deferred extras.
        for f in self.outs["default"].rglob("*.html"):
            html = f.read_text()
            self.assertNotRegex(html, r"<script(?![^>]*\bdefer\b)[^>]*\bsrc=", f.name)
        s = (self.outs["default"] / "supply.html").read_text()
        self.assertIn("49,999,999.99932000 RUPX", s)  # calculator's default answer is prerendered

    def test_refuses_to_replace_a_folder_it_did_not_make(self):
        d = self.tmp / "precious"
        d.mkdir()
        (d / "keep.txt").write_text("mine")
        with self.assertRaises(build.BuildError):
            build.build(d)
        self.assertTrue((d / "keep.txt").exists())

    def test_bad_data_fails_the_build(self):
        bad = {"releases": [{"version": "1.0", "date": "2027-01-01", "signers": ["a", "b"],
                             "files": [{"name": "x", "size": 1, "sha256": "not-a-hash"}]}]}
        data = {n: json.loads((SITE / "data" / f"{n}.json").read_text()) for n in
                ["launch", "network", "releases", "mirrors", "testnet", "security", "wallets", "explorer", "translations"]}
        ids = {"T126", "T130", "T131", "T132", "T133", "T134"}
        build.validate(data, ids)  # the shipped data is valid
        with self.assertRaises(build.BuildError):
            build.validate(dict(data, releases=bad), ids)
        with self.assertRaises(build.BuildError):
            build.validate(data, ids - {"T133"})  # a gate that is not in tasks.md
        one_signer = {"releases": [{"version": "1.0", "date": "2027-01-01", "signers": ["a"],
                                    "files": [{"name": "x", "size": 1, "sha256": "0" * 64}]}]}
        with self.assertRaisesRegex(build.BuildError, "two signers"):
            build.validate(dict(data, releases=one_signer), ids)
        bad_mirror = {"mirrors": [{"kind": "ftp", "address": "x", "operator": "y", "added": "2027-01-01"}]}
        with self.assertRaises(build.BuildError):
            build.validate(dict(data, mirrors=bad_mirror), ids)

    def test_open_task_without_a_gate_entry_still_counts(self):
        repo = self.tmp / "repo"
        tasks = repo / "specs/001-rupx-protocol-v1/tasks.md"
        tasks.parent.mkdir(parents=True)
        tasks.write_text((build.HERE.parent / "specs/001-rupx-protocol-v1/tasks.md").read_text() + "- [ ] T139 A brand new open task\n")
        shutil.copytree(build.HERE.parent / "contrib/seeds", repo / "contrib/seeds")
        for src in [d["src"] for d in json.loads((SITE / "site.json").read_text())["library"]] + ["docs/testnet.md"]:
            (repo / src).parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(build.HERE.parent / src, repo / src)
        out = self.tmp / "extra-task"
        build.build(out, flags=lambda k, v: False, repo=repo)
        home = (out / "index.html").read_text()
        self.assertIn("A brand new open task", home)
        self.assertIn("<b>7</b> steps left", home)
        self.assertIn("132 of 139 tasks done. The last 7", home)

    def test_translation_renders_right_to_left(self):
        out = self.tmp / "i18n"
        build.build(out, flags=lambda k, v: True, languages=[HERE / "fixtures/i18n_rtl.json"])
        page = (out / "xx/index.html").read_text()
        self.assertIn('<html lang="xx" dir="rtl">', page)
        for word in ("TAGLINE-RTL", "CHECKLIST-RTL", "G133"):
            self.assertIn(word, page)
        self.assertEqual(check_links(out), ([], []))

    def test_translation_missing_a_gate_fails(self):
        bad = json.loads((HERE / "fixtures/i18n_rtl.json").read_text())
        del bad["strings"]["gates"]["T133"]
        path = self.tmp / "bad.json"
        path.write_text(json.dumps(bad))
        with self.assertRaisesRegex(build.BuildError, "gates.T133"):
            build.load_languages([path], ["T133"])

    def test_notice_shows_and_expires(self):
        orig = (SITE / "data/notice.json").read_text()
        try:
            for until, shown in (("2999-01-01", True), ("2000-01-01", False), (None, True)):
                (SITE / "data/notice.json").write_text(json.dumps({"notice": {"text": "Testnet starts [soon](roadmap.html).", "until": until}}))
                out = self.tmp / "notice"
                build.build(out)
                home = (out / "index.html").read_text()
                self.assertEqual('class="notice"' in home, shown, until)
                if shown:
                    self.assertIn('<a href="roadmap.html">soon</a>', home)
        finally:
            (SITE / "data/notice.json").write_text(orig)

    @unittest.skipIf(shutil.which("node") is None, "node not installed")
    def test_calculator_js_matches_python(self):
        js = (SITE / "static/site.js").read_text()
        body = js[js.index("var group"):js.index("var run")]
        heights = [0, 1, 2, 262_800, 525_599, 525_600, 525_601, 10**9]
        prog = (f"var M={facts.MINT_BLOCKS}n,S={facts.SUBSIDY}n,F={facts.FINAL_BONUS}n,C={facts.COIN}n;"
                + body + f"console.log(JSON.stringify([{','.join(f'{h}n' for h in heights)}].map(h=>fmt(issued(h)))))")
        got = json.loads(subprocess.run(["node", "-e", prog], capture_output=True, text=True, check=True).stdout)
        self.assertEqual(got, [facts.fmt_rupx(facts.issued(h)) for h in heights])


if __name__ == "__main__":
    unittest.main()
