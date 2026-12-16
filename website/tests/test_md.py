import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
from rupsite.md import inline, render  # noqa: E402


class Markdown(unittest.TestCase):
    def test_raw_html_is_escaped(self):
        out = render("<script>alert(1)</script>\n\n**<b>x</b>**")
        self.assertNotIn("<script>", out)
        self.assertIn("&lt;script&gt;", out)
        self.assertIn("<strong>&lt;b&gt;x&lt;/b&gt;</strong>", out)

    def test_script_links_are_dropped(self):
        self.assertEqual(inline("[x](javascript:void)"), "x")
        self.assertEqual(inline("[x](JavaScript:void)"), "x")
        self.assertEqual(inline("[x](data:text/html,hi)"), "x")
        self.assertNotIn("onmouseover=\"", inline('[a](x"onmouseover="y)'))

    def test_link_rewrite_can_drop(self):
        self.assertEqual(inline("[spec](../SPEC.md)", link=lambda u: None), "spec")
        self.assertEqual(inline("[s](a.md)", link=lambda u: "b.html"), '<a href="b.html">s</a>')

    def test_code_is_literal(self):
        self.assertEqual(inline("`**x** <y>`"), "<code>**x** &lt;y&gt;</code>")
        out = render("```bash\nrupxd -testnet <x>\n```")
        self.assertIn('<pre><code class="lang-bash">rupxd -testnet &lt;x&gt;</code></pre>', out)

    def test_blocks(self):
        out = render("# T\n\n| a | b |\n|---|---|\n| 1 | `2` |\n\n- one\n  - sub\n- two\n\n1. x\n2. y\n\n> q\n\n---")
        for frag in ('<h1 id="t">T</h1>', "<th>a</th>", "<td><code>2</code></td>",
                     "<li>one<ul><li>sub</li></ul></li>", "<ol>", "<blockquote><p>q</p></blockquote>", "<hr>"):
            self.assertIn(frag, out)

    def test_heading_ids_are_unique(self):
        toc = []
        render("## A\n## A\n## §5.1 Issuance", toc=toc)
        self.assertEqual([h for _, h, _ in toc], ["a", "a-2", "§5-1-issuance"])


if __name__ == "__main__":
    unittest.main()
