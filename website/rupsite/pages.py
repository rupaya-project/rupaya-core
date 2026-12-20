"""Every page of the site. Each function takes the build context and returns Page objects.

Feature pages read their data file and show an honest empty state when it has nothing yet.
"""
import json
import re
from html import escape as e

from . import art, md
from .facts import (BLOCK_SECONDS, COIN, FINAL_BONUS, MINT_BLOCKS, SUBSIDY, TOTAL_SUPPLY,
                    fmt_rupx, issued)
from .layout import Page, url

PUBLISHER = {"@type": "Organization", "name": "The Rupaya developers"}  # the copyright holder in LICENSE


def plain(text):
    """Markdown inline text as plain text: [label](url) becomes label, `code` and **bold** lose their marks."""
    return re.sub(r"[`*]", "", re.sub(r"\[([^\]]+)\]\([^)]+\)", r"\1", text)).strip()


def faq_pairs(text):
    """(question, answer) pairs from content/faq.md: each `## ` heading and the paragraphs under it."""
    pairs = []
    for block in re.split(r"^## ", text, flags=re.M)[1:]:
        q, _, a = block.partition("\n")
        pairs.append((plain(q), " ".join(plain(ln) for ln in a.split("\n") if ln.strip())))
    return pairs


def head(kicker, title, lede):
    return (f'<header class="page-head"><div class="wrap"><div class="kicker">{e(kicker)}</div>'
            f'<h1>{e(title)}</h1><p class="lede">{lede}</p></div></header>')


def empty(kicker, text):
    return f'<div class="empty"><span class="kicker">{e(kicker)}</span>{text}</div>'


def link(ctx, page, path, text):
    """A link to another page of the site, or plain text when this build does not make it."""
    if path.partition("#")[0] in ctx["planned"]:
        return f'<a href="{page.rel(path)}">{text}</a>'
    return text


def task_link(page, tid):
    return f'<a href="{page.rel("roadmap.html#" + tid.lower())}">{e(tid)}</a>'


def gate_state(task):
    if task["done"]:
        return "done", "Done"
    if any(n.startswith("Ready:") for n in task["notes"]):
        return "prep", "Preparing"
    return "open", "Open"


def ledger(ctx, page, limit=None):
    rows = []
    for g in ctx["gates"][:limit]:
        cls, word = gate_state(g["task"])
        rows.append(f'<li><span class="id">{task_link(page, g["id"])}</span>'
                    f'<span class="what"><b>{e(g["title"])}</b><span>{e(g["why"])}</span>'
                    + (f'<span class="progress">{e(g["progress"])}</span>' if g.get("progress") else "") + '</span>'
                    f'<span class="pill {cls}">{word}</span></li>')
    return f'<ol class="ledger">{"".join(rows)}</ol>'


def post_list(ctx, page, posts):
    items = []
    for p in posts:
        items.append(f'<li><time datetime="{p["date"]}">{e(p["date_long"])}</time>'
                     f'<h3><a href="{page.rel("updates/" + p["slug"] + ".html")}">{e(p["title"])}</a></h3>'
                     f'<p>{md.inline(p["summary"])}</p></li>')
    return f'<ul class="posts">{"".join(items)}</ul>'


# ---- home -----------------------------------------------------------------

