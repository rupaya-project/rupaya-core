// Extras only. Every page works without this file.
(function () {
  var root = document.documentElement;
  root.classList.add("js");

  // Theme switch: Rupaya indigo by default, the reader's choice once they press it.
  var KEY = "rupx-theme";
  var saved = null;
  try { saved = localStorage.getItem(KEY); } catch (e) {}
  if (saved === "paper" || saved === "night") root.setAttribute("data-theme", saved);
  var btn = document.querySelector(".theme");
  var SVG = '<svg width="18" height="18" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" aria-hidden="true">';
  var MOON = SVG + '<path d="M20 14.5A8 8 0 0 1 9.5 4a8 8 0 1 0 10.5 10.5z"/></svg>';
  var SUN = SVG + '<circle cx="12" cy="12" r="4"/><path d="M12 2v2M12 20v2M4.9 4.9l1.4 1.4M17.7 17.7l1.4 1.4M2 12h2M20 12h2M4.9 19.1l1.4-1.4M17.7 6.3l1.4-1.4"/></svg>';
  function current() {
    var t = root.getAttribute("data-theme");
    return t || "night";
  }
  function label() {
    if (!btn) return;
    var next = current() === "night" ? "paper" : "night";
    btn.setAttribute("aria-label", next === "night" ? "Switch to dark theme" : "Switch to light theme");
    btn.innerHTML = next === "night" ? MOON : SUN;
  }
  if (btn) {
    label();
    btn.addEventListener("click", function () {
      var next = current() === "night" ? "paper" : "night";
      root.setAttribute("data-theme", next);
      try { localStorage.setItem(KEY, next); } catch (e) {}
      label();
    });
  }

  // Phone menu: the button shows and hides the links; Escape or following a link closes it.
  var top = document.querySelector(".top"), menu = document.querySelector(".menu");
  if (top && menu) {
    var setOpen = function (on) { top.classList.toggle("open", on); menu.setAttribute("aria-expanded", on ? "true" : "false"); };
    menu.addEventListener("click", function () { setOpen(!top.classList.contains("open")); });
    document.addEventListener("keydown", function (ev) { if (ev.key === "Escape" && top.classList.contains("open")) { setOpen(false); menu.focus(); } });
    top.querySelectorAll("nav.main a").forEach(function (a) { a.addEventListener("click", function () { setOpen(false); }); });
  }

  // Ledger rows settle in one by one when they scroll into view.
  // Only lists below the fold wait; nothing already on screen is ever hidden.
  var ledgers = document.querySelectorAll(".ledger");
  if ("IntersectionObserver" in window) {
    var io = new IntersectionObserver(function (es) {
      es.forEach(function (e) {
        if (!e.isIntersecting) return;
        e.target.querySelectorAll("li").forEach(function (li, i) { li.style.transitionDelay = (i * 60) + "ms"; });
        e.target.classList.remove("pending");
        io.unobserve(e.target);
      });
    }, { threshold: 0.15 });
    ledgers.forEach(function (l) {
      if (l.getBoundingClientRect().top > window.innerHeight) { l.classList.add("pending"); io.observe(l); }
    });
  }

  // Supply calculator. Constants come from the page (written by build.py from SPEC.md §5.1).
  var calc = document.getElementById("calc");
  if (calc && typeof BigInt === "function") {
    var M = BigInt(calc.dataset.mint), S = BigInt(calc.dataset.subsidy),
        F = BigInt(calc.dataset.bonus), C = BigInt(calc.dataset.coin), T = BigInt(calc.dataset.total),
        B = Number(calc.dataset.block);
    var input = document.getElementById("height"), out = document.getElementById("issued"),
        pct = document.getElementById("pct"), when = document.getElementById("when");
    var group = function (s) { return s.replace(/\B(?=(\d{3})+(?!\d))/g, ","); };
    var issued = function (h) { var n = h < M ? h : M; return n * S + (h >= M ? F : 0n); };
    var fmt = function (p) { return group((p / C).toString()) + "." + (p % C).toString().padStart(8, "0"); };
    var unit = function (n, w) { return n + " " + w + (n === 1 ? "" : "s"); };
    var run = function () {
      var v = input.value.trim().replace(/[,_\s]/g, "");
      if (!/^\d{1,12}$/.test(v)) { out.textContent = "enter a block height of up to 12 digits, such as 262800"; pct.textContent = ""; when.textContent = ""; return; }
      var h = BigInt(v), p = issued(h);
      out.textContent = fmt(p) + " RUPX";
      pct.textContent = (Number(p * 1000000n / T) / 10000).toFixed(4) + "% of all coins that will ever exist";
      var days = Number(h) * B / 86400;
      when.textContent = h === 0n ? "the genesis block pays nothing" :
        "about " + (days * 24 < 1 ? Math.round(days * 1440) + " minutes" : days < 2 ? unit(Math.round(days * 24), "hour") : days < 730 ? unit(Math.round(days), "day") : group((days / 365.25).toFixed(1)) + " years") + " after launch, at one block every " + B / 60 + " minutes";
    };
    input.addEventListener("input", run);
    run();
  }
})();

