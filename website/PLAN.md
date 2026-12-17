# Website plan

How the Rupaya website is built, what each part is for, and what every future feature needs to go
live. Read with `README.md` (how to run it) and the project constitution (what overrides it).

## 1. Purpose

Keep the public informed about where Rupaya stands, truthfully, until mainnet and after:

- what has been done and what is left before launch;
- the rules (supply, Shariah rationale, specification), in full;
- where to get the software and how to check it;
- how to take part (testnet, mirrors, translations, reports).

The measure of success: a stranger understands in ten seconds that Rupaya is not live yet, what
is left, and that nobody gets coins ahead of anyone else.

## 2. Rules the site follows

| Rule | Why | Enforced by |
|---|---|---|
| Never a dependency of the network | Constitution Principle I, spec FR-003 | Nothing in `src/` or `lib/` names the site |
| Facts read from the repo at build time, never typed twice | The site cannot drift from the plan | `facts.py`; `tests/test_build.py` compares the home page with `tasks.md` |
| Works with JavaScript off | Old phones, Tor Browser on "safest" | Scripts are `defer` extras; test checks every fact is in the HTML |
| Relative links only | Must work from IPFS, onion, `file://`, USB | Link checker in tests (0 broken, for every feature on its own) |
| No third-party requests | Privacy; no tracker can map readers | Tests fail on any external `src`, `@import` or URL in CSS/JS |
| Honest empty states | No fake hashes, peers or numbers | Each feature page has an empty state naming the task that fills it |
| No price, sale or yield talk | Shariah rules; there is no sale | Review checklist below |
| Same bytes for the same commit | Mirrors can compare copies by hash | Dates from git; `tools/package.py` is reproducible |

## 3. Architecture

```text
website/
  build.py            entry point: reads site.json, data/, content/ and the repo; writes dist/
  site.json           name, base URL (feed only), feature flags, library documents
  rupsite/facts.py    supply math (SPEC.md §5.1) and the tasks.md parser. Pure functions
  rupsite/md.py       safe Markdown subset (escapes all HTML)
  rupsite/art.py      SVG art made in code: mark, star, tile, supply chart, progress ring
  rupsite/layout.py   page shell: status strip, header, nav, footer
  rupsite/pages.py    one function per page
  static/             style.css (two themes), site.js (extras only)
  data/*.json         everything that changes without code: releases, mirrors, audit, ...
  content/updates/    the news posts, one Markdown file each
  tools/snapshot.py   fill testnet/explorer data from a node (read-only RPC)
  tools/package.py    reproducible tarball + SHA256SUMS for mirrors
  tests/              unittest: facts, Markdown, whole-site build, snapshot parsing
```

Read from the repo on every build: `specs/001-rupx-protocol-v1/tasks.md` (tracker),
`contrib/seeds/*.txt` (seed lists), the documents listed under `library` in `site.json`, and
git for the commit and dates.

## 4. Pages

| Page | Always | Shows | Source |
|---|---|---|---|
| Home | yes | stage, launch checklist, supply card, principles, latest updates | tasks.md, data/launch.json, posts |
| Updates + Atom feed | yes | dated posts | content/updates |
| Roadmap | yes | every phase and task, launch gates | tasks.md |
| Supply | yes | numbers, chart, calculator, milestones | SPEC §5.1 via facts.py |
| Testnet | flag `testnet` | status snapshot, parameters, join, seeds, what to report | data/testnet.json, data/network.json, contrib/seeds/testnet.txt |
| Download | flag `releases` | latest release, hashes, signers, verify, build from source | data/releases.json |
| Security | flag `security` | audit, fuzzing, outside rebuilds, how to report | data/security.json |
| Wallets | flag `wallets` | available and planned wallets | data/wallets.json |
| Mirrors | flag `mirrors` | known mirrors, run your own | data/mirrors.json |
| Learn + library | flag `library` | SPEC, constitution, Shariah rationale, guides, unchanged | the repo files |
| Explorer | flag `explorer` (off) | recent blocks from a snapshot | data/explorer.json |
| Translations | flag `translations` (off) | languages wanted and their status | data/translations.json |
| Questions | flag `faq` | plain answers | content/faq.md |
| Brand | flag `brand` | logo files, colours, type | rupsite/art.py, static/fonts |
| status.json | yes | machine-readable stage, counts, open tasks | build |