def home(ctx):
    site, t = ctx["site"], ctx["tracker"]
    p = Page("index.html", site["name"], "", nav="home")
    p.jsonld = [
        {"@context": "https://schema.org", "@type": "WebSite", "name": f"{site['name']} ({site['ticker']})",
         "alternateName": [site["name"], site["ticker"]], "url": url(site, "index.html"),
         "description": site["description"], "inLanguage": "en", "publisher": PUBLISHER},
        {"@context": "https://schema.org", "@type": "SoftwareSourceCode", "name": f"{site['name']} Core",
         "description": "Full node, command-line wallet and consensus libraries for the Rupaya (RUPX) cryptocurrency, written in C99.",
         "codeRepository": site["source"], "programmingLanguage": "C", "license": "https://opensource.org/licenses/MIT",
         "author": PUBLISHER},
    ]
    gates_open = sum(not g["task"]["done"] for g in ctx["gates"])
    pillars = [
        ("01", "No rulers", "No admin keys, no pause switch, no blacklist, no checkpoints. Nobody can freeze or reverse a payment, including us. It is built so the network keeps going if every founder disappears."),
        ("02", "Shariah by construction", "No interest, no gambling, no hidden terms. The rules make riba, maysir and gharar impossible in the protocol, rather than merely discouraged. There is no Shariah board. The reasoning is public for anyone to judge."),
        ("03", "Fixed supply, fair mint", f"Exactly {fmt_rupx(TOTAL_SUPPLY, 0)} RUPX, mined over {MINT_BLOCKS:,} blocks (about two years) on ordinary CPUs. No pre-mine, no founder coins, no sale. Then no new coins, ever."),
    ]
    pill = "".join(
        f'<div class="card pillar"><div class="n">{n}</div><h3>{e(h)}</h3><p>{e(x)}</p></div>'
        for n, h, x in pillars)
    transports = ["Internet (TCP)", "QR codes", "SMS", "USB stick or file", "Tor (tested on the live Tor network only on request)", "I2P and disguised HTTPS (tested against stand-in servers so far)", "Bluetooth (optional, not yet run on real hardware)"]
    tr = "".join(f"<li>{e(x)}</li>" for x in transports)
    latest = post_list(ctx, p, ctx["posts"][:3]) if ctx["posts"] else empty("No updates yet", "<p>The first update will appear here.</p>")
    f = site["features"]
    act = [f'<li><a href="{p.rel("updates/index.html")}">Follow the updates</a>, or add the <a href="{p.rel("feed.xml")}">Atom feed</a> to any reader. No account, no email.</li>']
    if f.get("library"):
        act.append(f'<li><a href="{p.rel("library/spec.html")}">Read the protocol</a>. Every rule, byte format and number is written down before anyone codes it.</li>')
    if f.get("testnet"):
        act.append(f'<li><a href="{p.rel("testnet.html")}">Join the public testnet</a>: run a node, mine worthless test coins, try to break it'
                   + (f', and watch it on the <a href="{p.rel("explorer.html")}">explorer</a>' if f.get("explorer") else "") + '.</li>')
    if f.get("wallets"):
        act.append(f'<li><a href="{p.rel("wallets.html")}">Try the Android wallet</a> on the testnet. A full node runs inside the app.</li>')
    if f.get("mirrors"):
        act.append(f'<li><a href="{p.rel("mirrors.html")}">Run a mirror</a> of this site and the releases, so no single takedown can hide them.</li>')
    gates_open = sum(not g["task"]["done"] for g in ctx["gates"])
    p.body = f"""
<section class="hero"><div class="wrap">
<div>
<div class="eyebrow">{e(site['ticker'])} · not live yet · no coins exist</div>
<h1>{e(site['tagline'])}</h1>
<p class="hero-facts"><span><b>{fmt_rupx(TOTAL_SUPPLY, 0)}</b> RUPX, fixed forever</span><span><b>{gates_open}</b> steps left to mainnet</span></p>
<ul class="hero-left" aria-label="Steps left to mainnet">{"".join(f'<li><span class="id">{e(g["id"])}</span> {e(g["title"])}</li>' for g in ctx["gates"] if not g["task"]["done"])}</ul>
<p class="lede">Rupaya is a cryptocurrency with a fixed supply and no one in charge. Islamic principles are built into its rules. It is built to keep working through censorship, shutdowns and war. It is not live yet, and this site shows exactly what is left.</p>
<div class="cta"><a class="btn primary" href="{p.rel('roadmap.html#launch')}">See the launch checklist</a><a class="btn" href="{p.rel('updates/index.html')}">Read the updates</a></div>
</div>
<div class="hero-art">{art.hero_star()}
<div class="supply-card"><div class="k">Total supply, fixed</div><div class="v">{fmt_rupx(TOTAL_SUPPLY, 0)}</div><div class="s">RUPX · issued so far: <b>0</b></div></div>
</div>
</div></section>

<section class="band" id="launch"><div class="wrap">
<div class="kicker">Before mainnet</div>
<h2>The launch checklist</h2>
<div class="ledger-head">
<div class="ring-box">{art.ring(t['done'], t['total'])}<div class="pct">{gates_open}<small>steps left</small></div></div>
<div><div class="big">{t['done']} of {t['total']} tasks done. The last {gates_open} take the longest.</div>
<p class="lede" style="margin:0">They need people and time, not more code: three months of public testnet alone. The site reads this list from the project's own task list at every build. It cannot be more optimistic than the plan.</p></div>
</div>
{ledger(ctx, p)}
<p style="margin-top:1rem"><a href="{p.rel('roadmap.html')}">See all {t['total']} tasks by phase</a></p>
</div></section>

<section class="band alt"><div class="wrap">
<div class="kicker">What it stands on</div>
<h2>Three rules that cannot be voted away</h2>
<div class="grid3">{pill}</div>
</div></section>

<section class="band"><div class="wrap grid2">
<div><div class="kicker">Latest</div><h2>Updates</h2>{latest}
<p><a href="{p.rel('updates/index.html')}">All updates</a></p></div>
<div><div class="kicker">Resilience</div><h2>Built to work when the internet doesn't</h2>
<p>A signed payment fits in one QR code or two text messages. The software is built to carry it by any of these and settle it whenever one node gets online. No network is live yet:</p>
<ul>{tr}</ul>
<p>Nodes find each other without DNS, so there is no domain name to seize. Not even this one.</p></div>
</div></section>

<section class="band alt"><div class="wrap narrow">
<div class="kicker">Today</div><h2>What you can do now</h2>
<ul>{''.join(act)}</ul>
</div></section>
"""
    return [p]


# ---- updates --------------------------------------------------------------

def updates(ctx):
    site = ctx["site"]
    idx = Page("updates/index.html", "Updates", "", nav="updates",
               desc="Dated updates on Rupaya's progress toward mainnet.")
    body = post_list(ctx, idx, ctx["posts"]) if ctx["posts"] else empty("No updates yet", "<p>The first update will appear here.</p>")
    idx.body = head("Updates", "News from the project",
                    f'Dated, plain reports on what changed. Follow them in any feed reader with the <a href="{idx.rel("feed.xml")}">Atom feed</a>.') + \
        f'<div class="wrap narrow body">{body}</div>'
    pages = [idx]
    posts = ctx["posts"]  # newest first
    for n, post in enumerate(posts):
        pg = Page(f"updates/{post['slug']}.html", post["title"], "", nav="updates", desc=post["summary"])
        pg.og_type = "article"
        pg.jsonld = [{"@context": "https://schema.org", "@type": "BlogPosting", "headline": post["title"],
                      "description": plain(post["summary"]), "datePublished": post["date"],
                      "url": url(site, pg.path), "mainEntityOfPage": url(site, pg.path),
                      "author": PUBLISHER, "publisher": PUBLISHER, "inLanguage": "en"}]
        pg.body = (f'<header class="page-head"><div class="wrap narrow"><div class="meta"><time datetime="{post["date"]}">{e(post["date_long"])}</time></div>'
                   f'<h1>{e(post["title"])}</h1><p class="lede">{md.inline(post["summary"])}</p></div></header>'
                   f'<div class="wrap narrow body post-body">{md.render(post["body"], link=ctx["link_for"](pg), heading_offset=1)}'
                   f'<hr><p class="post-nav">'
                   + (f'<a href="{e(posts[n + 1]["slug"])}.html">Older: {e(posts[n + 1]["title"])}</a>' if n + 1 < len(posts) else "")
                   + (f'<a href="{e(posts[n - 1]["slug"])}.html">Newer: {e(posts[n - 1]["title"])}</a>' if n > 0 else "")
                   + f'<a href="index.html">All updates</a><a href="{pg.rel("feed.xml")}">Atom feed</a></p></div>')
        pages.append(pg)
    return pages


# ---- roadmap --------------------------------------------------------------

