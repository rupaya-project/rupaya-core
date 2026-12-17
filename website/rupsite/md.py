"""A small, safe Markdown subset to HTML.

Covers what the repo's docs and the update posts use: headings, paragraphs, lists (two levels),
fenced code, blockquotes, pipe tables, rules, and inline code, bold, italic and links.
All text is escaped before any markup is added, so raw HTML in a source shows as text.

shortcut: no nested blockquotes, reference links or HTML passthrough; use a real Markdown
library if the docs ever need them.
"""
import html
import re

_SLUG_RE = re.compile(r"[^a-z0-9§]+")


def slugify(text):
    return _SLUG_RE.sub("-", text.lower()).strip("-") or "section"


def _safe_href(url, link):
    """Map a link target through `link` (for repo paths), and refuse script URLs."""
    url = url.strip()
    if re.match(r"(?i)^\s*(javascript|data|vbscript):", url):
        return None
    if link:
        return link(url)
    return url


def inline(text, link=None):
    """Escape text and add inline markup. `link(url)` may rewrite or drop (None) a target."""
    codes = []

    def stash_code(m):
        codes.append(html.escape(m.group(1)))
        return f"\x00{len(codes) - 1}\x00"

    text = re.sub(r"`([^`]+)`", stash_code, text)
    text = html.escape(text, quote=False)

    def do_link(m):
        label, url = m.group(1), html.unescape(m.group(2))
        href = _safe_href(url, link)
        if href is None:
            return label
        return f'<a href="{html.escape(href)}">{label}</a>'

    text = re.sub(r"!\[([^\]]*)\]\([^)]*\)", r"\1", text)  # images: keep the alt text only
    text = re.sub(r"\[([^\]]+)\]\(((?:[^()\s]|\([^()\s]*\))+)\)", do_link, text)
    text = re.sub(r"\*\*(.+?)\*\*", r"<strong>\1</strong>", text)
    text = re.sub(r"(?<![\w*])\*(?!\s)(.+?)(?<!\s)\*(?![\w*])", r"<em>\1</em>", text)
    text = re.sub(r"(?<![\w_])_(?!\s)(.+?)(?<!\s)_(?![\w_])", r"<em>\1</em>", text)
    return re.sub(r"\x00(\d+)\x00", lambda m: f"<code>{codes[int(m.group(1))]}</code>", text)


def _table(rows, link):
    # A pipe escaped as \| (often inside a code span) is cell text, not a column break.
    cells = [[c.strip().replace("\\|", "|") for c in re.split(r"(?<!\\)\|", r.strip().strip("|"))] for r in rows]
    head, body = cells[0], cells[2:]
    out = ["<div class=\"table-wrap\" tabindex=\"0\" role=\"region\" aria-label=\"Table, scrolls sideways on small screens\"><table><thead><tr>"]
    out += [f"<th>{inline(c, link)}</th>" for c in head]
    out.append("</tr></thead><tbody>")
    for r in body:
        out.append("<tr>" + "".join(f"<td>{inline(c, link)}</td>" for c in r) + "</tr>")
    out.append("</tbody></table></div>")
    return "".join(out)


_LIST_RE = re.compile(r"^(\s*)([-*]|\d+\.)\s+(.*)$")


