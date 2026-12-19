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