def roadmap(ctx):
    t = ctx["tracker"]
    p = Page("roadmap.html", "Roadmap", "", nav="roadmap",
             desc="Every task on the way to Rupaya's mainnet, read from the project's task list.")
    phases = []
    for ph in t["phases"]:
        frac = ph["done"] / ph["total"] if ph["total"] else 0
        rows = []
        for task in ph["tasks"]:
            notes = "".join(f'<span class="note">{md.inline(n)}</span>' for n in task["notes"])
            cls = "done" if task["done"] else "open"
            mark = "✓" if task["done"] else "○"
            rows.append(f'<li class="{cls}" id="{task["id"].lower()}"><span class="ck" aria-label="{"done" if task["done"] else "open"}">{mark}</span>'
                        f'<span class="id">{task["id"]}</span><span>{md.inline(task["text"])}{notes}</span></li>')
        is_open = ph["done"] < ph["total"]
        phases.append(
            f'<details class="phase"{" open" if is_open else ""} id="{md.slugify(ph["id"])}"><summary>'
            f'<span class="t"><span>{e(ph["id"])}</span><b>{e(ph["short"])}</b></span>'
            f'<span class="bar" aria-hidden="true"><i style="width:{frac * 100:.1f}%"></i></span>'
            f'<span class="c">{ph["done"]}/{ph["total"]}</span></summary>'
            f'<ul class="tasks">{"".join(rows)}</ul></details>')
    p.body = head("Roadmap", f"{t['done']} of {t['total']} tasks done",
                  f'Built from the task list the developers work from. Last changed {e(ctx["tasks_date"])}.') + f"""
<div class="wrap body">
<section id="launch"><div class="kicker">The last steps</div><h2>What stands between today and mainnet</h2>
<p>Mainnet starts only when all of these are done. None can be skipped by a decision: the constitution requires a public testnet of at least three months and an independent audit before real money is at stake.</p>
{ledger(ctx, p)}</section>
<h2>Every phase</h2>
<p>These are the developers' own task titles, shown as they are. Open phases are expanded. Click a finished phase to see its tasks.</p>
{''.join(phases)}
</div>"""
    return [p]


# ---- supply ---------------------------------------------------------------

def supply(ctx):
    p = Page("supply.html", "Supply", "", nav="supply",
             desc="Rupaya's fixed supply: 100,000,000 RUPX over 525,600 blocks, then zero forever.")
    year = 262_800
    milestones = [(1, "the first block"), (720, "about one day"), (21_900, "about one month"),
                  (year, "about one year"), (MINT_BLOCKS - 1, "one block before the last"),
                  (MINT_BLOCKS, "the last block with new coins"), (MINT_BLOCKS + 1, "every block after")]
    rows = "".join(
        f'<tr><td class="num">{h:,}</td><td>{e(w)}</td><td class="num">{fmt_rupx(issued(h) - issued(h - 1))}</td>'
        f'<td class="num">{fmt_rupx(issued(h))}</td></tr>' for h, w in milestones)
    p.body = head("Supply", f"{fmt_rupx(TOTAL_SUPPLY, 0)} RUPX. Never more.",
                  "Every coin is created by mining during the first two years, the same amount for every block. Then issuance stops for good and miners earn fees only.") + f"""
<div class="wrap body">
<dl class="stats">
<div><dt>Total supply</dt><dd>{fmt_rupx(TOTAL_SUPPLY, 0)}</dd></div>
<div><dt>Reward per block</dt><dd>{fmt_rupx(SUBSIDY)}</dd></div>
<div><dt>Blocks with new coins</dt><dd>{MINT_BLOCKS:,}</dd></div>
<div><dt>Block time</dt><dd>{BLOCK_SECONDS // 60} minutes</dd></div>
</dl>
<div class="chart-wrap">{art.supply_chart()}</div>
<h2>Why a flat reward</h2>
<p>Schedules that halve over time pay early miners far more than later ones. Rupaya pays the block found on the last day exactly what it pays the block found on the first. Nobody starts ahead: no pre-mine, no founder or developer allocation, no sale. The founders mine on the same terms as everyone else, and the genesis block pays nothing.</p>
<p>The reward does not divide evenly into whole paisa (1 RUPX = 100,000,000 paisa), so block {MINT_BLOCKS:,} also carries the {fmt_rupx(FINAL_BONUS)} RUPX remainder. The total is exactly {TOTAL_SUPPLY:,} paisa.</p>
<h2>Look up any block</h2>
<div class="card" id="calc" data-mint="{MINT_BLOCKS}" data-subsidy="{SUBSIDY}" data-bonus="{FINAL_BONUS}" data-coin="{COIN}" data-total="{TOTAL_SUPPLY}" data-block="{BLOCK_SECONDS}">
<div class="calc">
<label for="height">Block height</label><input id="height" inputmode="numeric" autocomplete="off" value="{year}">
<span>Coins in existence</span><output id="issued" for="height">{fmt_rupx(issued(year))} RUPX</output>
<span>Share</span><output id="pct">{issued(year) * 100 / TOTAL_SUPPLY:.4f}% of all coins that will ever exist</output>
<span>When</span><output id="when">about 365 days after launch</output>
</div>
<noscript><p class="source">The calculator needs JavaScript. The table below has the same numbers.</p></noscript>
</div>
<h2>Milestones</h2>
<div class="table-wrap" tabindex="0" role="region" aria-label="Table, scrolls sideways on small screens"><table><thead><tr><th>Block</th><th>When</th><th>New coins in that block</th><th>Coins in existence after it</th></tr></thead><tbody>{rows}</tbody></table></div>
<p class="source">Computed when this site was built from the formula in SPEC.md §5.1, the same rule every node enforces. Heights are exact; times assume one block every two minutes, which the difficulty adjustment aims for but does not guarantee.</p>
</div>"""
    return [p]


# ---- testnet --------------------------------------------------------------

