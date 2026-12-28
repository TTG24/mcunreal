/* Small helpers of the page: menu, moving coast, comparison, map, launcher steps, large pictures. Nothing is stored and nothing is sent. */
(function () {
  'use strict';
  var $ = function (s, r) { return (r || document).querySelector(s); }, $$ = function (s, r) { return Array.prototype.slice.call((r || document).querySelectorAll(s)); };
  document.documentElement.classList.add('js');
  var calm = window.matchMedia('(prefers-reduced-motion: reduce)');

  // ---- menu on small screens
  var burger = $('.burger'), menu = $('#menu');
  if (burger) {
    var open = function (v) { burger.setAttribute('aria-expanded', v); menu.classList.toggle('open', v); };
    burger.addEventListener('click', function () { open(burger.getAttribute('aria-expanded') !== 'true'); });
    menu.addEventListener('click', function (e) { if (e.target.closest('a')) open(false); });
    document.addEventListener('keydown', function (e) { if (e.key === 'Escape' && menu.classList.contains('open')) { open(false); burger.focus(); } });
  }
  var bar = $('.bar'), hero = $('.hero');
  if (bar && hero) { var tint = function () { bar.classList.toggle('solid', window.scrollY > hero.offsetHeight * .6); }; window.addEventListener('scroll', tint, { passive: true }); tint(); }

  // ---- the coast
  var canvas = $('#coast'), clock = $('.clock');
  if (canvas && window.Coast) setTimeout(function () {
    var c = Coast.start(canvas, { time: 'evening', clock: 52, still: calm.matches, first: function () { canvas.classList.add('on'); } }); if (!c) return; clock.hidden = false;
    var hold = $('.hold', clock), stop = function (v) { c.pause(v); hold.setAttribute('aria-pressed', v); hold.setAttribute('aria-label', v ? 'Start the movement' : 'Stop the movement'); }; stop(calm.matches);
    clock.addEventListener('click', function (e) {
      var b = e.target.closest('button'); if (!b) return; if (b === hold) { stop(hold.getAttribute('aria-pressed') !== 'true'); return; }
      c.time(b.dataset.time, calm.matches); $$('[data-time]', clock).forEach(function (x) { x.setAttribute('aria-pressed', x === b); });
    });
    calm.addEventListener('change', function () { stop(calm.matches); });
  }, 30);

  // ---- the three looks: two handles, the nearer one follows the finger; the other one gives way
  $$('.compare').forEach(function (box) {
    var a = $('input.one', box), b = $('input.two', box), tags = $$('.tag', box), held = null;
    var show = function () { var x = +a.value, y = +b.value, w = box.clientWidth / 100; box.style.setProperty('--a', x + '%'); box.style.setProperty('--b', y + '%'); [x, y - x, 100 - y].forEach(function (part, i) { tags[i].classList.toggle('off', part * w < tags[i].offsetWidth + 14); }); };
    var put = function (r, v) { r.value = v; if (+a.value > +b.value) (r === a ? b : a).value = r.value; show(); };
    var at = function (e) { var q = box.getBoundingClientRect(); return Math.max(0, Math.min(100, (e.clientX - q.left) / q.width * 100)); };
    [a, b].forEach(function (r) { r.addEventListener('input', function () { put(r, r.value); }); });
    box.addEventListener('pointerdown', function (e) { if (e.button) return; var v = at(e), x = Math.abs(v - a.value), y = Math.abs(v - b.value); held = x < y || (x === y && v < +a.value) ? a : b; try { box.setPointerCapture(e.pointerId); } catch (_) { } put(held, v); });
    box.addEventListener('pointermove', function (e) { if (held) put(held, at(e)); });
    ['pointerup', 'pointercancel', 'lostpointercapture'].forEach(function (n) { box.addEventListener(n, function () { held = null; }); });
    window.addEventListener('resize', show); show();
  });

  // ---- the map: 257 x 257 chunks, every pixel one chunk
  var map = $('#map'), far = $('#far');
  if (map && far) {
    var g = map.getContext('2d'), N = 257, land = g.createImageData(N, N), H = function (x, z) { var n = Math.imul(x, 374761393) + Math.imul(z, 668265263) | 0; n = Math.imul(n ^ n >>> 13, 1274126177); return ((n ^ n >>> 16) >>> 0) / 4294967296; };
    var V = function (x, z) { var i = Math.floor(x), j = Math.floor(z), f = x - i, k = z - j; f = f * f * (3 - 2 * f); k = k * k * (3 - 2 * k); var a = H(i, j), b = H(i + 1, j), c = H(i, j + 1), d = H(i + 1, j + 1); return a + (b - a) * f + (c - a) * k + (a - b - c + d) * f * k; };
    var F = function (x, z) { return V(x, z) * .52 + V(x * 2.1 + 5, z * 2.1) * .28 + V(x * 4.4, z * 4.4 + 8) * .2; }, base = new Float32Array(N * N * 3);
    for (var z = 0; z < N; z++) for (var x = 0; x < N; x++) {
      var h = F(x / 46 + 3, z / 46 + 11), w = F(x / 30 + 70, z / 30 + 20), n = .93 + H(x, z) * .14, c = h < .40 ? [30, 66, 128] : h < .455 ? [44, 98, 158] : h < .475 ? [221, 200, 144] : h > .70 ? [238, 243, 250] : h > .64 ? [126, 132, 142] : w > .56 ? [47, 96, 62] : w < .38 ? [176, 158, 84] : [98, 146, 74], up = F(x / 46 + 3, (z - 1) / 46 + 11), s = h >= .455 ? 1 + Math.max(-.22, Math.min(.22, (h - up) * 9)) : 1;
      for (var q = 0; q < 3; q++) base[(z * N + x) * 3 + q] = c[q] * n * s;
    }
    var num = $('#farout b'), say = $('#farsay');
    var draw = function () {
      var d = +far.value, p = land.data;
      for (var z = 0, i = 0; z < N; z++) for (var x = 0; x < N; x++, i++) { var r = Math.hypot(x - 128, z - 128), on = r <= d + .3, k = on ? 1 : .20, o = i * 4, b = i * 3; p[o] = base[b] * k + (on ? 0 : 8); p[o + 1] = base[b + 1] * k + (on ? 0 : 13); p[o + 2] = base[b + 2] * k + (on ? 0 : 30); p[o + 3] = 255; if (Math.abs(r - 32) < .5 && (Math.floor(Math.atan2(z - 128, x - 128) * 12) & 1)) { p[o] = 255; p[o + 1] = 215; p[o + 2] = 143; } }
      g.putImageData(land, 0, 0); g.fillStyle = '#fff'; g.fillRect(127, 127, 3, 3);
      num.textContent = d; var t = d * d / 1024, area = d === 32 ? 'the most that Java offers' : d < 32 ? 'less than Java’s most, which is 32' : (t < 10 ? t.toFixed(1).replace('.0', '') : Math.round(t)) + ' times the area of 32 chunks'; say.textContent = (d * 16).toLocaleString('en') + ' blocks in every direction, ' + area + '.'; far.style.setProperty('--part', (d - 2) / 126 * 100 + '%');
    };
    far.addEventListener('input', draw); draw();
  }

  // ---- the steps of the launcher
  var tabs = $$('[role=tab]');
  if (tabs.length) {
    var pick = function (t, focus) { tabs.forEach(function (x) { var on = x === t; x.setAttribute('aria-selected', on); x.tabIndex = on ? 0 : -1; document.getElementById(x.getAttribute('aria-controls')).hidden = !on; }); if (focus) t.focus(); };
    tabs.forEach(function (t, i) {
      t.addEventListener('click', function () { pick(t); });
      t.addEventListener('keydown', function (e) { var k = { ArrowDown: i + 1, ArrowRight: i + 1, ArrowUp: i - 1, ArrowLeft: i - 1, Home: 0, End: tabs.length - 1 }[e.key]; if (k === undefined) return; e.preventDefault(); pick(tabs[(k + tabs.length) % tabs.length], true); });
    }); pick(tabs[0]);
  }

  // ---- large pictures
  var view = $('#viewer'), links = $$('.mosaic a'), at = 0;
  if (view && view.showModal) {
    var img = $('img', view), cap = $('figcaption', view), show = function (i) { at = (i + links.length) % links.length; var a = links[at], small = $('img', a); img.src = a.getAttribute('href'); img.alt = small.alt; cap.textContent = $('span', a).textContent + (a.closest('.b') ? ' (Fabulous test scene)' : ' (the game, normal look)'); };
    links.forEach(function (a, i) { a.addEventListener('click', function (e) { if (e.ctrlKey || e.metaKey || e.shiftKey) return; e.preventDefault(); show(i); view.showModal(); }); });
    $('.prev', view).addEventListener('click', function () { show(at - 1); }); $('.nextp', view).addEventListener('click', function () { show(at + 1); }); $('.close', view).addEventListener('click', function () { view.close(); });
    view.addEventListener('click', function (e) { if (e.target === view) view.close(); }); view.addEventListener('close', function () { links[at].focus(); });
    view.addEventListener('keydown', function (e) { if (e.key === 'ArrowLeft') show(at - 1); if (e.key === 'ArrowRight') show(at + 1); });
  }
}());

// The amber theme colour is the side bar of a link preview in chats; in the browser the page is dark.
(function () { var t = document.querySelector('meta[name="theme-color"]'); if (t) t.setAttribute("content", "#0b1126"); })();
