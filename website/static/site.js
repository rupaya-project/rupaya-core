// Extras only. Every page works without this file.
(function () {
  var root = document.documentElement;
  root.classList.add("js");

  // Theme switch: system choice by default, the reader's choice once they press it.
  var KEY = "rupx-theme";
  var saved = null;
  try { saved = localStorage.getItem(KEY); } catch (e) {}
  if (saved === "paper" || saved === "night") root.setAttribute("data-theme", saved);
  var btn = document.querySelector(".theme");
  function current() {
    var t = root.getAttribute("data-theme");
    if (t) return t;
    return window.matchMedia && matchMedia("(prefers-color-scheme: dark)").matches ? "night" : "paper";
  }
  function label() {
    if (!btn) return;
    var next = current() === "night" ? "paper" : "night";
    btn.setAttribute("aria-label", next === "night" ? "Switch to dark theme" : "Switch to light theme");
    btn.textContent = next === "night" ? "☾" : "☀";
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
        F = BigInt(calc.dataset.bonus), C = BigInt(calc.dataset.coin), T = BigInt(calc.dataset.total);
    var input = document.getElementById("height"), out = document.getElementById("issued"),
        pct = document.getElementById("pct"), when = document.getElementById("when");
    var group = function (s) { return s.replace(/\B(?=(\d{3})+(?!\d))/g, ","); };
    var issued = function (h) { var n = h < M ? h : M; return n * S + (h >= M ? F : 0n); };
    var fmt = function (p) { return group((p / C).toString()) + "." + (p % C).toString().padStart(8, "0"); };
    var run = function () {
      var v = input.value.trim().replace(/[,_\s]/g, "");
      if (!/^\d{1,12}$/.test(v)) { out.textContent = "enter a block height, such as 262800"; pct.textContent = ""; when.textContent = ""; return; }
      var h = BigInt(v), p = issued(h);
      out.textContent = fmt(p) + " RUPX";
      pct.textContent = (Number(p * 1000000n / T) / 10000).toFixed(4) + "% of all coins that will ever exist";
      var days = Number(h) * 120 / 86400;
      when.textContent = h === 0n ? "the genesis block pays nothing" :
        "about " + (days < 2 ? Math.round(days * 24) + " hours" : days < 730 ? Math.round(days) + " days" : (days / 365.25).toFixed(1) + " years") + " after launch, at one block every two minutes";
    };
    input.addEventListener("input", run);
    run();
  }
})();