def testnet(ctx):
    data, net = ctx["data"]["testnet"], ctx["data"]["network"]
    p = Page("testnet.html", "Testnet", "", nav="testnet",
             desc="Rupaya's public test network: the mainnet rules, with worthless coins.")
    task = ctx["task"]("T132")
    snap = data.get("snapshot")
    if snap:
        status = (f'<dl class="stats"><div><dt>Height</dt><dd>{snap["height"]:,}</dd></div>'
                  f'<div><dt>Peers seen</dt><dd>{snap["peers"]}</dd></div>'
                  f'<div><dt>Tip</dt><dd><code>{e(snap["tip"][:16])}…</code></dd></div>'
                  f'<div><dt>As of</dt><dd>{e(snap["time"])}</dd></div></dl>'
                  f'<p class="source">Reported by {e(snap["source"])}. A snapshot from one node, not an authority: check with your own node.</p>')
    else:
        state = "preparing" if any(n.startswith("Ready:") for n in task["notes"]) else "not started"
        status = empty(f"Not launched · {task['id']} {state}",
                       f'<p>The public testnet has not started yet. The operator guide is written and a two-node test has mined and synced with real difficulty. '
                       f'It is waiting for volunteer seed nodes. Once it runs, this box shows the latest height and peer count, as reported by volunteer nodes.</p>')
    seeds = ctx["seeds"]["testnet"]
    seed_html = ("<ul>" + "".join(f"<li><code>{e(s)}</code></li>" for s in seeds) + "</ul>") if seeds else \
        empty("No seed nodes yet", '<p>Nobody has volunteered a seed node yet. A seed is an ordinary node at an address that does not change; it gets no special power. See "Run a seed node" in the ' + link(ctx, p, "library/testnet.html#run-a-seed-node", "testnet guide") + '.' + write_to(ctx, "to offer one") + '</p>')
    params = "".join(f'<tr><th scope="row">{e(k)}</th><td>{md.inline(v["testnet"])}</td><td>{md.inline(v["mainnet"])}</td></tr>'
                     for k, v in net["params"].items())
    p.body = head("Testnet", "Practice money, real rules",
                  "The testnet runs exactly the mainnet rules with coins that are worth nothing. Mainnet launches only after it has run in public for at least three months.") + f"""
<div class="wrap body">
<h2>Status</h2>
{status}
<h2>Nobody runs it</h2>
<p>There is no operator, no faucet and no reset switch. Like mainnet, the testnet exists for as long as people run nodes. Get test coins by mining them, or ask another tester.</p>
<h2>Parameters</h2>
<div class="table-wrap" tabindex="0" role="region" aria-label="Table, scrolls sideways on small screens"><table><thead><tr><th></th><th>Testnet</th><th>Mainnet</th></tr></thead><tbody>{params}</tbody></table></div>
<h2>Join</h2>
<pre tabindex="0" role="region" aria-label="Code, scrolls sideways on small screens"><code>rupxd -testnet                         # run a node (TCP port 17865)
rupx-cli -testnet getinfo              # height, tip, peers
rupx-cli -testnet wallet create        # write the 24 words down
rupx-cli -testnet wallet mineaddress   # the key mining rewards pay to
rupx-cli -testnet generate 10 &lt;mining key&gt; 0 --fast</code></pre>
<p>Until signed releases exist, build from the {link(ctx, p, 'download.html#build', 'source code')} first.</p>
<h2>Seed nodes</h2>
{seed_html}
<h2>What to report</h2>
<ul><li><b>A chain split</b>: two nodes at the same height with different tips, for more than a few blocks. The most important report.</li>
<li>A crash or hang of <code>rupxd</code> or <code>rupx-cli</code>.</li>
<li>A payment shown in the wrong state.</li>
<li>Anything a node accepts that SPEC.md says is invalid. Problems that could cost mainnet users money should be reported privately first: see {link(ctx, p, 'security.html#report', 'Security')}.</li></ul>
</div>"""
    return [p]


# ---- download -------------------------------------------------------------

def download(ctx):
    rel = ctx["data"]["releases"]["releases"]
    p = Page("download.html", "Download", "", nav="download",
             desc="Signed, reproducible Rupaya releases and how to verify them.")
    if rel:
        r = rel[0]
        files = "".join(f'<tr><td><code>{e(f["name"])}</code></td><td class="num">{f["size"]:,}</td><td><code>{e(f["sha256"])}</code></td></tr>' for f in r["files"])
        signers = ", ".join(e(s) for s in r["signers"])
        main = (f'<h2>Version {e(r["version"])} <span class="meta">{e(r["date"])}</span></h2><p>{md.inline(r.get("notes", ""))}</p>'
                f'<div class="table-wrap" tabindex="0" role="region" aria-label="Table, scrolls sideways on small screens"><table><thead><tr><th>File</th><th>Bytes</th><th>SHA-256</th></tr></thead><tbody>{files}</tbody></table></div>'
                f'<p>Signed by: {signers}.</p>')
        older = "".join(f'<li>{e(o["version"])} ({e(o["date"])})</li>' for o in rel[1:])
        if older:
            main += f"<h3>Earlier releases</h3><ul>{older}</ul>"
    else:
        task = ctx["task"]("T134")
        main = empty(f"No release yet · {task['id']}",
                     f"<p>There are no node binaries to download yet. Reproducible, signed binaries will be published here and on the mirrors at least 30 days before mainnet, together with the genesis time. Until then, {link(ctx, p, 'download.html#build', 'build from the source code')}.</p>")
    if any(w.get("download") for w in ctx["data"]["wallets"]["wallets"]):
        main += (f'<h2 id="android">Android wallet, for the testnet</h2><p>A test build of the phone wallet is out now. It runs on the public testnet only, '
                 f'with coins that have no value. Get it, with its checksum and signing certificate, from the {link(ctx, p, "wallets.html", "Wallets page")}.</p>')
    p.body = head("Download", "Get Rupaya, and check it",
                  "There is no node release yet. Releases will be built so anyone can rebuild them and get the same bytes, and signed by several developers. Until the first one, build it from the public source code. The Android test wallet is below.") + f"""
<div class="wrap body">
{main}
<h2 id="verify">Verify before you run</h2>
<ol><li>Download the release folder, including <code>SHA256SUMS</code> and its <code>.sig</code> files, from any mirror.</li>
<li>Check the signatures with the tool shipped in the source: <code>contrib/release/verify-sigs.sh &lt;release folder&gt;</code>. It checks each signature against the developers' keys in <code>contrib/release/allowed_signers</code>, then the file hashes.</li>
<li>Run nothing that fails. A file is trusted because of its signatures, not because of the site you found it on.</li></ol>
<p>Release signatures use SLH-DSA, a hash-based signature designed to resist attacks by quantum computers. The code is written in-house and has not been audited yet (T133).</p>
<h2 id="build">Build from source</h2>
<p>The source code is public at <a href="{e(ctx['site']['source'])}">{e(ctx['site']['source'].split('://', 1)[-1])}</a>, under the MIT + NO CLAUDE license (MITNC-1.0).</p>
<pre tabindex="0" role="region" aria-label="Code, scrolls sideways on small screens"><code>git clone {e(ctx['site']['source'])}.git
cd rupaya-core
cmake --preset default
cmake --build --preset default
ctest --preset default</code></pre>
<p>This builds <code>rupxd</code> (the node) and <code>rupx-cli</code> (the command-line wallet). The core builds as plain C99 with no heap, no I/O and no clock, so it also runs on microcontrollers.</p>
<p>Anyone can rebuild a release with the Guix scripts in <code>contrib/guix/</code> and compare hashes. See {link(ctx, p, 'security.html#reproducible', 'reproducible builds')}.</p>
</div>"""
    return [p]


