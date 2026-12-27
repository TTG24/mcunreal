/* The moving coast on the first screen: a small landscape of blocks, made up here from noise and drawn with WebGL 2.
   No picture, model or texture is loaded for it. It stands still when nobody looks at it or when less movement is wished for. */
(function () {
  'use strict';

  // ---- the times of day: colours of the sky, the light and the shade; where the light comes from; how much the lamps matter
  var TIMES = {
    morning: { top: '3f78b8', low: 'ffd6a8', sun: 'ffd9a4', power: 1.45, shade: '8ea6cf', fill: .66, dir: [-.62, .34, -.42], night: .12, stars: 0 },
    noon:    { top: '2f7fd0', low: 'cfe8f6', sun: 'fff4dc', power: 1.65, shade: '9cc0ea', fill: .72, dir: [-.45, .85, .42], night: 0, stars: 0 },
    evening: { top: '25397f', low: 'ff9c5e', sun: 'ff9448', power: 1.5, shade: '8580c0', fill: .74, dir: [-.40, .21, -.88], night: .74, stars: .2 },
    night:   { top: '060a1c', low: '223463', sun: '9fbcff', power: .42, shade: '3a5196', fill: .52, dir: [-.42, .52, -.70], night: 1, stars: 1 }
  };
  var ORDER = ['morning', 'noon', 'evening', 'night'];
  function lin(hex) { var n = parseInt(hex, 16); return [n >> 16, n >> 8 & 255, n & 255].map(function (v) { return Math.pow(v / 255, 2.2); }); }
  ORDER.forEach(function (k) { var t = TIMES[k]; t.v = [].concat(lin(t.top), lin(t.low), lin(t.sun).map(function (c) { return c * t.power; }), lin(t.shade).map(function (c) { return c * t.fill; }), t.dir, [t.night, t.stars]); });

  // ---- blocks: colour and how strongly they shine at night
  var M = { grassA: 1, grassB: 2, grassC: 3, soil: 4, rockA: 5, rockB: 6, snow: 7, sand: 8, trunk: 9, leafA: 10, leafB: 11, pine: 12, gold: 13, plank: 14, plankB: 15, roof: 16, roofB: 17, window: 18, lamp: 19, white: 20, red: 21, cloud: 22, rust: 23, dark: 24 };
  var INK = ['000000', '5f9447', '6c9f4b', '527f41', '7c5a3d', '7d828c', '696e79', 'eff4fb', 'd9c48c', '5a4230', '3f7a3a', '4c8a41', '27584a', 'd99a35', 'a97a4c', '94683f', '355277', '2b4566', 'ffb95a', 'ffbd5c', 'efe9dc', 'c2493d', 'ffffff', 'c4662f', '2d3340'];
  var SHINE = { 18: 1.25, 19: 1.9 };

  // ---- noise, always the same landscape
  function hash(x, z) { var n = Math.imul(x | 0, 374761393) + Math.imul(z | 0, 668265263) | 0; n = Math.imul(n ^ n >>> 13, 1274126177); return ((n ^ n >>> 16) >>> 0) / 4294967296; }
  function noise(x, z) { var i = Math.floor(x), j = Math.floor(z), f = x - i, g = z - j; f = f * f * (3 - 2 * f); g = g * g * (3 - 2 * g); var a = hash(i, j), b = hash(i + 1, j), c = hash(i, j + 1), d = hash(i + 1, j + 1); return a + (b - a) * f + (c - a) * g + (a - b - c + d) * f * g; }
  function fbm(x, z) { return noise(x, z) * .55 + noise(x * 2.1 + 7, z * 2.1 + 3) * .29 + noise(x * 4.3 + 1, z * 4.3 + 9) * .16; }
  function ramp(a, b, v) { v = Math.min(1, Math.max(0, (v - a) / (b - a))); return v * v * (3 - 2 * v); }

  var SEA = 5, HOUSE = { x: 31, z: -46 };
  function height(x, z) {
    var n = fbm(x * .035 + 40, z * .035 + 12), m = fbm(x * .011 + 5, z * .011 + 31), h = 1 + n * 3;
    h += ramp(-9, -40, x + (n - .5) * 22 + z * .10) * (7 + 17 * m + 5 * n) * ramp(-125, -70, z);                    // the hill on the left
    h += ramp(12, 24, x + (n - .5) * 12 - ramp(-18, -30, z) * 60) * (5.5 + 3 * n + ramp(40, 95, x) * 20 * m);         // the shore with the houses
    var d = Math.hypot((x - HOUSE.x) / 1.25, z - HOUSE.z) + (n - .5) * 9; h += ramp(19, 8, d) * 7.5;                   // the cape
    d = Math.hypot(x + 24, (z + 92) * 1.3) + (n - .5) * 14; h += ramp(20, 5, d) * 8;                                   // islands
    d = Math.hypot(x - 12, (z + 128) * 1.6) + (n - .5) * 14; h += ramp(22, 6, d) * 7;
    h += ramp(-112, -210, z + (m - .5) * 60) * ramp(26, 120, Math.abs(x - 6) + (m - .5) * 50) * (16 + 78 * m * m + 14 * n);   // mountains behind
    h += ramp(95, 190, Math.abs(x)) * (6 + 34 * m);
    return Math.max(0, h);
  }

  // ---- building: a box of blocks near by, larger steps far away
  function build(small) {
    var W = small ? 128 : 208, H = 64, Z0 = small ? -120 : -150, Z1 = 44, D = Z1 - Z0, X0 = -W / 2 + (small ? 12 : 0), vol = new Uint8Array(W * H * D), ground = new Uint8Array(W * D), lamps = [];
    function at(x, y, z) { x -= X0; z -= Z0; return x < 0 || x >= W || z < 0 || z >= D || y >= H ? 0 : y < 0 ? 1 : vol[x + W * (z + D * y)]; }
    function set(x, y, z, m) { x -= X0; z -= Z0; if (x >= 0 && x < W && z >= 0 && z < D && y >= 0 && y < H) vol[x + W * (z + D * y)] = m; }
    function top(x, z) { return ground[x - X0 + W * (z - Z0)] || 0; }
    function box(x, y, z, w, h, d, m) { for (var i = 0; i < w; i++) for (var j = 0; j < h; j++) for (var k = 0; k < d; k++) set(x + i, y + j, z + k, m); }
    var x, y, z, i, k;
    for (z = Z0; z < Z1; z++) for (x = X0; x < X0 + W; x++) ground[x - X0 + W * (z - Z0)] = Math.min(H - 14, Math.round(height(x, z)));
    function flat(cx, cz, r, h) { for (var a = -r; a <= r; a++) for (var b = -r; b <= r; b++) if (cx + a >= X0 && cx + a < X0 + W) ground[cx + a - X0 + W * (cz + b - Z0)] = h; }
    var homes = [[24, 12, 0], [36, 2, 1], [47, 14, 0], [40, -15, 1], [55, -4, 0], [-37, 6, 1], [-50, -20, 0]].filter(function (h) { return h[0] - 6 > X0 && h[0] + 8 < X0 + W; });
    homes.forEach(function (h) { h[3] = Math.max(SEA + 2, top(h[0], h[1])); flat(h[0] + 2, h[1] + 2, 5, h[3]); });
    flat(HOUSE.x, HOUSE.z, 5, 13);
    for (z = Z0; z < Z1; z++) for (x = X0; x < X0 + W; x++) {
      var h = top(x, z), e = Math.max(Math.abs(h - (x > X0 ? top(x - 1, z) : h)), Math.abs(h - (x < X0 + W - 1 ? top(x + 1, z) : h)), Math.abs(h - (z < Z1 - 1 ? top(x, z + 1) : h))), n = hash(x, z), p = noise(x * .12, z * .12);
      for (y = 0; y < h; y++) set(x, y, z, y < h - 4 || e > 3 ? n + hash(y, x) > 1 ? M.rockA : M.rockB : h <= SEA + 1 ? M.sand : y < h - 1 ? M.soil : p > .62 ? M.grassB : n > .8 ? M.grassC : M.grassA);
      if (h > 40 + n * 5) set(x, h - 1, z, M.snow);
    }
    // the lighthouse: white and red, with a dark cap
    var lx = HOUSE.x, lz = HOUSE.z, b0 = 13;
    for (y = 0; y < 23; y++) { var r = y < 3 ? 3.6 : y < 14 ? 2.6 : 2.2; for (i = -4; i <= 4; i++) for (k = -4; k <= 4; k++) if (Math.hypot(i, k) <= r) set(lx + i, b0 + y, lz + k, y < 3 ? M.rockA : (y - 3) / 4 & 1 ? M.red : M.white); }
    box(lx - 3, b0 + 23, lz - 3, 7, 1, 7, M.dark); box(lx - 1, b0 + 24, lz - 1, 3, 3, 3, M.lamp); box(lx - 2, b0 + 27, lz - 2, 5, 1, 5, M.dark); box(lx - 1, b0 + 28, lz - 1, 3, 1, 3, M.red);
    set(lx, b0 + 1, lz + 3, M.window); set(lx, b0 + 12, lz + 2, M.window); lamps.push([lx, b0 + 1, lz + 5]);
    homes.forEach(function (q) {
      var hx = q[0], hz = q[1], g = q[3], w = 6, d = 5, m = q[2] ? M.plankB : M.plank, c = q[2] ? M.roof : M.rust;
      box(hx - 1, g, hz - 1, w + 2, 1, d + 2, M.rockA); box(hx, g + 1, hz, w, 4, d, m);
      for (var s = 0; s < 4; s++) box(hx - 1 + s, g + 5 + s, hz - 1, w + 2 - 2 * s, 1, d + 2, c);
      [[1, d - 1], [4, d - 1]].forEach(function (v) { box(hx + v[0], g + 2, hz + v[1], 1, 2, 1, M.window); }); set(hx, g + 3, hz + 2, M.window); set(hx + w - 1, g + 3, hz + 2, M.window); box(hx + w - 2, g + 5, hz + 1, 1, 5, 1, M.rockB);
      lamps.push([hx + 3, g + 3, hz + d + 1]); if (hx > 0) { box(hx - 4, g, hz + 4, 1, 4, 1, M.trunk); set(hx - 4, g + 4, hz + 4, M.lamp); lamps.push([hx - 4, g + 4, hz + 4]); }
    });
    // a jetty with two lamps
    var jz = 20; for (x = 9; x < 24; x++) { set(x, SEA + 1, jz, M.plank); set(x, SEA + 1, jz + 1, M.plankB); if (x % 4 === 1) box(x, 0, jz, 1, SEA + 1, 1, M.trunk); }
    [9, 17].forEach(function (a) { box(a, SEA + 2, jz, 1, 2, 1, M.trunk); set(a, SEA + 4, jz, M.lamp); lamps.push([a, SEA + 4, jz]); });
    // trees
    for (z = Z0 + 4; z < 38; z += 5) for (x = X0 + 4; x < X0 + W - 4; x += 5) {
      var tx = x + Math.floor(hash(x, z + 900) * 4), tz = z + Math.floor(hash(x + 900, z) * 4), g = top(tx, tz), wood = fbm(tx * .03 + 80, tz * .03);
      if (g < SEA + 2 || g > 38 || hash(tx, tz) > ramp(.36, .66, wood) * .95 + .05 || Math.hypot(tx - lx, tz - lz) < 8 || homes.some(function (q) { return Math.abs(tx - q[0] - 3) < 8 && Math.abs(tz - q[1] - 2) < 7; }) || (tz > 22 && Math.abs(tx) < 20)) continue;
      var kind = hash(tx + 31, tz + 17), pine = g > 18 || kind < .3, tall = 4 + Math.floor(kind * 3), l = kind > .86 ? M.gold : kind > .80 ? M.rust : kind > .55 ? M.leafB : M.leafA; box(tx, g, tz, 1, tall, 1, M.trunk);
      if (pine) for (y = 0; y < 8; y++) { var pr = y === 7 ? 0 : (7 - y) * .36 + (y & 1 ? .2 : .9); for (i = -3; i <= 3; i++) for (k = -3; k <= 3; k++) if (Math.abs(i) + Math.abs(k) <= pr + .4) set(tx + i, g + 2 + y, tz + k, M.pine); }
      else for (y = -2; y <= 2; y++) for (i = -3; i <= 3; i++) for (k = -3; k <= 3; k++) if (Math.hypot(i, y * 1.25, k) < 2.75 + (hash(tx + i * 7 + y, tz + k * 5) - .5)) set(tx + i, g + tall + 1 + y, tz + k, l);
    }

    // faces: only those that can be seen from the water in front
    var cap = small ? 130000 : 260000, buf = new ArrayBuffer(cap * 48), I16 = new Int16Array(buf), U8 = new Uint8Array(buf), quads = 0, flip = new Uint8Array(cap);
    function vert(q, c, p, dir, mat, ao, lamp, vary) { var o = (q * 4 + c) * 12; I16[o >> 1] = p[0]; I16[(o >> 1) + 1] = p[1]; I16[(o >> 1) + 2] = p[2]; U8[o + 6] = dir; U8[o + 7] = mat; U8[o + 8] = ao; U8[o + 9] = lamp; U8[o + 10] = vary; }
    function quad(f, pts, m, ao, lamp, vary) { if (quads >= cap) return; for (var c = 0; c < 4; c++) vert(quads, c, pts[c], f, m, ao[c] * 85, lamp, vary); quads++; }
    var FACE = [[[0, 1, 0], [1, 0, 0], [0, 0, 1]], [[0, -1, 0], [1, 0, 0], [0, 0, 1]], [[1, 0, 0], [0, 0, 1], [0, 1, 0]], [[-1, 0, 0], [0, 0, 1], [0, 1, 0]], [[0, 0, 1], [1, 0, 0], [0, 1, 0]]], OPEN = [3, 3, 3, 3], LOW = [1, 1, 3, 3];
    function near(p, n) { var s = 0; for (var i = 0; i < lamps.length; i++) { var a = lamps[i][0] + .5 - p[0], b = lamps[i][1] + .5 - p[1], c = lamps[i][2] + .5 - p[2], d = Math.sqrt(a * a + b * b + c * c); if (d < 13) { var f = 1 - d / 13; s += f * f * (.3 + .7 * Math.max(0, (a * n[0] + b * n[1] + c * n[2]) / (d + .01))); } } return Math.min(255, s * 235); }
    function face(x, y, z, f, mat) {
      if (quads >= cap) return; var n = FACE[f][0], u = FACE[f][1], v = FACE[f][2], ao = [], vary = Math.floor(hash(x * 3 + y * 131, z * 7 + f) * 255), bx = x + n[0], by = y + n[1], bz = z + n[2];
      for (var c = 0; c < 4; c++) {
        var cu = c & 1, cv = c >> 1, su = cu ? 1 : -1, sv = cv ? 1 : -1, a = at(bx + u[0] * su, by + u[1] * su, bz + u[2] * su) ? 1 : 0, b = at(bx + v[0] * sv, by + v[1] * sv, bz + v[2] * sv) ? 1 : 0, e = at(bx + u[0] * su + v[0] * sv, by + u[1] * su + v[1] * sv, bz + u[2] * su + v[2] * sv) ? 1 : 0;
        ao[c] = a && b ? 0 : 3 - a - b - e; var p = [x + (n[0] > 0 ? 1 : 0) + u[0] * cu + v[0] * cv, y + (n[1] > 0 ? 1 : 0) + u[1] * cu + v[1] * cv, z + (n[2] > 0 ? 1 : 0) + u[2] * cu + v[2] * cv];
        vert(quads, c, p, f, mat, ao[c] * 85, near(p, n), vary);
      }
      flip[quads++] = ao[0] + ao[3] > ao[1] + ao[2] ? 1 : 0;
    }
    for (y = 1; y < H; y++) for (z = Z0; z < Z1; z++) for (x = X0; x < X0 + W; x++) {
      var mat = at(x, y, z); if (!mat) continue;
      if (!at(x, y + 1, z)) face(x, y, z, 0, mat); if (!at(x, y, z + 1) && z < Z1 - 1) face(x, y, z, 4, mat); if (x < 14 && !at(x + 1, y, z) && x < X0 + W - 1) face(x, y, z, 2, mat); if (x > -14 && !at(x - 1, y, z) && x > X0) face(x, y, z, 3, mat); if (y > SEA + 1 && !at(x, y - 1, z)) face(x, y, z, 1, mat);
    }
    // far away: steps of four blocks
    var C = 4, FX = 384, FZ = -460; function far(x, z) { return Math.round(height(x + 2, z + 2) / 2) * 2; }
    for (z = FZ; z < Z1; z += C) for (x = -FX; x < FX; x += C) {
      if (z >= Z0 && x >= X0 && x < X0 + W) continue; var fh = far(x, z); if (fh <= SEA - 1) continue;
      var fn = hash(x, z), wooded = fbm(x * .02 + 9, z * .02) > .47 && fh > SEA + 2 && fh < 40, t = fh > 50 + fn * 8 ? M.snow : fh > 40 ? M.rockA : fh <= SEA + 1 ? M.sand : wooded ? (fn > .5 ? M.pine : M.leafA) : fn > .6 ? M.grassC : M.grassA; if (wooded) fh += 2 + Math.floor(fn * 3) * 2;
      var vary = Math.floor(fn * 255), l0 = far(x, z + C), l1 = far(x + C, z), l2 = far(x - C, z), side = fh - Math.min(l0, l1, l2) > 9 ? M.rockB : t === M.snow ? M.rockA : t, X = x + C, Z = z + C;
      quad(0, [[x, fh, z], [X, fh, z], [x, fh, Z], [X, fh, Z]], t, OPEN, 0, vary);
      if (l0 < fh) quad(4, [[x, l0, Z], [X, l0, Z], [x, fh, Z], [X, fh, Z]], side, LOW, 0, vary); if (x < 0 && l1 < fh) quad(2, [[X, l1, z], [X, l1, Z], [X, fh, z], [X, fh, Z]], side, LOW, 0, vary); if (x > 0 && l2 < fh) quad(3, [[x, l2, z], [x, l2, Z], [x, fh, z], [x, fh, Z]], side, LOW, 0, vary);
    }
    var land = quads;
    // clouds: flat slabs that repeat after 768 blocks
    function cloudy(a, b) { a = (a + 64) % 64; var w = Math.min(a, 64 - a); return noise(w * .34 + 3, b * .30) * .6 + noise(w * .72 + 50, b * .62 + 9) * .4 > .60; }
    for (var cz = 0; cz < 34; cz++) for (var cx = 0; cx < 64; cx++) {
      if (!cloudy(cx, cz)) continue; var ax = cx * 12, az = -400 + cz * 12, bx = ax + 12, bz = az + 12, lo = 88, hi = 93;
      quad(1, [[ax, lo, az], [bx, lo, az], [ax, lo, bz], [bx, lo, bz]], M.cloud, OPEN, 0, 128); if (!cloudy(cx, cz + 1)) quad(4, [[ax, lo, bz], [bx, lo, bz], [ax, hi, bz], [bx, hi, bz]], M.cloud, OPEN, 0, 128);
      if (!cloudy(cx + 1, cz)) quad(2, [[bx, lo, az], [bx, lo, bz], [bx, hi, az], [bx, hi, bz]], M.cloud, OPEN, 0, 128); if (!cloudy(cx - 1, cz)) quad(3, [[ax, lo, az], [ax, lo, bz], [ax, hi, az], [ax, hi, bz]], M.cloud, OPEN, 0, 128);
    }
    var clouds = quads - land, boat0 = quads;
    // a sailing boat, drawn at two places
    function cube(x, y, z, w, h, d, m) { var X = x + w, Y = y + h, Z = z + d, g = m === M.lamp ? 255 : 60; quad(0, [[x, Y, z], [X, Y, z], [x, Y, Z], [X, Y, Z]], m, OPEN, g, 128); quad(4, [[x, y, Z], [X, y, Z], [x, Y, Z], [X, Y, Z]], m, OPEN, g, 128); quad(2, [[X, y, z], [X, y, Z], [X, Y, z], [X, Y, Z]], m, OPEN, g, 128); quad(3, [[x, y, z], [x, y, Z], [x, Y, z], [x, Y, Z]], m, OPEN, g, 128); }
    cube(-4, 0, -1, 8, 1, 3, M.plankB); cube(-5, 1, -1, 10, 1, 3, M.plank); cube(0, 2, 0, 1, 10, 1, M.trunk); for (i = 0; i < 7; i++) cube(1, 3 + i, 0, 5 - Math.floor(i * .7), 1, 1, M.white); for (i = 0; i < 5; i++) cube(-3 + Math.floor(i * .6), 3 + i, 0, 3 - Math.floor(i * .6), 1, 1, M.red); cube(-5, 2, 0, 1, 1, 1, M.lamp);
    var ix = new Uint32Array(quads * 6); for (i = 0; i < quads; i++) { var o = i * 4, q = i * 6; ix[q] = o; ix[q + 1] = o + 1; ix[q + 2] = flip[i] ? o + 3 : o + 2; ix[q + 3] = flip[i] ? o : o + 1; ix[q + 4] = o + 3; ix[q + 5] = o + 2; }
    return { verts: new Uint8Array(buf, 0, quads * 48), index: ix, land: land * 6, clouds: clouds * 6, cloudAt: land * 6, boat: (quads - boat0) * 6, boatAt: boat0 * 6, lamps: lamps, light: [lx + .5, b0 + 25.5, lz + .5], quads: quads };
  }

  // ---- shaders
  var HEAD = '#version 300 es\nprecision highp float;precision highp sampler2DShadow;';
  var SKY = 'uniform vec3 uTop,uLow,uSun,uShade,uDir;uniform float uNight,uStars,uTime;' +
    'vec3 sky(vec3 d){float h=max(d.y,0.);vec3 c=mix(uLow,uTop,pow(clamp(h*1.75,0.,1.),.62));float s=max(dot(d,uDir),0.);return c+uSun*(pow(s,6.)*.16+pow(s,48.)*.30)*(1.-uStars*.7);}' +
    'vec3 tone(vec3 c){c=c*(1.+c*.10)/(1.+c*.42);return pow(clamp(c,0.,1.),vec3(1./2.2));}';
  var BLOCK_V = HEAD + 'layout(location=0)in vec3 aPos;layout(location=1)in vec4 aA;layout(location=2)in float aVary;uniform mat4 uView,uLight;uniform vec3 uMove;uniform vec4 uInk[25];out vec3 vP,vC,vL;out float vShine,vLamp,vOpen;flat out vec3 vN;' +
    'void main(){vec3 n[5]=vec3[5](vec3(0,1,0),vec3(0,-1,0),vec3(1,0,0),vec3(-1,0,0),vec3(0,0,1));vN=n[int(aA.x+.5)];vP=aPos+uMove;vec4 k=uInk[int(aA.y+.5)];vC=k.rgb*(.86+aVary/255.*.28);vShine=k.a;vOpen=aA.z/255.;vLamp=aA.w/255.;vL=(uLight*vec4(vP+vN*.12,1.)).xyz*.5+.5;gl_Position=uView*vec4(vP,1.);}';
  var BLOCK_F = HEAD + 'in vec3 vP,vC,vL;in float vShine,vLamp,vOpen;flat in vec3 vN;out vec4 o;uniform vec3 uEye,uBeam,uBeamAt;uniform sampler2DShadow uShadow;uniform float uClip,uCloud;' + SKY +
    'float h3(vec3 p){p=fract(p*.3183+.1);p*=17.;return fract(p.x*p.y*p.z*(p.x+p.y+p.z));}' +
    'void main(){if(vP.y<uClip)discard;vec3 v=vP-uEye;float dist=length(v);v/=dist;float nl=max(dot(vN,uDir),0.),s=1.;' +
    'if(nl>0.&&all(greaterThan(vL,vec3(0)))&&all(lessThan(vL,vec3(1)))){float e=.7/2048.,z=vL.z-.0016;s=(texture(uShadow,vec3(vL.xy+vec2(-e,-e),z))+texture(uShadow,vec3(vL.xy+vec2(e,-e),z))+texture(uShadow,vec3(vL.xy+vec2(-e,e),z))+texture(uShadow,vec3(vL.xy+vec2(e,e),z)))*.25;}' +
    'vec3 c=vC*(1.+(h3(floor(vP*4.-vN*.01)+.5)-.5)*.16*clamp(1.-dist/95.,0.,1.));float ao=mix(.42,1.,vOpen);' +
    'vec3 l=uSun*nl*s*mix(.8,1.,ao)+uShade*(.62+.38*vN.y+.12*vN.z)*ao;' +
    'vec2 b=vP.xz-uBeamAt.xz;float bl=length(b)+.01;l+=vec3(1.,.78,.45)*pow(max(dot(b/bl,uBeam.xz),0.),260.)*uNight*1.1*clamp(1.-bl/130.,0.,1.)*clamp(bl/9.,0.,1.);' +
    'l+=vec3(1.,.52,.18)*vLamp*(uNight*2.1+.05);c=c*l+vC*vShine*(.10+uNight);' +
    'if(uCloud>.5)c=mix(uShade*1.5+uSun*.22,uLow,.25)*(vN.y<-.5?.86:1.12);' +
    'float f=1.-exp(-pow(dist/(uCloud>.5?520.:430.),1.7));c=mix(c,sky(normalize(vec3(v.x,max(v.y,.015),v.z))),f);o=vec4(tone(c),uCloud>.5?clamp(1.35-dist/420.,0.,.92):1.);}';
  var SKY_V = HEAD + 'out vec2 q;void main(){q=vec2(gl_VertexID==1?3.:-1.,gl_VertexID==2?3.:-1.);gl_Position=vec4(q,.9999,1.);}';
  var SKY_F = HEAD + 'in vec2 q;out vec4 o;uniform vec3 uR,uU,uF;uniform float uFlip;' + SKY +
    'float h2(vec2 p){p=fract(p*vec2(123.34,456.21));p+=dot(p,p+45.32);return fract(p.x*p.y);}' +
    'void main(){vec3 d=normalize(uF+uR*q.x+uU*q.y);d.y*=uFlip;vec3 c=sky(d),r=normalize(cross(vec3(0,1,0),uDir)),u=cross(uDir,r);float k=dot(d,uDir);if(k>0.){vec2 a=abs(vec2(dot(d,r),dot(d,u))/k);float m=max(a.x,a.y);c+=uSun*(m<.034?5.:0.)*(1.+uStars*4.);c+=uSun*exp(-m*16.)*.35;}' +
    'if(uStars>0.&&d.y>.02){vec2 g=d.xz/(d.y+.35)*70.,i=floor(g),f=fract(g)-.5;float n=h2(i);if(n>.972){vec2 e=abs(f);float t=.6+.4*sin(uTime*(.6+n)+n*400.);c+=vec3(.8,.88,1.)*step(max(e.x,e.y),.06+.07*h2(i+7.))*t*uStars*smoothstep(.02,.3,d.y)*.9;}}' +
    'o=vec4(tone(c)+(h2(gl_FragCoord.xy)-.5)/255.,1.);}';
  var WATER_V = HEAD + 'uniform mat4 uView;out vec3 p;void main(){vec2 q=vec2(gl_VertexID&1,gl_VertexID>>1);p=vec3((q.x-.5)*1500.,' + (SEA + .82).toFixed(2) + ',60.-q.y*620.);gl_Position=uView*vec4(p,1.);}';
  var WATER_F = HEAD + 'in vec3 p;out vec4 o;uniform vec3 uEye,uBeam,uBeamAt;uniform vec2 uRes;uniform sampler2D uMirror;' + SKY +
    'vec2 wave(vec2 q){float t=uTime;return vec2(sin(q.x*.55+q.y*.9+t*1.05)+.7*sin(q.x*1.3-q.y*.6+t*1.5)+.5*sin(q.y*2.1+t*.8),cos(q.y*.7-q.x*.4+t*.9)+.7*cos(q.y*1.7+q.x*.9-t*1.3)+.5*cos(q.x*2.3-t*.7));}' +
    'void main(){vec3 v=uEye-p;float dist=length(v);v/=dist;vec2 w=wave(floor(p.xz*2.)*.5)*.5;float a=1./(1.+dist*.018);vec3 n=normalize(vec3(w.x*.05*a,1.,w.y*.05*a));' +
    'vec2 uv=gl_FragCoord.xy/uRes+w*vec2(.010,.022)*(.25+a);vec3 m=pow(texture(uMirror,clamp(uv,.002,.998)).rgb,vec3(2.2));float fr=.10+.86*pow(1.-max(dot(v,n),0.),3.2);' +
    'vec3 deep=mix(vec3(.004,.035,.075),vec3(.012,.17,.25),clamp(dot(uShade,vec3(.6)),0.,1.))+uLow*.012,c=mix(deep,m,fr),h=reflect(-v,normalize(vec3(w.x*.16,1.,w.y*.16)));c+=uSun*pow(max(dot(h,uDir),0.),110.)*1.6;' +
    'vec2 b=p.xz-uBeamAt.xz;float bl=length(b)+.01;c+=vec3(1.,.74,.4)*pow(max(dot(b/bl,uBeam.xz),0.),320.)*uNight*.28*clamp(1.-bl/120.,0.,1.)*(.7+.5*w.x);' +
    'float f=1.-exp(-pow(dist/430.,1.7));c=mix(c,sky(normalize(vec3(-v.x,.015,-v.z))),f);o=vec4(tone(c),mix(.80,1.,max(fr,f)));}';
  var DEPTH_V = HEAD + 'layout(location=0)in vec3 aPos;uniform mat4 uView;void main(){gl_Position=uView*vec4(aPos,1.);}', DEPTH_F = HEAD + 'void main(){}';
  var GLOW_V = HEAD + 'layout(location=0)in vec4 aP;uniform mat4 uView;uniform float uPx,uTime;out float vK;void main(){vec3 p=aP.xyz;vK=aP.w;if(aP.w<0.){float s=-aP.w;p+=vec3(sin(uTime*.31*s+s*9.),sin(uTime*.47*s+s*5.)*.5,cos(uTime*.27*s+s*3.))*1.6;}gl_Position=uView*vec4(p,1.);gl_PointSize=aP.w<0.?max(1.5,uPx*.16/gl_Position.w):uPx*aP.w/gl_Position.w;}';
  var GLOW_F = HEAD + 'in float vK;out vec4 o;uniform float uNight,uTime;void main(){float d=length(gl_PointCoord-.5)*2.;float a=vK<0.?(.45+.55*sin(uTime*1.3+vK*60.))*.9:pow(max(1.-d,0.),2.2)*.42;o=vec4(vec3(1.,.70,.32)*a*uNight,0.);}';
  var BEAM_V = HEAD + 'uniform mat4 uView;uniform vec3 uBeam,uBeamAt,uEye;out vec2 q;void main(){q=vec2(gl_VertexID>>1,(gl_VertexID&1)*2-1);vec3 a=uBeamAt+uBeam*q.x*120.;vec3 s=normalize(cross(uBeam,uEye-a));gl_Position=uView*vec4(a+s*q.y*mix(.9,8.,q.x),1.);}';
  var BEAM_F = HEAD + 'in vec2 q;out vec4 o;uniform float uNight;uniform vec3 uBeam,uEye,uBeamAt;void main(){float e=max(1.-abs(q.y),0.),t=max(dot(uBeam,normalize(uEye-uBeamAt)),0.);o=vec4(vec3(1.,.80,.50)*e*e*pow(1.-q.x,1.6)*(.20+.5*pow(t,6.))*uNight,0.);}';

  // ---- small matrix kit
  function mul(a, b) { var o = new Float32Array(16); for (var i = 0; i < 4; i++) for (var j = 0; j < 4; j++) o[i * 4 + j] = a[j] * b[i * 4] + a[4 + j] * b[i * 4 + 1] + a[8 + j] * b[i * 4 + 2] + a[12 + j] * b[i * 4 + 3]; return o; }
  function dot(a, b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
  function norm(a) { var l = Math.sqrt(dot(a, a)) || 1; return [a[0] / l, a[1] / l, a[2] / l]; }
  function cross(a, b) { return [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]]; }
  function look(eye, f) { var r = norm(cross(f, [0, 1, 0])), u = cross(r, f); return { f: f, r: r, u: u, m: new Float32Array([r[0], u[0], -f[0], 0, r[1], u[1], -f[1], 0, r[2], u[2], -f[2], 0, -dot(r, eye), -dot(u, eye), dot(f, eye), 1]) }; }

  /* opt: time, small, still (one picture only), and for pictures made of it: keep, ratio, clock, yaw, pitch, fov, first (called after the first picture) */
  function start(canvas, opt) {
    opt = opt || {}; var gl = canvas.getContext('webgl2', { antialias: true, alpha: false, powerPreference: 'low-power', preserveDrawingBuffer: !!opt.keep }); if (!gl) return null;
    var small = opt.small !== undefined ? opt.small : Math.min(window.innerWidth, window.innerHeight) < 600;
    function prog(v, f) {
      var p = gl.createProgram(), u = {}; [[gl.VERTEX_SHADER, v], [gl.FRAGMENT_SHADER, f]].forEach(function (s) { var o = gl.createShader(s[0]); gl.shaderSource(o, s[1]); gl.compileShader(o); if (!gl.getShaderParameter(o, gl.COMPILE_STATUS)) throw new Error(gl.getShaderInfoLog(o)); gl.attachShader(p, o); });
      gl.linkProgram(p); if (!gl.getProgramParameter(p, gl.LINK_STATUS)) throw new Error(gl.getProgramInfoLog(p)); for (var i = 0, n = gl.getProgramParameter(p, gl.ACTIVE_UNIFORMS); i < n; i++) { var name = gl.getActiveUniform(p, i).name.replace('[0]', ''); u[name] = gl.getUniformLocation(p, name); } return { p: p, u: u };
    }
    var P; try { P = { land: prog(BLOCK_V, BLOCK_F), sky: prog(SKY_V, SKY_F), water: prog(WATER_V, WATER_F), depth: prog(DEPTH_V, DEPTH_F), glow: prog(GLOW_V, GLOW_F), beam: prog(BEAM_V, BEAM_F) }; } catch (e) { console.warn('Scene: ' + e.message); return null; }
    var world = build(small), vao = gl.createVertexArray(), gvao = gl.createVertexArray(), none = gl.createVertexArray();
    gl.bindVertexArray(vao); gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, world.verts, gl.STATIC_DRAW); gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 3, gl.SHORT, false, 12, 0); gl.enableVertexAttribArray(1); gl.vertexAttribPointer(1, 4, gl.UNSIGNED_BYTE, false, 12, 6); gl.enableVertexAttribArray(2); gl.vertexAttribPointer(2, 1, gl.UNSIGNED_BYTE, false, 12, 10);
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ELEMENT_ARRAY_BUFFER, world.index, gl.STATIC_DRAW); world.verts = world.index = null;
    var pts = [], i; world.lamps.forEach(function (l) { pts.push(l[0] + .5, l[1] + .5, l[2] + .5, 5.5); }); pts.push(world.light[0], world.light[1], world.light[2], 15); for (i = 0; i < 46; i++) pts.push((hash(i, 1) - .35) * 66, SEA + 2.5 + hash(i, 2) * 5, 34 - hash(i, 3) * 56, -(.6 + hash(i, 4)));
    gl.bindVertexArray(gvao); gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer()); gl.bufferData(gl.ARRAY_BUFFER, new Float32Array(pts), gl.STATIC_DRAW); gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 4, gl.FLOAT, false, 0, 0);
    var ink = new Float32Array(100); INK.forEach(function (c, i) { ink.set(lin(c), i * 4); ink[i * 4 + 3] = SHINE[i] || 0; });
    function smooth(t) { gl.texParameteri(t, gl.TEXTURE_MIN_FILTER, gl.LINEAR); gl.texParameteri(t, gl.TEXTURE_MAG_FILTER, gl.LINEAR); gl.texParameteri(t, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE); gl.texParameteri(t, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE); }
    var SH = small ? 1024 : 2048, shadow = gl.createTexture(), shadowTo = gl.createFramebuffer(); gl.bindTexture(gl.TEXTURE_2D, shadow); gl.texStorage2D(gl.TEXTURE_2D, 1, gl.DEPTH_COMPONENT24, SH, SH); gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_COMPARE_MODE, gl.COMPARE_REF_TO_TEXTURE); smooth(gl.TEXTURE_2D);
    gl.bindFramebuffer(gl.FRAMEBUFFER, shadowTo); gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, shadow, 0); gl.drawBuffers([gl.NONE]); gl.readBuffer(gl.NONE);
    var mirror = gl.createTexture(), mirrorTo = gl.createFramebuffer(), mirrorDepth = gl.createRenderbuffer(), mw = 0, mh = 0, scale = 1, w = 0, h = 0;
    function size() {
      var r = canvas.getBoundingClientRect(), d = opt.ratio || Math.min(window.devicePixelRatio || 1, 1.5) * scale, nw = Math.max(2, Math.round(r.width * d)), nh = Math.max(2, Math.round(r.height * d)); if (nw === w && nh === h) return; w = canvas.width = nw; h = canvas.height = nh; mw = Math.max(2, w >> 1); mh = Math.max(2, h >> 1);
      gl.bindTexture(gl.TEXTURE_2D, mirror); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, mw, mh, 0, gl.RGBA, gl.UNSIGNED_BYTE, null); smooth(gl.TEXTURE_2D);
      gl.bindRenderbuffer(gl.RENDERBUFFER, mirrorDepth); gl.renderbufferStorage(gl.RENDERBUFFER, gl.DEPTH_COMPONENT24, mw, mh); gl.bindFramebuffer(gl.FRAMEBUFFER, mirrorTo); gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, mirror, 0); gl.framebufferRenderbuffer(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.RENDERBUFFER, mirrorDepth);
    }

    var now = TIMES[opt.time || 'evening'].v.slice(), want = now.slice(), lastSun = null, lightM = null, clock = opt.clock || 40, mx = 0, tx = 0;
    function use(p, eye, view) {
      var u = p.u, s = now, a = clock * .22 + 2.2; gl.useProgram(p.p); if (view) gl.uniformMatrix4fv(u.uView, false, view);
      if (u.uTop) gl.uniform3f(u.uTop, s[0], s[1], s[2]); if (u.uLow) gl.uniform3f(u.uLow, s[3], s[4], s[5]); if (u.uSun) gl.uniform3f(u.uSun, s[6], s[7], s[8]); if (u.uShade) gl.uniform3f(u.uShade, s[9], s[10], s[11]); if (u.uDir) gl.uniform3fv(u.uDir, norm(s.slice(12, 15)));
      if (u.uNight) gl.uniform1f(u.uNight, s[15]); if (u.uStars) gl.uniform1f(u.uStars, s[16]); if (u.uTime) gl.uniform1f(u.uTime, clock); if (u.uEye) gl.uniform3fv(u.uEye, eye); if (u.uBeam) gl.uniform3fv(u.uBeam, norm([Math.cos(a), -.045, Math.sin(a)])); if (u.uBeamAt) gl.uniform3fv(u.uBeamAt, world.light); return u;
    }
    function blocks(u, from, count, at) { gl.uniform3fv(u.uMove, at); gl.drawElements(gl.TRIANGLES, count, gl.UNSIGNED_INT, from * 4); }
    function land(view, eye, clip) {
      var u = use(P.land, eye, view); gl.bindVertexArray(vao); gl.uniformMatrix4fv(u.uLight, false, lightM); gl.uniform4fv(u.uInk, ink); gl.uniform1f(u.uClip, clip); gl.uniform1f(u.uCloud, 0); gl.bindTexture(gl.TEXTURE_2D, shadow); blocks(u, 0, world.land, [0, 0, 0]);
      blocks(u, world.boatAt, world.boat, [-6 + Math.sin(clock * .02) * 16, SEA + .55 + Math.sin(clock * .8) * .12, -34]); blocks(u, world.boatAt, world.boat, [34 - (clock * .5 + 30) % 150, SEA + .55 + Math.sin(clock * .7 + 2) * .12, -98]);
    }
    function sky(c, ax, ay, flip) { var u = use(P.sky, [0, 0, 0]); gl.uniform3f(u.uR, c.r[0] * ax, c.r[1] * ax, c.r[2] * ax); gl.uniform3f(u.uU, c.u[0] * ay, c.u[1] * ay, c.u[2] * ay); gl.uniform3fv(u.uF, c.f); gl.uniform1f(u.uFlip, flip); gl.bindVertexArray(none); gl.depthFunc(gl.LEQUAL); gl.drawArrays(gl.TRIANGLES, 0, 3); }
    function draw() {
      size(); gl.enable(gl.DEPTH_TEST); gl.activeTexture(gl.TEXTURE0); var d = norm(now.slice(12, 15)), u;
      if (!lastSun || dot(d, lastSun) < .999995) {
        lastSun = d; var R = small ? 78 : 96; lightM = mul(new Float32Array([1 / R, 0, 0, 0, 0, 1 / R, 0, 0, 0, 0, -2 / 320, 0, 0, 0, -1, 1]), look([4 + d[0] * 160, 8 + d[1] * 160, -34 + d[2] * 160], [-d[0], -d[1], -d[2]]).m);
        gl.bindTexture(gl.TEXTURE_2D, null); gl.bindFramebuffer(gl.FRAMEBUFFER, shadowTo); gl.viewport(0, 0, SH, SH); gl.clear(gl.DEPTH_BUFFER_BIT); gl.useProgram(P.depth.p); gl.bindVertexArray(vao); gl.uniformMatrix4fv(P.depth.u.uView, false, lightM); gl.enable(gl.POLYGON_OFFSET_FILL); gl.polygonOffset(1.6, 3); gl.drawElements(gl.TRIANGLES, world.land, gl.UNSIGNED_INT, 0); gl.disable(gl.POLYGON_OFFSET_FILL);
      }
      var as = w / h, wide = ramp(.7, 1.5, as), ay = Math.tan((opt.fov || (as < 1 ? 1.06 : as > 2.2 ? .74 : .88)) / 2), ax = ay * as, eye = [2 + (1 - wide) * 5 + Math.sin(clock * .05) * 2.2 + mx * 1.6, 25 + Math.sin(clock * .071) * .6, 43], c = look(eye, norm([(1 - wide) * .20 + .02 + (opt.yaw || 0) + mx * .012, -.185 + (opt.pitch || 0), -1])), n = .5, f = 900;
      var view = mul(new Float32Array([1 / ax, 0, 0, 0, 0, 1 / ay, 0, 0, 0, 0, (f + n) / (n - f), -1, 0, 0, 2 * f * n / (n - f), 0]), c.m), level = SEA + .82, turned = mul(view, new Float32Array([1, 0, 0, 0, 0, -1, 0, 0, 0, 0, 1, 0, 0, 2 * level, 0, 1]));
      // the picture in the water first, at half the size
      gl.bindFramebuffer(gl.FRAMEBUFFER, mirrorTo); gl.viewport(0, 0, mw, mh); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); land(turned, [eye[0], 2 * level - eye[1], eye[2]], level); sky(c, ax, ay, -1);
      gl.bindFramebuffer(gl.FRAMEBUFFER, null); gl.viewport(0, 0, w, h); gl.clear(gl.COLOR_BUFFER_BIT | gl.DEPTH_BUFFER_BIT); land(view, eye, -99); sky(c, ax, ay, 1);
      gl.enable(gl.BLEND); gl.blendFunc(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA); u = use(P.water, eye, view); gl.uniform2f(u.uRes, w, h); gl.bindTexture(gl.TEXTURE_2D, mirror); gl.bindVertexArray(none); gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
      u = use(P.land, eye, view); gl.bindVertexArray(vao); gl.bindTexture(gl.TEXTURE_2D, shadow); gl.uniform1f(u.uCloud, 1); gl.uniform1f(u.uClip, -99); var o = clock * .9 % 768; blocks(u, world.cloudAt, world.clouds, [o - 1152, 0, 0]); blocks(u, world.cloudAt, world.clouds, [o - 384, 0, 0]);
      if (now[15] > .02) { gl.depthMask(false); gl.blendFunc(gl.ONE, gl.ONE); use(P.beam, eye, view); gl.bindVertexArray(none); gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4); u = use(P.glow, eye, view); gl.uniform1f(u.uPx, h / ay * .5); gl.bindVertexArray(gvao); gl.drawArrays(gl.POINTS, 0, pts.length / 4); gl.depthMask(true); }
      gl.disable(gl.BLEND); if (opt.first) { var g = opt.first; opt.first = null; g(); }
    }

    // ---- running: 30 pictures a second are enough for slow movement
    var seen = true, paused = !!opt.still, going = 0, last = 0, slow = 0, count = 0, lost = false;
    function moving() { for (var i = 0; i < now.length; i++) if (Math.abs(now[i] - want[i]) > .0005) return true; return false; }
    function tick(t) {
      going = 0; if (lost || !seen || document.hidden) return; var dt = last ? t - last : 33; if (dt < 30) { going = requestAnimationFrame(tick); return; } last = t; var s = Math.min(dt, 100) / 1000, k = 1 - Math.exp(-s * 1.5);
      if (!paused) clock += s; for (var i = 0; i < now.length; i++) now[i] += (want[i] - now[i]) * k; mx += (tx - mx) * (1 - Math.exp(-s * 2)); draw();
      if (dt < 400) { slow += dt; if (++count === 45) { if (slow / count > 48 && scale > .5) scale *= .75; slow = count = 0; } }              // a slow computer gets fewer pixels
      if (!paused || moving()) going = requestAnimationFrame(tick); else last = 0;
    }
    function wake() { if (!going && !lost) { last = 0; going = requestAnimationFrame(tick); } }
    if (opt.keep) { draw(); return { quads: world.quads }; }
    canvas.addEventListener('webglcontextlost', function (e) { e.preventDefault(); lost = true; canvas.classList.remove('on'); });
    if (window.IntersectionObserver) new IntersectionObserver(function (e) { seen = e[e.length - 1].isIntersecting; if (seen) wake(); }).observe(canvas);
    document.addEventListener('visibilitychange', wake); window.addEventListener('resize', wake);
    if (window.matchMedia('(hover: hover)').matches) window.addEventListener('pointermove', function (e) { if (!paused) tx = e.clientX / window.innerWidth * 2 - 1; }, { passive: true });
    wake(); return { time: function (name, atOnce) { want = TIMES[name].v.slice(); if (atOnce) now = want.slice(); wake(); }, pause: function (v) { paused = v; wake(); } };
  }
  window.Coast = { start: start, times: ORDER };
}());