## 5. Future features, plumbed in

Each has its switch, its data file and its page today. Going live means adding data, not code.

| Feature | Flag | Goes live when | What to do |
|---|---|---|---|
| Testnet status | `testnet` (on) | T132 starts | volunteer runs `tools/snapshot.py --source "..."`, rebuild |
| Seed nodes list | `testnet` | seeds merged into `contrib/seeds/testnet.txt` | nothing: read from the repo |
| Releases | `releases` (on) | first signed release (T134) | add an entry to `data/releases.json` (two or more signers, SHA-256 per file) |
| Mirrors | `mirrors` (on) | first release mirrored | add onion/IPFS/torrent entries to `data/mirrors.json` |
| Audit report | `security` (on) | T133 reports | fill `audit` in `data/security.json`; put the PDF in `static/` or link it |
| Fuzz results | `security` | each campaign run (T126) | update `fuzzing.runs`; link `docs/fuzzing.md` when written |
| Outside rebuilds | `security` | T131 | append to `attestations` |
| Security contact | `security` | done: hello@rupaya.io | change `contact` in data/security.json and site.json |
| Explorer | `explorer` (off) | public chain exists | turn on; `tools/snapshot.py --explorer`; rebuild on a timer |
| Android wallet | `wallets` (on) | the app is built | change its `status` to `available`, add download to releases |
| Translations | `translations` (off) | translators found | turn on to list wanted languages; translated pages are a later step (section 8) |
| Launch stage text | always | each gate closes | automatic from tasks.md; wording in `data/launch.json` |
| Mainnet supply counter | always | mainnet starts | add `launched_height` snapshot to the supply chart (hook exists in `art.supply_chart`) |

## 6. Publishing

1. `python3 build.py && python3 -I -m unittest discover -s tests`.
2. `python3 tools/package.py` makes `release/rupaya-site-<commit>.tar.gz` and `SHA256SUMS`.
3. Sign `SHA256SUMS` with `contrib/release/rupx-sign`, as for a release.
4. Upload the same tarball to every host: the main domain, onion mirrors, IPFS (publish the CID
   on the Mirrors page), and a torrent alongside releases.

Hosting is not chosen yet. Any static host works; it must not add analytics or third-party
scripts. Recommended: two independent hosts plus one onion mirror from the first day.

## 7. Before each publish (review checklist)

- [ ] Tests pass; `python3 build.py --all-features` builds.
- [ ] No price, exchange, sale, return or "investment" wording.
- [ ] Each new update is dated, plain, and says what is not done as clearly as what is.
- [ ] Nothing claims a feature exists that a task still lists as open.

## 8. Later, in order

1. Hosting decision (owners). The contact is hello@rupaya.io.
2. Testnet launch: turn on snapshots; a short "join the testnet" update.
3. First release: releases, mirrors, signed site tarball.
4. Translations: per-language string files and `ar/`, `ur/` pages with `dir="rtl"`
   (the CSS already handles RTL); start with the home page and the launch checklist.
5. Audit report published in full.
6. Mainnet: supply counter from a node snapshot, explorer on.

## 9. Decisions made without the owners (change any of them)

- Python standard library generator, not a JavaScript framework: no supply chain to audit.
- `rupaya.io` as the feed's base URL (`site.json`).
- Two looks (light "paper", dark "night"); the reader's system picks, the header switch overrides.
- Updates posts written from the repo's history; owners should read them before publishing.