# ---- security -------------------------------------------------------------

def security(ctx):
    s = ctx["data"]["security"]
    p = Page("security.html", "Security", "", nav="security",
             desc="Rupaya's audit, fuzzing and reproducible-build status.")
    audit = s["audit"]
    t133 = ctx["task"]("T133")
    if audit.get("report"):
        a = (f'<p>Audited by {e(audit["auditor"])}, finished {e(audit["date"])}. '
             f'<a href="{e(audit["report"])}">Read the report</a>. Critical findings open: {audit["critical_open"]}.</p>')
    else:
        a = empty(f"Not started · {t133['id']}",
                  "<p>No independent audit has been commissioned yet. It must close with no unresolved critical findings before mainnet. Its scope includes the post-quantum signature code (<code>slhdsa.c</code>), the one cryptographic primitive written in-house. The report will be published here in full.</p>")
    fz = s["fuzzing"]
    t126 = ctx["task"]("T126")
    frows = "".join(
        f'<tr><td><code>{e(r["harness"])}</code></td>'
        f'<td>{"Crashed" if r["crashes"] else "Done" if r["inputs"] >= fz["goal"] else "Not run" if r["inputs"] == 0 else "Running"}</td>'
        f'<td class="num">{r["inputs"]:,}</td><td class="num">{r["crashes"]}</td></tr>'
        for r in fz["runs"])
    met = sum(r["inputs"] >= fz["goal"] and r["crashes"] == 0 for r in fz["runs"])
    att = s["attestations"]
    t131 = ctx["task"]("T131")
    if att:
        arows = "".join(f'<tr><td>{e(x["builder"])}</td><td>{e(x["version"])}</td><td><code>{e(x["sha256sums"])}</code></td><td>{"Match" if x["match"] else "Mismatch"}</td></tr>' for x in att)
        repro = f'<div class="table-wrap" tabindex="0" role="region" aria-label="Table, scrolls sideways on small screens"><table><thead><tr><th>Who rebuilt it</th><th>Release</th><th>SHA256SUMS hash</th><th>Result</th></tr></thead><tbody>{arows}</tbody></table></div>'
    else:
        repro = empty(f"No outside rebuild yet · {t131['id']}",
                      "<p>Nobody outside the core team has rebuilt a release yet. When someone does, their name, the release and their hash appear here, matching or not.</p>")
    contact = s.get("contact")
    report = (f"<p>Report privately to {md.inline(contact)}.</p>" if contact else
              empty("No private contact published yet",
                    "<p>A private address for security reports will be published here before the public testnet starts. Until then, do not post a problem that could cost users money in public.</p>"))
    p.body = head("Security", "Checked in the open",
                  "Consensus bugs cannot be undone once money depends on them. These are the checks that must pass first, and where each one stands.") + f"""
<div class="wrap body">
<h2 id="audit">Independent audit</h2>
{a}
<h2 id="fuzzing">Fuzzing</h2>
<p>Every parser is fed random input until it has survived {fz['goal']:,} tries with no crash. {met} of {len(fz['runs'])} parsers have met that goal ({task_link(p, t126['id'])}).</p>
<div class="table-wrap" tabindex="0" role="region" aria-label="Table, scrolls sideways on small screens"><table><thead><tr><th>Parser</th><th>Status</th><th>Inputs run</th><th>Crashes</th></tr></thead><tbody>{frows}</tbody></table></div>
<p class="source">{md.inline(fz['source'])}</p>
<h2 id="reproducible">Reproducible builds</h2>
<p>Releases are built with Guix so that anyone can rebuild them from the published code and get the same bytes. That is how you know a binary contains only the code you can read.</p>
{repro}
<h2 id="tests">What is checked</h2>
<ul><li>Before every commit: unit tests and every published test vector. After major changes: the same again under the AddressSanitizer and UndefinedBehaviorSanitizer builds.</li>
<li>A second implementation of transaction validation, written from SPEC.md alone, that must agree with every vector.</li>
<li>A supply test that fails any build able to create more than 100,000,000 RUPX.</li>
<li>Checks that no admin key, checkpoint, oracle or value-creating opcode has crept in.</li>
<li>The microcontroller test harness, built for the host, running the same checks and vectors as the device images. Runs on real ARM, RISC-V and ESP32 images under an emulator are done by hand; the RP2040 and ESP32-S3 images leave out the post-quantum vectors, which do not fit in their memory.</li></ul>
<h2 id="report">Report a problem</h2>
{report}
</div>"""
    return [p]


# ---- wallets --------------------------------------------------------------