/* Explorer: a link to a block or transaction inside a closed block opens it first. */
(function () {
  var open = function () {
    var t = location.hash.length > 1 && document.getElementById(decodeURIComponent(location.hash.slice(1)));
    for (var d = t && t.closest ? t.closest("details") : null; d; d = d.parentElement && d.parentElement.closest("details")) d.open = true;
    if (t) t.scrollIntoView();
  };
  window.addEventListener("hashchange", open);
  open();
})();

/* Explorer live feed: the seed node publishes the same JSON as the build-time snapshot every minute.
   Built with textContent only, so nothing in the feed can become markup. On any error the page keeps
   what it shows (the snapshot from the build), so mirrors and offline copies still work. */
(function () {
  var box = document.querySelector(".blocks[data-feed]");
  if (!box || !window.fetch || typeof BigInt !== "function") return;
  var note = document.getElementById("snapnote"), url = box.getAttribute("data-feed"), last = "";
  var HEX = /^[0-9a-f]{64}$/;
  function el(tag, cls, text) {
    var n = document.createElement(tag);
    if (cls) n.className = cls;
    if (text != null) n.textContent = String(text);
    for (var i = 3; i < arguments.length; i++) if (arguments[i]) n.appendChild(arguments[i]);
    return n;
  }
  function num(n) { return Number(n).toLocaleString("en-US"); }
  function rupx(p) { p = BigInt(p); return num((p / 100000000n).toString()) + "." + (p % 100000000n).toString().padStart(8, "0"); }
  function datum(h) {
    var s = "";
    for (var i = 0; i + 1 < h.length; i += 2) { var c = parseInt(h.substr(i, 2), 16); if (c < 32 || c > 126) return h; s += String.fromCharCode(c); }
    return s || h;
  }
  function txid(id, known) {
    var c = el("code", "addr");
    if (known[id]) { var a = el("a", null, id); a.href = "#tx-" + id; c.appendChild(a); } else c.textContent = id;
    return c;
  }
  function tx(t, known) {
    var ins = el("ul"), outs = el("ul"), meta = el("p", "meta", null, el("span", null, num(t.size) + " bytes"));
    if (t.coinbase) ins.appendChild(el("li", "mint", "New coins from mining. No inputs."));
    else t.inputs.forEach(function (i) { ins.appendChild(el("li", null, null, txid(i.txid, known), el("span", "kind", "output " + i.index))); });
    t.outputs.forEach(function (o) {
      outs.appendChild(el("li", null, null, o.type !== "data" ? el("span", "amt num", rupx(o.amount)) : null, el("span", "kind", o.type),
        o.address ? el("code", "addr", o.address) : el("span", "datum", datum(o.data || ""))));
    });
    if (!t.coinbase) {
      var f = el("span", null, "fee ");
      if (t.fee != null) f.appendChild(el("b", "num", rupx(t.fee)));
      else { f.appendChild(el("b", null, "not shown")); f.title = "The spent output is in a block older than this view, so the fee cannot be worked out here."; }
      meta.appendChild(f);
    }
    var h4 = el("h4", null, "Transaction ");
    if (t.coinbase) h4.appendChild(el("span", "tag", "coinbase"));
    var a = el("article", "tx", null, el("header", null, null, h4, el("code", "addr", t.txid), meta),
      el("div", "io", null, el("div", null, null, el("h5", null, "Spends"), ins), el("div", null, null, el("h5", null, "Pays"), outs)));
    a.id = "tx-" + t.txid;
    return a;
  }
  function render(s) {
    var open = {}, known = {}, hashes = {};
    box.querySelectorAll("details.blk").forEach(function (d) { open[d.id] = d.open; });
    s.blocks.forEach(function (b) { hashes[b.hash] = 1; b.transactions.forEach(function (t) { known[t.txid] = 1; }); });
    var frag = document.createDocumentFragment();
    s.blocks.forEach(function (b, n) {
      var d = el("details", "blk"), prev = el("code", "addr");
      d.id = "block-" + b.hash;
      d.open = d.id in open ? open[d.id] : n === 0;
      if (hashes[b.prev]) { var a = el("a", null, b.prev); a.href = "#block-" + b.prev; prev.appendChild(a); } else prev.textContent = b.prev;
      d.appendChild(el("summary", null, null, el("span", "h num", num(b.height)),
        el("span", "t", null, el("b", null, "Block " + num(b.height)), el("span", null, b.time)),
        el("span", "c num", b.txs + (b.txs === 1 ? " transaction" : " transactions"))));
      d.appendChild(el("dl", "bmeta", null,
        el("div", null, null, el("dt", null, "Hash"), el("dd", null, null, el("code", "addr", b.hash))),
        el("div", null, null, el("dt", null, "Previous"), el("dd", null, null, prev)),
        el("div", null, null, el("dt", null, "Size"), el("dd", "num", num(b.size) + " bytes"))));
      b.transactions.forEach(function (t) { d.appendChild(tx(t, known)); });
      if (b.transactions.length < b.txs) d.appendChild(el("p", "source", "Showing " + b.transactions.length + " of " + b.txs + " transactions."));
      frag.appendChild(d);
    });
    box.replaceChildren(frag);
    if (note) {
      note.replaceChildren(el("b", null, "Live from one node."), document.createTextNode(" Network "), el("b", null, s.network),
        document.createTextNode(", tip at height "), el("span", "num", num(s.blocks[0].height)),
        document.createTextNode(", read " + s.time + " from " + s.source + ". It refreshes every 30 seconds. Test coins have no value. Your own node is the authority: "),
        el("code", null, "rupx-cli getinfo"), document.createTextNode("."));
    }
  }
  function ok(s) {
    return s && s.network === "testnet" && Array.isArray(s.blocks) && s.blocks.length > 0 &&
      s.blocks.every(function (b) { return HEX.test(b.hash) && HEX.test(b.prev) && Array.isArray(b.transactions) &&
        b.transactions.every(function (t) { return HEX.test(t.txid); }); });
  }
  function poll() {
    if (document.hidden) return;
    fetch(url, { cache: "no-store" }).then(function (r) { return r.ok ? r.json() : null; }).then(function (j) {
      var s = j && j.snapshot;
      if (!ok(s) || s.blocks[0].hash + s.time === last) return;
      last = s.blocks[0].hash + s.time;
      render(s);
    }).catch(function () {});
  }
  poll();
  setInterval(poll, 30000);
  document.addEventListener("visibilitychange", poll);
})();
