// The scroll-film prototype: the film at the top is a sequence of still frames (frames/frames.json says how
// many) drawn to a canvas by the scroll position; below it each section has one small effect of its own.
// No libraries. Everything still reads without this script, only the film stays dark.
(function () {
  'use strict';
  // the frames lie beside this script (site/film/frames/), whichever page loads it
  var FRAMES = new URL('frames/', document.currentScript.src).href;

  var reduce = window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  var finePointer = window.matchMedia('(pointer: fine)').matches;
  var root = document.documentElement;

  // --- language: one button flips between German and English, the choice is remembered
  document.querySelector('.lang').addEventListener('click', function () {
    var l = root.dataset.lang === 'de' ? 'en' : 'de';
    root.lang = root.dataset.lang = l;
    try { localStorage.setItem('mw4vr-lang', l); } catch (e) { /* storage blocked */ }
    words.forEach(function (w) { w.measure(); });
    onScroll();
  });

  // --- 1 · the scroll film
  var film = document.getElementById('film');
  var canvas = document.getElementById('film-canvas');
  var ctx = canvas.getContext('2d');
  var caps = Array.prototype.slice.call(film.querySelectorAll('.cap'));
  var fill = film.querySelector('.hud-fill');
  var num = film.querySelector('.hud-num');
  var loading = film.querySelector('.loading');
  var frames = [];
  var count = 0;
  var shown = '';
  var want = 0;
  var retro = 1; // 1: the look of 2002, 0: today
  var small = document.createElement('canvas'); // for the coarse pixels of 2002
  var sctx = small.getContext('2d');
  var clock = film.querySelector('.r-clock');
  var push = [0.2, 0.29]; // where the camera pushes through the canopy; frames.json says it exactly
  // some parts are not scrubbed: once reached they play by themselves in real time and stop on their
  // last picture; scrolling on goes to the next part (frames.json: play)
  var plays = []; // [{ from, to: 0..1 of the frames, rate: frames a second }]
  var zone = -1; // the played part we are in, -1: scrubbing
  var zoneT0 = 0; // when it started
  var zoneEnd = false; // it has reached its last picture
  var PLAY_VH = 1.4; // how many screens of scrolling a played part stays

  function frameUrl(man, n) {
    var s = String(n);
    while (s.length < (man.digits || 4)) s = '0' + s;
    return FRAMES + man.pattern.replace('{n}', s);
  }

  function sizeCanvas() {
    var dpr = Math.min(window.devicePixelRatio || 1, 2);
    canvas.width = Math.round(canvas.clientWidth * dpr);
    canvas.height = Math.round(canvas.clientHeight * dpr);
    shown = '';
    draw();
  }

  // the loaded frame nearest to the wanted one, so scrolling never shows black while frames still arrive
  function nearest(i) {
    for (var d = 0; d < count; d++) {
      if (frames[i - d] && frames[i - d].done) return i - d;
      if (frames[i + d] && frames[i + d].done) return i + d;
    }
    return -1;
  }

  function draw() {
    if (!count) return;
    var i = nearest(want);
    if (i < 0) return;
    // 2002: the picture in slightly coarse pixels, as a monitor of the time showed it; gone with --r
    var px = 1 + Math.round(retro);
    var key = i + '/' + px;
    if (key === shown) return;
    shown = key;
    var img = frames[i].img;
    var cw = canvas.width, ch = canvas.height;
    var s = Math.max(cw / img.naturalWidth, ch / img.naturalHeight); // cover
    var w = img.naturalWidth * s, h = img.naturalHeight * s;
    if (px === 1) {
      ctx.imageSmoothingEnabled = true;
      ctx.drawImage(img, (cw - w) / 2, (ch - h) / 2, w, h);
      return;
    }
    small.width = Math.ceil(cw / px);
    small.height = Math.ceil(ch / px);
    sctx.imageSmoothingEnabled = true;
    sctx.drawImage(img, (cw - w) / 2 / px, (ch - h) / 2 / px, w / px, h / px);
    ctx.imageSmoothingEnabled = false;
    ctx.drawImage(small, 0, 0, small.width * px, small.height * px);
  }

  function load(man) {
    count = man.count;
    if (man.marks && man.marks.push) push = man.marks.push;
    if (man.play && !reduce) plays = man.play;
    // coarse to fine: every 16th frame first, then the gaps, so the whole film scrubs early
    var order = [];
    var seen = {};
    [16, 8, 4, 2, 1].forEach(function (step) {
      for (var i = 0; i < count; i += step) if (!seen[i]) { seen[i] = 1; order.push(i); }
    });
    var done = 0;
    var next = 0;
    function one() {
      if (next >= order.length) return;
      var i = order[next++];
      var img = new Image();
      frames[i] = { img: img, done: false };
      img.onload = img.onerror = function () {
        frames[i].done = img.naturalWidth > 0;
        done++;
        loading.querySelector('.pct').textContent = Math.round((done / count) * 100);
        if (done === count) loading.classList.add('done');
        shown = '';
        draw();
        one();
      };
      img.src = frameUrl(man, i + 1);
    }
    for (var k = 0; k < 6; k++) one(); // six at a time
  }

  fetch(FRAMES + 'frames.json')
    .then(function (r) { return r.json(); })
    .then(load)
    .catch(function () { loading.textContent = 'frames/frames.json?'; });

  function filmProgress() {
    var r = film.getBoundingClientRect();
    var span = film.offsetHeight - window.innerHeight;
    return Math.min(1, Math.max(0, -r.top / span));
  }

  // --- 2 · words lit one after the other
  var words = Array.prototype.slice.call(document.querySelectorAll('.reveal-words')).map(function (p) {
    p.innerHTML = p.textContent.trim().split(/\s+/).map(function (w) { return '<span class="w">' + w + '</span> '; }).join('');
    var ws = p.querySelectorAll('.w');
    return {
      el: p,
      measure: function () {},
      update: function () {
        if (!p.offsetParent) return;
        var r = p.getBoundingClientRect();
        var vh = window.innerHeight;
        var t = reduce ? 1 : Math.min(1, Math.max(0, (vh * 0.85 - r.top) / (r.height + vh * 0.35)));
        var n = Math.round(t * ws.length);
        for (var i = 0; i < ws.length; i++) ws[i].classList.toggle('lit', i < n);
      }
    };
  });

  var ticking = false;
  function onScroll() {
    if (ticking) return;
    ticking = true;
    requestAnimationFrame(function () {
      ticking = false;
      var p = filmProgress();
      var q = p; // where we are in the film, 0..1 of its frames
      if (plays.length && count) {
        // the scroll way: scrubbed parts share it by their length, each played part gets PLAY_VH screens
        var span = film.offsetHeight - window.innerHeight;
        var stay = Math.min((PLAY_VH * window.innerHeight) / span, 0.6 / plays.length);
        var scrub = 1;
        plays.forEach(function (z) { scrub -= z.to - z.from; });
        var rest = 1 - stay * plays.length; // of the scroll way, for the scrubbed parts
        var at = 0; // scroll position where the part before ended
        var f = 0; // film position where the part before ended
        var now = -1;
        q = 1;
        for (var k = 0; k <= plays.length; k++) {
          var z = plays[k];
          var len = (((z ? z.from : 1) - f) / scrub) * rest; // the scrubbed part before z
          if (p < at + len || !z) { q = len > 0 ? f + ((p - at) / len) * ((z ? z.from : 1) - f) : f; break; }
          at += len;
          if (p < at + stay || (k === plays.length - 1 && z.to > 0.999)) { now = k; break; }
          at += stay;
          f = z.to;
        }
        if (now < 0) {
          zone = -1;
        } else {
          if (zone !== now) { zone = now; zoneT0 = performance.now(); zoneEnd = false; requestAnimationFrame(playing); }
          var zz = plays[now];
          q = zz.from + (((performance.now() - zoneT0) / 1000) * zz.rate) / (count - 1);
          if (q >= zz.to) { q = zz.to; zoneEnd = true; }
        }
        q = Math.min(1, Math.max(0, q));
      }
      want = Math.min(count - 1, Math.max(0, Math.round(q * (count - 1))));
      // the push through the canopy takes the page from 2002 to today
      retro = Math.min(1, Math.max(0, (push[1] - q) / (push[1] - push[0])));
      root.style.setProperty('--r', retro.toFixed(3));
      root.classList.toggle('today', retro < 0.05);
      draw();
      caps.forEach(function (c) {
        c.classList.toggle('on', q >= +c.dataset.from && q < +c.dataset.to);
      });
      fill.style.width = (p * 100).toFixed(1) + '%';
      num.textContent = String(Math.round(p * 100)).padStart(3, '0');
      words.forEach(function (w) { w.update(); });
    });
  }
  // the played shot: a frame clock while it runs, stopped at its last picture or when scrolled away
  function playing() {
    if (zone < 0) return;
    onScroll();
    if (!zoneEnd) requestAnimationFrame(playing);
  }
  window.addEventListener('scroll', onScroll, { passive: true });
  window.addEventListener('resize', function () { sizeCanvas(); onScroll(); });
  sizeCanvas();
  onScroll();

  // the clock in the title bar, as the game's menus show it
  function tick() {
    var d = new Date();
    clock.textContent = d.toLocaleTimeString('en-US') + ' ' + d.toLocaleDateString('en-US');
  }
  tick();
  setInterval(tick, 1000);

  // --- 3 · cards: the light follows the pointer, the card tilts a little
  document.querySelectorAll('.card').forEach(function (c) {
    c.addEventListener('pointermove', function (e) {
      var r = c.getBoundingClientRect();
      var x = (e.clientX - r.left) / r.width, y = (e.clientY - r.top) / r.height;
      c.style.setProperty('--mx', (x * 100).toFixed(1) + '%');
      c.style.setProperty('--my', (y * 100).toFixed(1) + '%');
      if (!reduce && finePointer) {
        c.style.setProperty('--ry', ((x - 0.5) * 7).toFixed(2) + 'deg');
        c.style.setProperty('--rx', ((0.5 - y) * 7).toFixed(2) + 'deg');
      }
    });
    c.addEventListener('pointerleave', function () {
      c.style.setProperty('--rx', '0deg');
      c.style.setProperty('--ry', '0deg');
    });
  });

  // --- 4 · before / after
  document.querySelectorAll('.compare').forEach(function (box) {
    var range = box.querySelector('input');
    range.addEventListener('input', function () { box.style.setProperty('--pos', range.value + '%'); });
  });

  // things that happen once when they come into view
  function onView(els, fn, margin) {
    if (!('IntersectionObserver' in window)) { els.forEach(fn); return; }
    var io = new IntersectionObserver(function (entries) {
      entries.forEach(function (en) {
        if (en.isIntersecting) { io.unobserve(en.target); fn(en.target); }
      });
    }, { rootMargin: margin || '0px 0px -15% 0px' });
    els.forEach(function (el) { io.observe(el); });
  }

  // --- 5 · counters
  function fmt(n, sep) {
    var s = String(Math.round(n));
    return sep ? s.replace(/\B(?=(\d{3})+(?!\d))/g, root.dataset.lang === 'de' ? '.' : ',') : s;
  }
  var counters = Array.prototype.slice.call(document.querySelectorAll('.count'));
  function setFinal(el) { el.textContent = (el.dataset.prefix || '') + fmt(+el.dataset.to, el.dataset.sep); }
  counters.forEach(function (el) { el.textContent = (el.dataset.prefix || '') + fmt(+(el.dataset.from || 0), el.dataset.sep); });
  onView(counters, function (el) {
    if (reduce) { setFinal(el); return; }
    var from = +(el.dataset.from || 0), to = +el.dataset.to, t0 = performance.now(), dur = 1600;
    (function step(now) {
      var t = Math.min(1, (now - t0) / dur);
      var e = 1 - Math.pow(1 - t, 3);
      el.textContent = (el.dataset.prefix || '') + fmt(from + (to - from) * e, el.dataset.sep);
      if (t < 1) requestAnimationFrame(step);
    })(t0);
  });
  document.querySelector('.lang').addEventListener('click', function () { counters.forEach(setFinal); });

  // --- 6 · video posters drift with the pointer
  if (!reduce && finePointer) {
    document.querySelectorAll('.video').forEach(function (v) {
      var img = v.querySelector('img');
      v.addEventListener('pointermove', function (e) {
        var r = v.getBoundingClientRect();
        var x = (e.clientX - r.left) / r.width - 0.5, y = (e.clientY - r.top) / r.height - 0.5;
        img.style.setProperty('--px', (-x * 22).toFixed(1) + 'px');
        img.style.setProperty('--py', (-y * 14).toFixed(1) + 'px');
      });
      v.addEventListener('pointerleave', function () {
        img.style.setProperty('--px', '0px');
        img.style.setProperty('--py', '0px');
      });
    });
  }

  // --- 7 · facts, line by line
  onView([document.querySelector('.syscheck')], function (dl) {
    Array.prototype.forEach.call(dl.children, function (row, i) {
      setTimeout(function () { row.classList.add('on'); }, reduce ? 0 : i * 180);
    });
  });

  // --- buttons pulled a little towards the pointer
  if (!reduce && finePointer) {
    document.querySelectorAll('.magnet').forEach(function (b) {
      b.addEventListener('pointermove', function (e) {
        var r = b.getBoundingClientRect();
        var x = e.clientX - r.left - r.width / 2, y = e.clientY - r.top - r.height / 2;
        b.style.transform = 'translate(' + (x * 0.25).toFixed(1) + 'px,' + (y * 0.35).toFixed(1) + 'px)';
      });
      b.addEventListener('pointerleave', function () { b.style.transform = ''; });
    });
  }
})();