def wallets(ctx):
    w = ctx["data"]["wallets"]["wallets"]
    p = Page("wallets.html", "Wallets", "", nav="wallets", desc="Wallets for Rupaya, today and planned.")
    cards = []
    for x in w:
        cls = {"available": "done", "designed": "prep", "in testing": "prep"}.get(x["status"], "open")
        feats = "".join(f"<li>{e(f)}</li>" for f in x.get("features", []))
        cards.append(f'<div class="card"><span class="pill {cls}">{e(x["status"])}</span><h3>{e(x["name"])}</h3>'
                     f'<p>{md.inline(x["summary"])}</p>{f"<ul>{feats}</ul>" if feats else ""}</div>')
    p.body = head("Wallets", "Where your keys live",
                  "A wallet needs no account, no email and no identity check. Your 24 words are the wallet; write them down and keep them safe.") + \
        f'<div class="wrap body"><div class="grid2">{"".join(cards)}</div>' \
        '<h2>Two pockets</h2><p>The command-line wallet has a <b>spending</b> pocket for everyday payments, with private silent-payment addresses, and a <b>savings</b> pocket protected by post-quantum keys made from the same 24 words. Savings cost more in fees and cannot be paid offline; they are meant for money you are keeping, not spending. The Android wallet has the spending pocket today; savings come next.</p></div>'
    return [p]


# ---- mirrors --------------------------------------------------------------

def mirrors(ctx):
    m = ctx["data"]["mirrors"]["mirrors"]
    p = Page("mirrors.html", "Mirrors", "", nav="mirrors", desc="Copies of the Rupaya site and releases that no single takedown can remove.")
    kinds = {"onion": "Tor onion service", "ipfs": "IPFS", "torrent": "BitTorrent", "https": "Web"}
    if m:
        rows = "".join(f'<tr><td>{e(kinds.get(x["kind"], x["kind"]))}</td><td><code>{e(x["address"])}</code></td><td>{e(x["operator"])}</td><td>{e(x["added"])}</td></tr>' for x in m)
        lst = f'<div class="table-wrap" tabindex="0" role="region" aria-label="Table, scrolls sideways on small screens"><table><thead><tr><th>Kind</th><th>Address</th><th>Run by</th><th>Added</th></tr></thead><tbody>{rows}</tbody></table></div>'
    else:
        lst = empty("No mirrors listed yet", "<p>No public mirrors are listed yet. They come with the first release, as an onion address, an IPFS address and a torrent magnet link. Anyone can add one." + write_to(ctx, "to list yours") + "</p>")
    p.body = head("Mirrors", "No single point of failure",
                  "This site, the specification and every release can be copied and served by anyone. A takedown of one copy changes nothing.") + f"""
<div class="wrap body">
<h2>Known mirrors</h2>
{lst}
<h2>Trust signatures, not addresses</h2>
<p>A mirror cannot fake a release: the files carry the developers' signatures, and you check them yourself (see {link(ctx, p, 'download.html#verify', 'how to verify')}). A mirror of this website is a copy of public text; compare it with another copy if in doubt.</p>
<h2>Run a mirror</h2>
<ol><li>Build this site (<code>python3 build.py</code> in <code>website/</code>) or copy its <code>dist</code> folder. Every link is relative, so it works from any folder, an IPFS gateway or a USB stick.</li>
<li>Add the verified release folder and <code>SPEC.md</code>.</li>
<li>Serve it as an onion service, on IPFS, or as a torrent. The {link(ctx, p, 'library/onion-mirror.html', 'onion mirror guide')} shows the steps.</li></ol>
</div>"""
    return [p]


# ---- explorer -------------------------------------------------------------

def rupx(paisa):
    """Paisa as RUPX with all 8 decimals (1 RUPX = 10^8 paisa, SPEC.md §5.1)."""
    return f"{paisa // COIN:,}.{paisa % COIN:08d}"


def _data_text(hexdata):
    """A NULL_DATA payload as text when it is plain printable ASCII, else as hex."""
    raw = bytes.fromhex(hexdata)
    return raw.decode("ascii") if raw and all(32 <= c < 127 for c in raw) else hexdata


def _tx_html(t, known, fee_note):
    out_rows = ""
    for o in t["outputs"]:
        who = (f'<code class="addr">{e(o["address"])}</code>' if "address" in o
               else f'<span class="datum">{e(_data_text(o["data"]))}</span>')
        amt = f'<span class="amt num">{rupx(o["amount"])}</span>' if o["type"] != "data" else ""
        out_rows += f'<li>{amt}<span class="kind">{e(o["type"])}</span>{who}</li>'
    if t["coinbase"]:
        ins = '<li class="mint">New coins from mining. No inputs.</li>'
    else:
        ins = "".join(
            f'<li><code class="addr">' + (f'<a href="#tx-{e(i["txid"])}">{e(i["txid"])}</a>' if i["txid"] in known else e(i["txid"])) + f'</code><span class="kind">output {i["index"]}</span></li>'
            for i in t["inputs"])
    if t["coinbase"]:
        fee = ""
    elif t.get("fee") is not None:
        fee = f'<span>fee <b class="num">{rupx(t["fee"])}</b></span>'
    else:
        fee = f'<span title="{e(fee_note)}">fee <b>not shown</b></span>'
    tag = '<span class="tag">coinbase</span>' if t["coinbase"] else ""
    return (f'<article class="tx" id="tx-{e(t["txid"])}"><header><h4>Transaction {tag}</h4><code class="addr">{e(t["txid"])}</code>'
            f'<p class="meta"><span>{t["size"]:,} bytes</span>{fee}</p></header>'
            f'<div class="io"><div><h5>Spends</h5><ul>{ins}</ul></div><div><h5>Pays</h5><ul>{out_rows}</ul></div></div></article>')


