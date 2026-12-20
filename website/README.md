# Rupaya website

The public website for Rupaya (RUPX). It shows where the project stands (updates, the launch
checklist, the supply, the testnet, downloads, security) and reads its facts from this repo each
time it is built, so it cannot drift from the plan.

```bash
python3 build.py                                  # build into dist/
python3 -m http.server -d dist 8000               # preview at http://127.0.0.1:8000
python3 -I -m unittest discover -s tests          # run the checks
```

Python 3.9 or newer, standard library only. No npm, no packages, no CDN. The fonts (Barlow, Barlow Semi Condensed, JetBrains Mono; SIL OFL, licences beside them) live in `static/fonts/` as Latin subsets in WOFF2 (about 170 KB in all), made from the wallet's TTFs with `python3 -m fontTools.subset`, and are served from the site itself.

Two limits to know:

- The calculator check (`test_calculator_js_matches_python`) needs `node`. Without it the test is skipped and the run still says OK, so run it once on a machine that has node before a release.
- Every link is relative so the site works from a folder, a USB stick or an onion mirror. The one cost: `404.html` is only styled when the server shows it at the site root. Shown for a missing page deeper down, it appears unstyled but still readable.

## What it is not

- **Not a dependency of the network.** Nodes never contact any website (constitution,
  Principle I; spec FR-003). If this site is taken down, nothing about Rupaya changes.
- **Not live data.** Pages are static. Testnet and explorer numbers, when they appear, are
  snapshots from one node at build time, and the page says which node and when.
- **Not a place for prices.** There is no sale, no exchange and no price. The site never shows one.

## What is still empty, and why

| Page | Empty until | Task |
|---|---|---|
| Download | the first signed, reproducible release | T134 |
| Mirrors | the first release is mirrored on Tor, IPFS and BitTorrent | T134 |
| Testnet status and seed nodes | volunteers run seed nodes and the public testnet starts | T132 |
| Security: audit | an independent audit is commissioned and reports | T133 |
| Security: outside rebuilds | someone outside the team rebuilds a release | T131 |
| Translations (off) | translators and reviewers for the eight launch languages | none yet |

Each empty page says so on the page. Nothing is faked.

## Everyday jobs

- **Post an update:** add `content/updates/YYYY-MM-DD-short-name.md` with `title`, `date` and
  `summary` front matter, then build. `draft: true` hides it unless you build with `--drafts`.
- **Add a release, a mirror, an audit or a rebuild:** edit the file in `data/`. Its `_doc` field
  says what goes in. The build checks the shape and refuses bad data (a bad hash, fewer than two
  signers, a gate id that is not in `tasks.md`).
- **Refresh the testnet explorer** (blocks with their transactions, decoded from raw blocks): `python3 -I tools/snapshot.py --explorer --blocks 20 --source "the seed node, 158.220.94.41" --cli "ssh suaveleather sudo -u rupx /usr/local/bin/rupx-cli"`, then build. `--cli` may be a command that reaches the node over ssh.
- **Update testnet numbers:** `python3 tools/snapshot.py --source "who runs the node"` (add
  `--explorer` for recent blocks). It only asks the node read-only questions.
- **Turn a feature on or off:** `features` in `site.json`. `python3 build.py --all-features`
  previews every page.

`PLAN.md` has the full plan: pages, data, flags, publishing and what each future feature needs.

## Mirrors

Every link is relative, so `dist/` works from any folder, a USB stick, an onion service or an
IPFS gateway path. The output is the same bytes for the same commit (dates come from git, or
`SOURCE_DATE_EPOCH`), so two mirrors can compare their copies by hash. `tools/package.py` makes a
tarball and its `SHA256SUMS`. It refuses a site built from uncommitted files (pass `--allow-dirty` for a test copy), so a mirror only ever carries text that some commit contains.