def render(text, link=None, heading_offset=0, toc=None):
    """Markdown subset to HTML. Headings get ids; `toc` (a list) collects (level, id, text)."""
    lines = text.splitlines()
    out, i, used = [], 0, set()
    para = []

    def flush():
        if para:
            out.append(f"<p>{inline(' '.join(para), link)}</p>")
            para.clear()

    while i < len(lines):
        line = lines[i]
        if line.startswith("```"):
            flush()
            lang = line[3:].strip()
            body = []
            i += 1
            while i < len(lines) and not lines[i].startswith("```"):
                body.append(lines[i])
                i += 1
            cls = f' class="lang-{html.escape(lang)}"' if lang else ""
            out.append(f"<pre tabindex=\"0\" role=\"region\" aria-label=\"Code, scrolls sideways on small screens\"><code{cls}>{html.escape(chr(10).join(body))}</code></pre>")
            i += 1
            continue
        m = re.match(r"^(#{1,6})\s+(.*?)\s*#*\s*$", line)
        if m:
            flush()
            level = min(6, len(m.group(1)) + heading_offset)
            base = slugify(m.group(2))
            hid, n = base, 2
            while hid in used:
                hid, n = f"{base}-{n}", n + 1
            used.add(hid)
            if toc is not None:
                toc.append((level, hid, m.group(2)))
            out.append(f'<h{level} id="{hid}">{inline(m.group(2), link)}</h{level}>')
            i += 1
            continue
        if re.match(r"^\s*([-*_])(\s*\1){2,}\s*$", line):
            flush()
            out.append("<hr>")
            i += 1
            continue
        if line.lstrip().startswith("|") and i + 1 < len(lines) and re.match(r"^\s*\|?[\s:|-]+\|[\s:|-]*$", lines[i + 1]):
            flush()
            rows = []
            while i < len(lines) and lines[i].lstrip().startswith("|"):
                rows.append(lines[i])
                i += 1
            out.append(_table(rows, link))
            continue
        if line.startswith(">"):
            flush()
            quote = []
            while i < len(lines) and lines[i].startswith(">"):
                quote.append(lines[i][1:].lstrip())
                i += 1
            out.append(f"<blockquote>{render(chr(10).join(quote), link)}</blockquote>")
            continue
        m = _LIST_RE.match(line)
        if m and len(m.group(1)) < 2:
            flush()
            i = _list(lines, i, out, link)
            continue
        if not line.strip():
            flush()
            i += 1
            continue
        para.append(line.strip())
        i += 1
    flush()
    return "\n".join(out)


def _list(lines, i, out, link):
    """One list (with one level of nesting). Returns the index after it."""
    ordered = _LIST_RE.match(lines[i]).group(2)[0].isdigit()
    tag = "ol" if ordered else "ul"
    items = []  # [text, sub-items, blocks]; blocks are HTML after the text (fenced code, later text)
    while i < len(lines):
        m = _LIST_RE.match(lines[i])
        if not lines[i].strip():
            # A blank line stays inside the list only if the list goes on after it.
            j = i
            while j < len(lines) and not lines[j].strip():
                j += 1
            nxt = _LIST_RE.match(lines[j]) if j < len(lines) else None
            if items and j < len(lines) and (lines[j].startswith("  ") or (nxt and len(nxt.group(1)) < 2 and nxt.group(2)[0].isdigit() == ordered)):
                i = j
                continue
            break
        if items and lines[i].startswith("  ") and lines[i].lstrip().startswith("```"):
            ind = len(lines[i]) - len(lines[i].lstrip())
            lang = lines[i].strip()[3:].strip()
            body = []
            i += 1
            while i < len(lines) and not lines[i].lstrip().startswith("```"):
                body.append(lines[i][ind:] if lines[i][:ind].isspace() else lines[i].lstrip())
                i += 1
            cls = f' class="lang-{html.escape(lang)}"' if lang else ""
            items[-1][2].append(f"<pre tabindex=\"0\" role=\"region\" aria-label=\"Code, scrolls sideways on small screens\"><code{cls}>{html.escape(chr(10).join(body))}</code></pre>")
            i += 1
            continue
        if m and len(m.group(1)) < 2:
            if m.group(2)[0].isdigit() != ordered:
                break
            items.append([m.group(3), [], []])
            i += 1
        elif m and items:
            items[-1][1].append(lines[i].strip())
            i += 1
        elif lines[i].startswith("  ") and lines[i].strip() and items:
            if items[-1][2]:
                items[-1][2].append(f"<p>{inline(lines[i].strip(), link)}</p>")
            elif items[-1][1]:
                items[-1][1][-1] += " " + lines[i].strip()
            else:
                items[-1][0] += " " + lines[i].strip()
            i += 1
        else:
            break
    out.append(f"<{tag}>")
    for text, subs, blocks in items:
        sub = ""
        if subs:
            sub = "<ul>" + "".join(
                f"<li>{inline(_LIST_RE.match(s).group(3) if _LIST_RE.match(s) else s, link)}</li>"
                for s in subs) + "</ul>"
        out.append(f"<li>{inline(text, link)}{''.join(blocks)}{sub}</li>")
    out.append(f"</{tag}>")
    return i