def explorer(ctx):
    x = ctx["data"]["explorer"]
    p = Page("explorer.html", "Explorer", "", nav="explorer", desc="Recent Rupaya testnet blocks and their transactions, from one node's snapshot.")
    snap = x.get("snapshot")
    if snap:
        known = {t["txid"] for b in snap["blocks"] for t in b["transactions"]}
        by_hash = {b["hash"] for b in snap["blocks"]}
        note = "The spent output is in a block older than this snapshot, so the fee cannot be worked out here."
        items = ""
        for n, b in enumerate(snap["blocks"]):
            prev = (f'<a href="#block-{b["prev"]}">{e(b["prev"])}</a>' if b["prev"] in by_hash else e(b["prev"]))
            txs = "".join(_tx_html(t, known, note) for t in b["transactions"])
            more = len(b["transactions"]) < b["txs"]
            items += (f'<details class="blk" id="block-{e(b["hash"])}"{" open" if n == 0 else ""}><summary>'
                      f'<span class="h num">{b["height"]:,}</span><span class="t"><b>Block {b["height"]:,}</b><span>{e(b["time"])}</span></span>'
                      f'<span class="c num">{b["txs"]} {"transaction" if b["txs"] == 1 else "transactions"}</span></summary>'
                      f'<dl class="bmeta"><div><dt>Hash</dt><dd><code class="addr">{e(b["hash"])}</code></dd></div>'
                      f'<div><dt>Previous</dt><dd><code class="addr">{prev}</code></dd></div>'
                      f'<div><dt>Size</dt><dd class="num">{b["size"]:,} bytes</dd></div></dl>{txs}'
                      + (f'<p class="source">Showing {len(b["transactions"])} of {b["txs"]} transactions.</p>' if more else "") + '</details>')
        top = snap["blocks"][0]
        feed = ctx.get("site", {}).get("explorer_feed")
        feed_attr = f' data-feed="{e(feed)}"' if feed else ""  # site.js polls it; without JS the snapshot stays
        body = (f'<p class="snapnote" id="snapnote"><b>A snapshot from one node, not live.</b> Network <b>{e(snap["network"])}</b>, tip at height '
                f'<span class="num">{top["height"]:,}</span>, taken {e(snap["time"])} from {e(snap["source"])}. '
                'Test coins have no value. Your own node is the authority: <code>rupx-cli getinfo</code>.</p>'
                f'<div class="blocks"{feed_attr}>{items}</div>'
                '<p class="source">Amounts are in RUPX (1 RUPX = 100,000,000 paisa). Every transaction id and block hash was recomputed from the raw bytes when the snapshot was taken (SPEC.md §2.3, §4.1).</p>')
    else:
        body = empty("No chain to show yet", "<p>There is no public chain yet. When the testnet runs, this page shows recent blocks from a node snapshot taken at build time. It never needs a server, and it never replaces your own node.</p>")
    p.body = head("Explorer", "Testnet blocks and transactions", "A read-only view of recent blocks, live from the seed node, or from the snapshot taken when the site was built.") + f'<div class="wrap body">{body}</div>'
    return [p]


# ---- translations ---------------------------------------------------------

def translate(ctx):
    langs = ctx["data"]["translations"]["languages"]
    p = Page("translate.html", "Translations", "", nav="translate", desc="Help translate Rupaya.")
    rows = "".join(f'<tr><td lang="{e(l["code"])}" dir="{e(l.get("dir", "ltr"))}">{e(l["name"])}</td><td>{e(l["english"])}</td><td>{e(l["status"])}</td></tr>' for l in langs)
    p.body = head("Translations", "In the languages people speak",
                  "The wallet design names eight launch languages. This site will follow; translated pages appear here as they are reviewed.") + \
        f'<div class="wrap body"><div class="table-wrap" tabindex="0" role="region" aria-label="Table, scrolls sideways on small screens"><table><thead><tr><th>Language</th><th></th><th>Status</th></tr></thead><tbody>{rows}</tbody></table></div>' \
        '<p>Translations of money software must be exact. Each one needs a translator and a second reader who both speak the language natively.</p></div>'
    return [p]


# ---- learn / library ------------------------------------------------------

def learn(ctx):
    docs = ctx["library"]
    p = Page("learn.html", "Learn", "", nav="learn", desc="Read Rupaya's rules in full: the specification, the constitution and the Shariah rationale.")
    items = "".join(f'<div class="card"><h3><a href="{p.rel("library/" + d["slug"] + ".html")}">{e(d["title"])}</a></h3><p>{e(d["blurb"])}</p>'
                    f'<p class="source"><code>{e(d["src"])}</code></p></div>' for d in docs)
    p.body = head("Learn", "Read the rules yourself",
                  "Nothing about Rupaya is secret. These are the project's own documents, rendered here from the repository when the site was built. The wording is theirs; the site adds only a table of contents.") + f"""
<div class="wrap body">
<div class="grid2">{items}</div>
<h2>In short: the Islamic principles</h2>
<div class="grid3">
<div class="card"><h3>No riba</h3><p>No rule, opcode or reward pays anything for holding, lending or locking coins. Coins are created only for mining work.</p></div>
<div class="card"><h3>No maysir</h3><p>Scripts see no randomness, prices or outside events, so no contract can pay out on chance.</p></div>
<div class="card"><h3>No gharar</h3><p>Every rule and byte format is published with test vectors, and a second implementation written from the text alone agrees with all of them.</p></div>
</div>
<p>This is not a fatwa and there is no Shariah board. The {link(ctx, p, 'library/shariah-rationale.html', 'Shariah rationale')} sets out the reasoning so scholars and the community can judge for themselves.</p>
</div>"""
    return [p]


def library_doc(ctx, d):
    p = Page(f"library/{d['slug']}.html", d["title"], "", nav="learn", desc=d["blurb"])
    toc = []
    body = md.render(d["text"], link=ctx["link_for"](p, d["src"]), toc=toc)
    links = "".join(f'<a class="l{lvl}" href="#{hid}">{md.inline(txt)}</a>' for lvl, hid, txt in toc if lvl in (2, 3))
    top = '<p class="to-top"><a href="#main">Back to top</a></p>'
    first, *rest = body.split("<h2 ")
    body = first + "".join(top + "<h2 " + part for part in rest) + (top if rest else "")
    p.body = (f'<div class="wrap body doc"><nav class="toc" aria-label="Contents">{links}</nav>'
              f'<article><p class="source">Copied from <code>{e(d["src"])}</code> at commit {e(ctx["commit"])}'
              f'{" plus uncommitted edits to this file" if d.get("dirty") else ""}. '
              f'Links to files that are not on this site are shown as plain text.</p>'
              f'{f"<details class=toc-m><summary>On this page</summary>{links}</details>" if links else ""}{body}</article></div>')
    return [p]


# ---- faq ------------------------------------------------------------------

def faq(ctx):
    p = Page("faq.html", "Questions", "", nav="faq", desc="Plain answers: is Rupaya live, can I buy it, is it halal, who controls it.")
    p.jsonld = [{"@context": "https://schema.org", "@type": "FAQPage", "mainEntity": [
        {"@type": "Question", "name": q, "acceptedAnswer": {"@type": "Answer", "text": a}}
        for q, a in faq_pairs(ctx["faq"])]}]
    toc = []
    body = md.render(ctx["faq"], link=ctx["link_for"](p), toc=toc)
    links = "".join(f'<a class="l{lvl}" href="#{hid}">{md.inline(txt)}</a>' for lvl, hid, txt in toc)
    p.body = head("Questions", "Plain answers", "The questions people ask most, answered without hedging.") + \
        f'<div class="wrap body doc"><nav class="toc" aria-label="Questions">{links}</nav><article class="faq">{body}</article></div>'
    return [p]


# ---- brand ----------------------------------------------------------------

BRAND_COLOURS = [("Rupaya indigo", "#231861"), ("Night", "#0F0B24"), ("Panel", "#1A1440"), ("Lavender", "#B9B0FF"), ("Ink", "#EFECFB"), ("Parchment", "#F5EEDF")]


def brand(ctx):
    p = Page("brand.html", "Brand", "", nav="brand", desc="The Rupaya mark and colours, free to use.")
    sw = "".join(f'<div class="swatch"><i style="background:{c}"></i><b>{e(n)}</b><code>{c}</code></div>' for n, c in BRAND_COLOURS)
    p.body = head("Brand", "The mark", "Anyone may use it to refer to Rupaya; using it implies no endorsement, because there is nobody to endorse.") + f"""
<div class="wrap body">
<div class="grid3 brand-marks">
<div class="card light-card">{art.mark(120)}<p><a href="{p.rel('brand/rupaya-mark.svg')}" download>rupaya-mark.svg</a> · on light</p></div>
<div class="card dark-card">{art.mark(120)}<p><a href="{p.rel('brand/rupaya-mark-light.svg')}" download>rupaya-mark-light.svg</a> · on dark</p></div>
<div class="card">{art.mark(40)} {art.mark(24)} {art.mark(16)}<p>White on dark backgrounds, Rupaya indigo on light ones.</p></div>
</div>
<h2>Colours</h2><div class="swatches">{sw}</div>
<h2>Type</h2><p>Headings, numbers and the RUPAYA wordmark use Barlow Semi Condensed in capitals; text uses Barlow; addresses and code use JetBrains Mono. All three are free under the SIL Open Font License and are served from this site, not a font service.</p>
<h2>Please don't</h2><ul><li>Show the mark next to a price, an exchange or a token sale.</li><li>Use it in a way that suggests the project endorses a person, product or company.</li></ul>
</div>"""
    return [p]


def brand_files():
    """Standalone SVGs of the mark for download: (path, svg)."""
    def standalone(ink):
        return (art.mark(256).replace('<svg class="mark"', '<svg xmlns="http://www.w3.org/2000/svg" class="mark"', 1)
                .replace("currentColor", ink) + "\n")
    return [("brand/rupaya-mark.svg", standalone("#231861")),
            ("brand/rupaya-mark-light.svg", standalone("#FFFFFF"))]


# ---- translated home pages --------------------------------------------------

def home_translated(ctx, lang):
    """A translated home page at <code>/index.html: the stage, checklist and gates in that language."""
    s, t = lang["strings"], ctx["tracker"]
    p = Page(f"{lang['code']}/index.html", lang["name"], "", nav="home", lang=lang["code"], direction=lang.get("dir", "ltr"))
    gates_open = sum(not g["task"]["done"] for g in ctx["gates"])
    rows = "".join(
        f'<li><span class="id">{task_link(p, g["id"])}</span><span class="what"><b>{e(s["gates"].get(g["id"], g["title"]))}</b></span>'
        f'<span class="pill {gate_state(g["task"])[0]}">{e(g["id"])}</span></li>' for g in ctx["gates"])
    p.body = f"""
<section class="hero"><div class="wrap"><div>
<h1>{e(s['tagline'])}</h1><p class="lede">{e(s['lede'])}</p>
<div class="cta"><a class="btn" href="{p.rel('index.html')}" lang="en" dir="ltr">{e(s['english'])}</a></div>
</div><div class="hero-art">{art.hero_star()}</div></div></section>
<section class="band"><div class="wrap">
<h2>{e(s['checklist_title'])}</h2>
<div class="ledger-head"><div class="ring-box">{art.ring(t['done'], t['total'])}<div class="pct">{gates_open}<small>{e(s['steps_left'])}</small></div></div>
<div class="big">{e(s['tasks_done'].format(done=t['done'], total=t['total']))}</div></div>
<ol class="ledger">{rows}</ol>
<p><a href="{p.rel('roadmap.html#launch')}">{e(s['read_more'])}</a></p>
</div></section>"""
    return [p]


def write_to(ctx, why):
    """' Write to <contact> <why>.' when the site has a contact, else nothing."""
    c = ctx["site"].get("contact")
    return f' Write to <a href="mailto:{e(c)}">{e(c)}</a> {e(why)}.' if c else ""


def not_found(ctx):
    p = Page("404.html", "Not found", "", nav=None, desc="This page is not on the Rupaya site, or this mirror is older than the link.")
    p.noindex = True
    p.body = head("404", "That page is not here", "It may have moved, or this mirror may be older than the link.") + \
        (f'<div class="wrap body"><p>Try <a href="index.html">the home page</a>, <a href="updates/index.html">the updates</a> or '
         f'<a href="roadmap.html">the roadmap</a>. Every page is linked from the menu at the top or the footer at the bottom.</p></div>')
    return [p]


def as_json(obj):
    return json.dumps(obj, indent=2, ensure_ascii=False)
