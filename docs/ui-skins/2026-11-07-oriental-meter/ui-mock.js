/* YinYeng editor design mockup source.
 * Pure vector generator: render(W, H, options) -> SVG string.
 * Works in a browser (window.YinYengUIMock) and in Node (module.exports).
 * This is a DESIGN artefact. It does not touch the JUCE product code.
 */
(function (root, factory) {
  const api = factory();
  if (typeof module === 'object' && module.exports) module.exports = api;
  else root.YinYengUIMock = api;
})(typeof self !== 'undefined' ? self : globalThis, function () {
  'use strict';

  const P = {
    ink:       '#0B1214',
    inkDeep:   '#070D0F',
    paper:     '#EFE9DA',
    paperDim:  '#C9C4B4',
    muted:     '#879A93',
    hair:      'rgba(239,233,218,0.12)',
    gold:      '#BFA26A',
    goldDim:   'rgba(191,162,106,0.26)',
    jade:      '#6FCDB4',
    jadeDeep:  '#3E6B5E',
    celadon:   '#9FC1AE',
    yangPaper: '#DDE9DF',
    vermilion: '#B4472F',
    track:     '#243A38',
    steel:     '#6C7C79'
  };

  // Illustrative "signal active" reference state used by every render.
  const STATE = {
    yin: 0.42, yang: 0.61,
    inLevelDb: -10.5, outLevelDb: -9.8,
    inPeakDb: -6.2, outPeakDb: -5.5
  };

  const clamp = (v, lo, hi) => Math.min(hi, Math.max(lo, v));
  const r1 = (v) => Math.round(v * 10) / 10;
  const dbNorm = (db) => clamp((db + 60) / 72, 0, 1);
  const fmtDb = (db) => (db > 0 ? '+' : db === 0 ? '' : '\u2212') + Math.abs(db).toFixed(1);

  function polar(cx, cy, r, deg) {
    const a = (deg - 90) * Math.PI / 180;
    return [cx + r * Math.cos(a), cy + r * Math.sin(a)];
  }

  function arc(cx, cy, r, a0, a1) {
    const [x0, y0] = polar(cx, cy, r, a0);
    const [x1, y1] = polar(cx, cy, r, a1);
    return `M${r1(x0)} ${r1(y0)} A${r1(r)} ${r1(r)} 0 ${(a1 - a0) > 180 ? 1 : 0} 1 ${r1(x1)} ${r1(y1)}`;
  }

  function taiji(cx, cy, r, rot, dark, light, opacity) {
    return `<g transform="translate(${r1(cx)} ${r1(cy)}) rotate(${rot}) scale(${r1(r)})" opacity="${opacity}">` +
      `<circle cx="0" cy="0" r="1" fill="${light}"/>` +
      `<path d="M0 -1 A1 1 0 0 1 0 1 A0.5 0.5 0 0 1 0 0 A0.5 0.5 0 0 0 0 -1 Z" fill="${dark}"/>` +
      `<circle cx="0" cy="0.5" r="0.155" fill="${light}"/>` +
      `<circle cx="0" cy="-0.5" r="0.155" fill="${dark}"/>` +
      `<circle cx="0" cy="0" r="1" fill="none" stroke="${dark}" stroke-opacity="0.25" stroke-width="0.02"/>` +
      `</g>`;
  }

  function trigram(x, y, h, bits, angle, colour, opacity) {
    const half = h * 2.6, gap = half * 0.22;
    let strokes = '';
    for (let k = 0; k < 3; ++k) {
      const yy = -half * 0.62 + k * half * 0.62 - h * 0.5;
      if (bits[2 - k] === '1') {
        strokes += `<rect x="${r1(-half)}" y="${r1(yy)}" width="${r1(half * 2)}" height="${r1(h)}"/>`;
      } else {
        strokes += `<rect x="${r1(-half)}" y="${r1(yy)}" width="${r1(half - gap)}" height="${r1(h)}"/>`;
        strokes += `<rect x="${r1(gap)}" y="${r1(yy)}" width="${r1(half - gap)}" height="${r1(h)}"/>`;
      }
    }
    return `<g transform="translate(${r1(x)} ${r1(y)}) rotate(${angle})" fill="${colour}" opacity="${opacity}">${strokes}</g>`;
  }

  function layout(W, H) {
    const margin = 22, headerH = 58, headerGap = 14, stripH = 96, stripGap = 14, captionSpan = 56;
    const cx = W / 2;
    const stageX = margin, stageR = W - margin;
    const stageY = margin + headerH + headerGap;
    const stageH = H - 2 * margin - headerH - headerGap - stripH - stripGap;
    const stageB = stageY + stageH;
    const stripY = H - margin - stripH;

    const compact = W < 900;
    const outerBand = compact ? 22 : 30;
    const centreGap = clamp(W * 0.185, 168, 200);
    const usable = (stageR - stageX) - 2 * outerBand - centreGap;
    const macroSide = Math.round(Math.min(usable / 2, stageH - captionSpan) * 0.88);
    const macroY = Math.round(stageY + 28 + Math.max(0, (stageH - captionSpan - macroSide) / 2));
    const yinX = cx - centreGap / 2 - macroSide;
    const yangX = cx + centreGap / 2;

    const modX1 = cx - centreGap / 2, modX2 = cx + centreGap / 2;
    const modY1 = stageY + 24, modY2 = stageB - 22, modH = modY2 - modY1;
    const emblemR = compact ? 26 : clamp(centreGap * 0.20, 34, 40);

    let titleY, levelCapY, emblemCy, balanceY, linkTop, linkH, divider, meterTop, meterBottom;
    if (compact) {
      titleY = modY1 + 14;
      levelCapY = null;
      emblemCy = modY1 + 44;
      balanceY = emblemCy + emblemR + 12;
      linkTop = balanceY + 4; linkH = 20;
      divider = linkTop + linkH + 8;
      meterTop = divider + 10;
      meterBottom = modY2 - 50;
    } else {
      titleY = modY1 + 18;
      levelCapY = modY1 + 32;
      emblemCy = modY1 + 32 + 16 + emblemR;
      balanceY = emblemCy + emblemR + 20;
      linkTop = balanceY + 4; linkH = 24;
      divider = linkTop + linkH + 12;
      meterTop = divider + 12;
      meterBottom = modY2 - 54;
    }
    const meterH = meterBottom - meterTop;
    const numericY = modY2 - 30;
    const deltaY = modY2 - 10;

    const barW = compact ? 18 : 20, gap = 6, scaleW = compact ? 50 : 56;
    const groupW = barW * 2 + gap * 2 + scaleW;
    const inBarX = cx - groupW / 2;
    const scaleX1 = inBarX + barW + gap;
    const scaleX2 = scaleX1 + scaleW;
    const outBarX = scaleX2 + gap;
    const groupR = outBarX + barW;

    const chipW = centreGap / 2 - 12;
    const chipL = modX1 + 8, chipR = cx + 4, chipY = numericY - 16, chipH = 22;

    const headerW = W - 2 * margin;
    const ctrlW = Math.min(360, headerW / 2);
    const ctrlX = stageR - ctrlW;
    const skinW = Math.min(124, ctrlW / 3);
    const skinX = stageR - skinW;
    const presetW = ctrlW - skinW - 12 - 52 - 6;
    const saveX = ctrlX + presetW + 6;

    const rightStart = stageX + 256 + 20;
    const rightW = stageR - rightStart;
    const unitW = (rightW - 32) / 5.8;

    return {
      W, H, cx, compact, stageX, stageR, stageY, stageH, stageB, stripY,
      outerBand, centreGap, macroSide, macroY, yinX, yangX,
      modX1, modX2, modY1, modY2, modH, emblemR,
      titleY, levelCapY, emblemCy, balanceY, linkTop, linkH, divider,
      meterTop, meterBottom, meterH, numericY, deltaY,
      barW, gap, scaleW, inBarX, scaleX1, scaleX2, outBarX, groupR,
      chipW, chipL, chipR, chipY, chipH,
      ctrlX, ctrlW, skinX, skinW, presetW, saveX,
      rightStart, rightW, unitW
    };
  }

  function defs() {
    return `<defs>
  <radialGradient id="bg" cx="50%" cy="14%" r="100%">
    <stop offset="0" stop-color="#162523"/><stop offset="0.55" stop-color="#0E191A"/><stop offset="1" stop-color="#070D0F"/>
  </radialGradient>
  <radialGradient id="yinHalo" cx="50%" cy="50%" r="50%"><stop offset="0" stop-color="#3E6B5E" stop-opacity="0.30"/><stop offset="1" stop-color="#3E6B5E" stop-opacity="0"/></radialGradient>
  <radialGradient id="yangHalo" cx="50%" cy="50%" r="50%"><stop offset="0" stop-color="#9FC1AE" stop-opacity="0.20"/><stop offset="1" stop-color="#9FC1AE" stop-opacity="0"/></radialGradient>
  <radialGradient id="yinFace" cx="38%" cy="28%" r="82%"><stop offset="0" stop-color="#22322F"/><stop offset="1" stop-color="#080F10"/></radialGradient>
  <radialGradient id="yangFace" cx="38%" cy="26%" r="86%"><stop offset="0" stop-color="#F3F6EF"/><stop offset="0.68" stop-color="#DCE9DF"/><stop offset="1" stop-color="#AFC6B7"/></radialGradient>
  <linearGradient id="steel" x1="0" y1="0" x2="0.75" y2="1">
    <stop offset="0" stop-color="#8FA19A"/><stop offset="0.28" stop-color="#2C3B3B"/><stop offset="0.55" stop-color="#B9C9C0"/><stop offset="0.8" stop-color="#22302F"/><stop offset="1" stop-color="#788C84"/>
  </linearGradient>
  <linearGradient id="bronze" x1="0" y1="0" x2="1" y2="0">
    <stop offset="0" stop-color="#7A4A24"/><stop offset="0.4" stop-color="#E0B77E"/><stop offset="0.72" stop-color="#B17A3E"/><stop offset="1" stop-color="#F0D3A2"/>
  </linearGradient>
  <linearGradient id="lacquer" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#BFA26A" stop-opacity="0.10"/><stop offset="0.6" stop-color="#BFA26A" stop-opacity="0"/></linearGradient>
  <linearGradient id="seal" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#C4543A"/><stop offset="1" stop-color="#9A3824"/></linearGradient>
  <filter id="hanji" x="0" y="0" width="100%" height="100%">
    <feTurbulence type="fractalNoise" baseFrequency="0.85" numOctaves="3" seed="7" stitchTiles="stitch"/>
    <feColorMatrix type="saturate" values="0"/>
  </filter>
  <style>
    .han{font-family:'Hiragino Mincho ProN','Yu Mincho','Songti SC',serif}
    .wm{font-family:'Hiragino Mincho ProN','Yu Mincho',Georgia,serif}
    .cap{font-family:'Hiragino Sans','Helvetica Neue',Arial,sans-serif}
    .mono{font-family:'SFMono-Regular',Menlo,Consolas,monospace}
  </style>
</defs>`;
  }

  function background(L) {
    const out = [];
    out.push(`<rect width="${L.W}" height="${L.H}" fill="url(#bg)"/>`);
    out.push(`<rect width="${L.W}" height="${L.H}" fill="url(#lacquer)"/>`);
    out.push(`<rect width="${L.W}" height="${L.H}" filter="url(#hanji)" opacity="0.055" style="mix-blend-mode:screen"/>`);
    // A restrained ink-flow / cloud-wave fold across the stage instead of a heavy logo watermark.
    const cy = L.stageY + L.stageH * 0.52;
    out.push(`<g fill="none" stroke="${P.gold}" opacity="0.065" stroke-width="1">` +
      `<path d="M${L.stageX} ${r1(cy)} C ${r1(L.W * 0.28)} ${r1(L.stageY + 24)}, ${r1(L.W * 0.38)} ${r1(L.stageB - 10)}, ${r1(L.cx)} ${r1(cy)} S ${r1(L.W * 0.74)} ${r1(L.stageY + 24)}, ${L.stageR} ${r1(cy)}"/>` +
      `<path d="M${L.stageX} ${r1(cy + 18)} C ${r1(L.W * 0.28)} ${r1(L.stageY + 42)}, ${r1(L.W * 0.38)} ${r1(L.stageB + 8)}, ${r1(L.cx)} ${r1(cy + 18)} S ${r1(L.W * 0.74)} ${r1(L.stageY + 42)}, ${L.stageR} ${r1(cy + 18)}"/>` +
      `</g>`);
    return out.join('\n');
  }

  function stageFrame(L) {
    const out = [];
    const c = 20, x0 = L.stageX + 4, x1 = L.stageR - 4, y0 = L.stageY + 4, y1 = L.stageB - 4;
    out.push(`<g fill="none" stroke="${P.gold}" stroke-opacity="0.28" stroke-width="1">` +
      `<path d="M${x0} ${y0 + c} V${y0} H${x0 + c}"/>` +
      `<path d="M${x1 - c} ${y0} H${x1} V${y0 + c}"/>` +
      `<path d="M${x0} ${y1 - c} V${y1} H${x0 + c}"/>` +
      `<path d="M${x1 - c} ${y1} H${x1} V${y1 - c}"/></g>`);

    // Four trigrams (geon/gam/ri/gon) framing the stage, kept at hairline weight.
    const half = clamp(L.macroSide * 0.030, 8, 13);
    const inset = half * 2.1;
    const yp = L.macroY - 28, xp0 = L.yinX - 22, xp1 = L.yangX + L.macroSide + 22;
    const yb = L.macroY + L.macroSide + 28;
    const gwae = [
      ['111', -45, xp0 + inset, yp + inset], ['010', 45, xp1 - inset, yp + inset],
      ['000', 135, xp1 - inset, yb - inset], ['101', -135, xp0 + inset, yb - inset]
    ];
    for (const g of gwae) out.push(trigram(g[2], g[3], half, g[0], g[1], P.gold, 0.24));
    return out.join('\n');
  }

  function combo(x, y, w, h, label, caption) {
    return `<g><rect x="${r1(x)}" y="${r1(y)}" width="${r1(w)}" height="${h}" rx="4" fill="${P.inkDeep}" fill-opacity="0.72" stroke="${P.hair}"/>` +
      `<text class="cap" x="${r1(x + 12)}" y="${r1(y + 20)}" fill="${P.paper}" font-size="12" letter-spacing="0.4">${label}</text>` +
      `<path d="M${r1(x + w - 20)} ${r1(y + 13)} l5 5 5 -5" fill="none" stroke="${P.muted}" stroke-width="1.4"/>` +
      (caption ? `<text class="cap" x="${r1(x)}" y="${r1(y - 8)}" fill="${P.muted}" font-size="9" letter-spacing="1.4">${caption}</text>` : '') +
      `</g>`;
  }

  function header(L) {
    const out = [];
    // Double gold rule with a deliberate break (留白) right of centre.
    out.push(`<g stroke="${P.gold}"><line x1="${L.stageX}" y1="84" x2="${r1(L.W * 0.70)}" y2="84" stroke-opacity="0.32"/>` +
      `<line x1="${r1(L.W * 0.76)}" y1="84" x2="${L.stageR}" y2="84" stroke-opacity="0.32"/>` +
      `<line x1="${L.stageX}" y1="88" x2="${L.stageR}" y2="88" stroke-opacity="0.10"/>` +
      `<line x1="${L.stageX}" y1="84" x2="${r1(L.stageX + 96)}" y2="84" stroke-opacity="0.75" stroke-width="2"/></g>`);
    out.push(taiji(40, 51, 17, 90, P.ink, P.jade, 1));
    out.push(`<circle cx="40" cy="51" r="17" fill="none" stroke="${P.gold}" stroke-opacity="0.42" stroke-width="1"/>`);
    out.push(`<text class="wm" x="72" y="52" fill="${P.paper}" font-size="27" letter-spacing="2">YIN &amp; YENG</text>`);
    // Vermilion seal (印章) locked to the wordmark.
    out.push(`<g><rect x="274" y="37" width="24" height="24" rx="2" fill="url(#seal)"/>` +
      `<rect x="276.5" y="39.5" width="19" height="19" rx="1" fill="none" stroke="${P.paper}" stroke-opacity="0.65" stroke-width="0.8"/>` +
      `<text class="han" x="286" y="47" fill="${P.paper}" font-size="8" text-anchor="middle">陰</text>` +
      `<text class="han" x="286" y="56" fill="${P.paper}" font-size="8" text-anchor="middle">陽</text></g>`);
    out.push(`<text class="cap" x="73" y="70" fill="${P.muted}" font-size="9" letter-spacing="1.8">陰陽 &#183; TAIJI HARMONIC PRESENCE ENGINE</text>`);

    const y = 42, h = 30;
    out.push(combo(L.ctrlX, y, L.presetW, h, 'Presence', 'PRESET'));
    out.push(`<g><rect x="${r1(L.saveX)}" y="${y}" width="52" height="${h}" rx="4" fill="${P.inkDeep}" fill-opacity="0.72" stroke="${P.hair}"/>` +
      `<text class="cap" x="${r1(L.saveX + 26)}" y="${r1(y + 20)}" fill="${P.paper}" font-size="10" text-anchor="middle" letter-spacing="1">SAVE</text></g>`);
    out.push(combo(L.skinX, y, L.skinW, h, 'JADE', 'SKIN'));
    return out.join('\n');
  }

  function couplets(L) {
    // Paired vertical inscriptions (柱聯) reclaim the space the orphaned edge meters used.
    const out = [];
    const lx = L.stageX + L.outerBand * 0.80;
    const rx = L.stageR - L.outerBand * 0.80;
    out.push(`<g stroke="${P.gold}"><line x1="${r1(lx - 8)}" y1="${L.stageY + 16}" x2="${r1(lx - 8)}" y2="${L.stageB - 16}" stroke-opacity="0.22"/>` +
      `<line x1="${r1(lx - 5)}" y1="${L.stageY + 16}" x2="${r1(lx - 5)}" y2="${L.stageB - 16}" stroke-opacity="0.09"/>` +
      `<line x1="${r1(rx + 8)}" y1="${L.stageY + 16}" x2="${r1(rx + 8)}" y2="${L.stageB - 16}" stroke-opacity="0.22"/>` +
      `<line x1="${r1(rx + 5)}" y1="${L.stageY + 16}" x2="${r1(rx + 5)}" y2="${L.stageB - 16}" stroke-opacity="0.09"/></g>`);
    const big = L.compact ? 16 : 25;
    const small = L.compact ? 0 : 12;
    const gy = L.macroY + (L.compact ? 26 : 42);
    out.push(`<text class="han" x="${r1(lx)}" y="${gy}" fill="${P.jade}" fill-opacity="0.24" font-size="${big}" text-anchor="middle">陰</text>`);
    out.push(`<text class="han" x="${r1(rx)}" y="${gy}" fill="${P.celadon}" fill-opacity="0.26" font-size="${big}" text-anchor="middle">陽</text>`);
    if (small) {
      out.push(`<text class="han" x="${r1(lx)}" y="${gy + 26}" fill="${P.muted}" fill-opacity="0.55" font-size="${small}" text-anchor="middle">奇</text>`);
      out.push(`<text class="han" x="${r1(rx)}" y="${gy + 26}" fill="${P.muted}" fill-opacity="0.55" font-size="${small}" text-anchor="middle">偶</text>`);
      out.push(`<g stroke="${P.gold}" stroke-opacity="0.24"><line x1="${r1(lx - 9)}" y1="${gy + 38}" x2="${r1(lx + 9)}" y2="${gy + 38}"/>` +
        `<line x1="${r1(rx - 9)}" y1="${gy + 38}" x2="${r1(rx + 9)}" y2="${gy + 38}"/></g>`);
    }
    return out.join('\n');
  }

  function rod(cx, cy, deg, len, w) {
    const [sx, sy] = polar(cx, cy, len * 0.06, deg);
    const [tx, ty] = polar(cx, cy, len, deg);
    return `<g><line x1="${r1(sx)}" y1="${r1(sy)}" x2="${r1(tx)}" y2="${r1(ty)}" stroke="${P.inkDeep}" stroke-opacity="0.55" stroke-width="${r1(w + 3)}" stroke-linecap="round"/>` +
      `<line x1="${r1(sx)}" y1="${r1(sy)}" x2="${r1(tx)}" y2="${r1(ty)}" stroke="url(#bronze)" stroke-width="${r1(w)}" stroke-linecap="round"/>` +
      `<circle cx="${r1(tx)}" cy="${r1(ty)}" r="${r1(w * 0.62)}" fill="url(#bronze)" stroke="${P.inkDeep}" stroke-opacity="0.5" stroke-width="1"/>` +
      `<circle cx="${r1(cx)}" cy="${r1(cy)}" r="${r1(w * 0.78)}" fill="#2A3432" stroke="url(#steel)" stroke-width="1.4"/></g>`;
  }

  function dial(L, isYin, value) {
    const x = isYin ? L.yinX : L.yangX;
    const cx = x + L.macroSide / 2, cy = L.macroY + L.macroSide / 2;
    const r = L.macroSide * 0.42;
    const accent = isYin ? P.jade : P.celadon;
    const out = [];
    out.push(`<ellipse cx="${r1(cx)}" cy="${r1(cy)}" rx="${r1(r * 1.7)}" ry="${r1(r * 1.7)}" fill="url(#${isYin ? 'yinHalo' : 'yangHalo'})"/>`);
    out.push(`<circle cx="${r1(cx)}" cy="${r1(cy)}" r="${r1(r * 1.10)}" fill="none" stroke="${P.track}" stroke-opacity="0.55" stroke-width="${r1(r * 0.10)}"/>`);
    out.push(`<path d="${arc(cx, cy, r * 1.10, 225, 225 + 270 * value)}" fill="none" stroke="${accent}" stroke-opacity="0.92" stroke-width="${r1(r * 0.055)}" stroke-linecap="round"/>`);
    out.push(`<circle cx="${r1(cx)}" cy="${r1(cy)}" r="${r1(r * 0.995)}" fill="none" stroke="url(#steel)" stroke-width="${r1(r * 0.075)}"/>`);
    for (let i = 0; i < 48; ++i) {
      const [ax, ay] = polar(cx, cy, r * 0.895, i * 7.5);
      const [bx, by] = polar(cx, cy, r * 0.955, i * 7.5);
      out.push(`<line x1="${r1(ax)}" y1="${r1(ay)}" x2="${r1(bx)}" y2="${r1(by)}" stroke="${isYin ? '#849A91' : '#8FA79A'}" stroke-opacity="0.42" stroke-width="${r1(r * 0.022)}"/>`);
    }
    out.push(`<circle cx="${r1(cx)}" cy="${r1(cy)}" r="${r1(r * 0.872)}" fill="url(#${isYin ? 'yinFace' : 'yangFace'})"/>`);
    out.push(`<circle cx="${r1(cx)}" cy="${r1(cy)}" r="${r1(r * 0.872)}" fill="none" stroke="${isYin ? P.paper : P.ink}" stroke-opacity="0.16"/>`);
    // Taiji ghost on the YIN face, quiet concentric rings on the YANG face.
    if (isYin) {
      out.push(taiji(cx, cy, r * 0.80, 90, P.paper, P.paper, 0.075));
    } else {
      for (const f of [0.32, 0.50, 0.70]) out.push(`<circle cx="${r1(cx)}" cy="${r1(cy)}" r="${r1(r * f)}" fill="none" stroke="${P.inkDeep}" stroke-opacity="0.055"/>`);
    }
    out.push(`<circle cx="${r1(cx - r * 0.13)}" cy="${r1(cy - r * 0.14)}" r="${r1(r * 0.075)}" fill="${accent}"/>`);
    out.push(`<circle cx="${r1(cx + r * 0.16)}" cy="${r1(cy - r * 0.19)}" r="${r1(r * 0.072)}" fill="${isYin ? '#6E7A77' : '#9AA7A0'}" fill-opacity="0.85"/>`);
    out.push(rod(cx, cy, 225 + 270 * value, r * 0.64, Math.max(6, r * 0.062)));

    const pct = Math.round(value * 100);
    // Keep both readouts inside the stage frame at the minimum editor size.
    const pctY = Math.min(L.macroY + L.macroSide + 24, L.stageB - 26);
    const capY = Math.min(L.macroY + L.macroSide + 46, L.stageB - 6);
    out.push(`<text class="wm" x="${r1(cx)}" y="${r1(L.macroY + 2)}" fill="${accent}" font-size="19" text-anchor="middle" letter-spacing="2">${isYin ? 'YIN' : 'YANG'}</text>`);
    out.push(`<text class="mono" x="${r1(cx)}" y="${r1(pctY)}" fill="${accent}" font-size="20" text-anchor="middle">${pct} %</text>`);
    out.push(`<text class="cap" x="${r1(cx)}" y="${r1(capY)}" fill="${P.muted}" font-size="10" text-anchor="middle" letter-spacing="1.6">${isYin ? 'YIN  &#183;  ODD HARMONICS' : 'YANG  &#183;  EVEN HARMONICS'}</text>`);
    return out.join('\n');
  }

  function modulePanel(L) {
    const out = [];
    out.push(`<rect x="${r1(L.modX1)}" y="${r1(L.modY1)}" width="${r1(L.modX2 - L.modX1)}" height="${r1(L.modH)}" rx="2" fill="${P.paper}" fill-opacity="0.022"/>`);
    out.push(`<g fill="none" stroke="${P.gold}" stroke-opacity="0.22"><line x1="${r1(L.modX1)}" y1="${r1(L.modY1)}" x2="${r1(L.modX2)}" y2="${r1(L.modY1)}"/>` +
      `<line x1="${r1(L.modX1)}" y1="${r1(L.modY2)}" x2="${r1(L.modX2)}" y2="${r1(L.modY2)}"/>` +
      `<line x1="${r1(L.modX1)}" y1="${r1(L.modY1)}" x2="${r1(L.modX1)}" y2="${r1(L.modY1 + 16)}"/>` +
      `<line x1="${r1(L.modX1)}" y1="${r1(L.modY2 - 16)}" x2="${r1(L.modX1)}" y2="${r1(L.modY2)}"/>` +
      `<line x1="${r1(L.modX2)}" y1="${r1(L.modY1)}" x2="${r1(L.modX2)}" y2="${r1(L.modY1 + 16)}"/>` +
      `<line x1="${r1(L.modX2)}" y1="${r1(L.modY2 - 16)}" x2="${r1(L.modX2)}" y2="${r1(L.modY2)}"/></g>`);
    out.push(`<text class="han" x="${r1(L.cx)}" y="${r1(L.titleY)}" fill="${P.gold}" fill-opacity="0.72" font-size="15" text-anchor="middle">衡</text>`);
    if (L.levelCapY !== null) {
      out.push(`<text class="cap" x="${r1(L.cx)}" y="${r1(L.levelCapY)}" fill="${P.muted}" font-size="8" text-anchor="middle" letter-spacing="2.2">LEVEL</text>`);
    } else {
      out.push(`<text class="cap" x="${r1(L.cx + 16)}" y="${r1(L.titleY - 1)}" fill="${P.muted}" font-size="8" letter-spacing="1.6">LEVEL</text>`);
    }
    // Balance seal with the four trigrams around it.
    out.push(`<ellipse cx="${r1(L.cx)}" cy="${r1(L.emblemCy)}" rx="${r1(L.emblemR * 2.1)}" ry="${r1(L.emblemR * 2.1)}" fill="${P.gold}" fill-opacity="0.055"/>`);
    out.push(taiji(L.cx, L.emblemCy, L.emblemR, 90 + (STATE.yang - STATE.yin) * 90, P.ink, P.jade, 1));
    if (!L.compact) {
      const gwae = [['111', -45], ['010', 45], ['000', 135], ['101', -135]];
      for (const g of gwae) {
        const a = g[1] * Math.PI / 180;
        const px = L.cx + Math.sin(a) * L.emblemR * 1.42;
        const py = L.emblemCy - Math.cos(a) * L.emblemR * 1.42;
        out.push(trigram(px, py, L.emblemR * 0.075, g[0], g[1], P.paper, 0.68));
      }
    }
    out.push(`<text class="cap" x="${r1(L.cx)}" y="${r1(L.balanceY)}" fill="${P.muted}" font-size="10" text-anchor="middle" letter-spacing="1.4">BALANCE</text>`);
    const lw = L.compact ? 66 : 76;
    out.push(`<g><rect x="${r1(L.cx - lw / 2)}" y="${r1(L.linkTop)}" width="${lw}" height="${L.linkH}" rx="${L.linkH / 2}" fill="${P.inkDeep}" fill-opacity="0.75" stroke="${P.hair}"/>` +
      `<path d="M${r1(L.cx - lw / 2 + 13)} ${r1(L.linkTop + L.linkH / 2)} l4 4 7 -8" fill="none" stroke="${P.jade}" stroke-width="1.6"/>` +
      `<text class="cap" x="${r1(L.cx + 8)}" y="${r1(L.linkTop + L.linkH / 2 + 3.5)}" fill="${P.paper}" font-size="9" text-anchor="middle" letter-spacing="1">LINK</text></g>`);
    out.push(`<g stroke="${P.gold}" stroke-opacity="0.24"><line x1="${r1(L.modX1 + 12)}" y1="${r1(L.divider)}" x2="${r1(L.cx - 10)}" y2="${r1(L.divider)}"/>` +
      `<line x1="${r1(L.cx + 10)}" y1="${r1(L.divider)}" x2="${r1(L.modX2 - 12)}" y2="${r1(L.divider)}"/></g>`);
    out.push(`<path d="M${r1(L.cx)} ${r1(L.divider - 4)} l4 4 -4 4 -4 -4 Z" fill="${P.gold}" fill-opacity="0.5"/>`);
    return out.join('\n');
  }

  function meterBar(L, x, norm, holdNorm, colour) {
    const out = [];
    const cells = L.compact ? 20 : 24;
    const row = L.meterH / cells;
    const bar = row * 0.34;
    const gap = L.barW * 0.09;
    out.push(`<rect x="${r1(x)}" y="${r1(L.meterTop)}" width="${L.barW}" height="${r1(L.meterH)}" rx="2" fill="${P.inkDeep}" fill-opacity="0.72" stroke="${P.hair}" stroke-width="1"/>`);
    for (let i = 0; i < cells; ++i) {
      const y = L.meterBottom - (i + 1) * row + (row - bar) * 0.5;
      const seg = (i + 0.5) / cells;
      if (seg <= norm) {
        const aboveZero = seg > dbNorm(0);
        out.push(`<rect x="${r1(x + 1.5)}" y="${r1(y)}" width="${r1(L.barW - 3)}" height="${r1(bar)}" fill="${aboveZero ? P.vermilion : colour}"/>`);
      } else {
        out.push(`<rect x="${r1(x + 1.5)}" y="${r1(y)}" width="${r1(L.barW * 0.5 - gap)}" height="${r1(bar)}" fill="${P.track}"/>`);
        out.push(`<rect x="${r1(x + L.barW * 0.5 + gap)}" y="${r1(y)}" width="${r1(L.barW * 0.5 - gap)}" height="${r1(bar)}" fill="${P.track}"/>`);
      }
    }
    const hy = L.meterBottom - L.meterH * holdNorm;
    out.push(`<rect x="${r1(x - 2)}" y="${r1(hy - 1)}" width="${r1(L.barW + 4)}" height="2" fill="${P.paper}" fill-opacity="0.9"/>`);
    return out.join('\n');
  }

  function meters(L) {
    const out = [];
    const inNorm = dbNorm(STATE.inLevelDb), outNorm = dbNorm(STATE.outLevelDb);
    const inHold = dbNorm(STATE.inPeakDb), outHold = dbNorm(STATE.outPeakDb);
    const ticks = [12, 6, 0, -6, -12, -18, -24, -30, -36, -42, -48, -54, -60];
    const major = L.meterH >= 170 ? [12, 6, 0, -6, -12, -18, -24, -36, -48, -60]
      : L.meterH >= 108 ? [0, -12, -24, -36, -48, -60]
        : [0, -12, -24, -48];

    for (const db of ticks) {
      const y = L.meterBottom - L.meterH * dbNorm(db);
      const isZero = db === 0;
      const isMajor = major.indexOf(db) >= 0;
      const col = isZero ? P.gold : P.paper;
      const op = isZero ? 0.55 : isMajor ? 0.13 : 0.06;
      out.push(`<g stroke="${col}" stroke-opacity="${op}" stroke-width="1"><line x1="${r1(L.inBarX - 7)}" y1="${r1(y)}" x2="${r1(L.scaleX1 - 3)}" y2="${r1(y)}"/>` +
        `<line x1="${r1(L.scaleX2 + 3)}" y1="${r1(y)}" x2="${r1(L.groupR + 7)}" y2="${r1(y)}"/></g>`);
      if (isMajor) {
        out.push(`<text class="mono" x="${r1(L.cx)}" y="${r1(y + 3)}" fill="${isZero ? P.gold : P.muted}" font-size="${L.compact ? 8 : 9}" text-anchor="middle">${db > 0 ? '+' + db : db === 0 ? '0' : '\u2212' + Math.abs(db)}</text>`);
      }
      if (isZero) out.push(`<circle cx="${r1(L.cx - L.scaleW / 2 - 1)}" cy="${r1(y)}" r="1.6" fill="${P.gold}"/>`);
    }

    out.push(meterBar(L, L.inBarX, inNorm, inHold, P.jade));
    out.push(meterBar(L, L.outBarX, outNorm, outHold, P.yangPaper));
    out.push(`<text class="cap" x="${r1(L.inBarX + L.barW / 2)}" y="${r1(L.meterTop - 6)}" fill="${P.jade}" font-size="9" text-anchor="middle" letter-spacing="1">IN</text>`);
    out.push(`<text class="cap" x="${r1(L.outBarX + L.barW / 2)}" y="${r1(L.meterTop - 6)}" fill="${P.celadon}" font-size="9" text-anchor="middle" letter-spacing="1">OUT</text>`);

    const chips = [
      { x: L.chipL, text: `IN  ${fmtDb(STATE.inPeakDb)} dB`, col: P.jade },
      { x: L.chipR, text: `OUT ${fmtDb(STATE.outPeakDb)} dB`, col: P.celadon }
    ];
    for (const c of chips) {
      out.push(`<g><rect x="${r1(c.x)}" y="${r1(L.chipY)}" width="${r1(L.chipW)}" height="${L.chipH}" rx="3" fill="${P.paper}" fill-opacity="0.045" stroke="${P.hair}"/>` +
        `<text class="mono" x="${r1(c.x + L.chipW / 2)}" y="${r1(L.chipY + 14.5)}" fill="${c.col}" font-size="${L.compact ? 9 : 10}" text-anchor="middle">${c.text}</text></g>`);
    }
    const delta = STATE.outPeakDb - STATE.inPeakDb;
    out.push(`<circle cx="${r1(L.cx - 34)}" cy="${r1(L.deltaY - 4)}" r="2.2" fill="${P.vermilion}"/>`);
    out.push(`<text class="mono" x="${r1(L.cx + 4)}" y="${r1(L.deltaY)}" fill="${P.gold}" font-size="10" text-anchor="middle">\u0394 ${delta >= 0 ? '+' : '\u2212'}${Math.abs(delta).toFixed(1)} dB</text>`);
    return out.join('\n');
  }

  function smallKnob(L, cx, cy, caption, value, angle) {
    const out = [];
    out.push(`<text class="cap" x="${r1(cx)}" y="${r1(L.stripY + 12)}" fill="${P.muted}" font-size="9" text-anchor="middle" letter-spacing="1.4">${caption}</text>`);
    out.push(`<circle cx="${r1(cx)}" cy="${r1(cy)}" r="20" fill="${P.inkDeep}" stroke="${P.hair}"/>`);
    out.push(`<path d="${arc(cx, cy, 16, 225, 495)}" fill="none" stroke="${P.track}" stroke-width="2.5"/>`);
    out.push(`<path d="${arc(cx, cy, 16, 225, angle)}" fill="none" stroke="${P.jade}" stroke-opacity="0.85" stroke-width="2.5" stroke-linecap="round"/>`);
    const [tx, ty] = polar(cx, cy, 12, angle);
    out.push(`<line x1="${r1(cx)}" y1="${r1(cy)}" x2="${r1(tx)}" y2="${r1(ty)}" stroke="${P.paper}" stroke-width="2" stroke-linecap="round"/>`);
    out.push(`<circle cx="${r1(cx)}" cy="${r1(cy)}" r="2.2" fill="${P.paper}" fill-opacity="0.7"/>`);
    out.push(`<text class="mono" x="${r1(cx)}" y="${r1(L.stripY + 78)}" fill="${P.paper}" font-size="10" text-anchor="middle">${value}</text>`);
    return out.join('\n');
  }

  function pill(x, y, w, h, label, on, lampOnly) {
    const out = [];
    out.push(`<g><rect x="${r1(x)}" y="${r1(y)}" width="${r1(w)}" height="${h}" rx="${h / 2}" fill="${on ? P.jade : P.inkDeep}" fill-opacity="${on ? 0.13 : 0.72}" stroke="${on ? P.jade : P.hair}" stroke-opacity="${on ? 0.65 : 1}"/>`);
    out.push(`<circle cx="${r1(x + 15)}" cy="${r1(y + h / 2)}" r="4.5" fill="${on ? P.jade : '#3A4A47'}" fill-opacity="${on ? 1 : 0.8}"/>`);
    if (!lampOnly) out.push(`<text class="cap" x="${r1(x + w / 2 + 7)}" y="${r1(y + h / 2 + 3.5)}" fill="${on ? P.paper : P.muted}" font-size="9" text-anchor="middle" letter-spacing="0.8">${label}</text>`);
    out.push(`</g>`);
    return out.join('');
  }

  function strip(L) {
    const out = [];
    const y = L.stripY - 6;
    out.push(`<g stroke="${P.gold}" stroke-opacity="0.22"><line x1="${L.stageX}" y1="${y}" x2="${r1(L.cx - 40)}" y2="${y}"/>` +
      `<line x1="${r1(L.cx + 40)}" y1="${y}" x2="${L.stageR}" y2="${y}"/></g>`);
    out.push(`<path d="M${r1(L.cx)} ${y - 4} l4 4 -4 4 -4 -4 Z" fill="${P.gold}" fill-opacity="0.45"/>`);

    const kc = [L.stageX + 38, L.stageX + 128, L.stageX + 218];
    const kcy = L.stripY + 40;
    out.push(smallKnob(L, kc[0], kcy, 'INPUT', '0.0 dB', 250));
    out.push(smallKnob(L, kc[1], kcy, 'MIX', '100 %', 400));
    out.push(smallKnob(L, kc[2], kcy, 'OUTPUT', '0.0 dB', 250));

    const u = L.unitW, g = 8;
    const py = L.stripY + 22, ph = 32;
    let x = L.rightStart;
    const wAuto = u * 1.15, wAnalog = u, wBypass = u, wQuality = u * 1.3, wMatch = u * 1.35;
    out.push(pill(x, py, wAuto, ph, 'AUTO GAIN', true, false)); x += wAuto + g;
    out.push(pill(x, py, wAnalog, ph, 'ANALOG', false, false)); x += wAnalog + g;
    out.push(pill(x, py, wBypass, ph, 'BYPASS', false, false)); x += wBypass + g;
    const qx = x;
    out.push(combo(qx, py, wQuality, ph, 'NORMAL', 'QUALITY')); x += wQuality + g;
    out.push(`<text class="mono" x="${r1(x + wMatch / 2)}" y="${r1(py + 21)}" fill="${P.paper}" font-size="11" text-anchor="middle" letter-spacing="0.4">MATCH \u22120.7 dB</text>`);
    return out.join('\n');
  }

  function annotations(L) {
    // Callouts sit beside their targets so they never hide a dB label or readout.
    const m = [
      [L.modX2 - 14, L.divider - 12, '1'],
      [L.inBarX - 14, L.meterBottom - L.meterH * dbNorm(0), '2'],
      [L.outBarX + L.barW + 16, L.meterBottom - L.meterH * dbNorm(STATE.outPeakDb), '3'],
      [L.cx + 46, L.deltaY - 4, '4'],
      [L.stageX + 16, L.macroY + 8, '5'],
      [286, 49, '6'],
      [L.cx + 60, L.stripY - 6, '7']
    ];
    return `<g id="annotations">` + m.map((p) =>
      `<g><circle cx="${r1(p[0])}" cy="${r1(p[1])}" r="10" fill="${P.inkDeep}" stroke="${P.gold}" stroke-width="1.2"/>` +
      `<text class="mono" x="${r1(p[0])}" y="${r1(p[1] + 3.5)}" fill="${P.gold}" font-size="10" text-anchor="middle">${p[2]}</text></g>`
    ).join('') + `</g>`;
  }

  function render(W, H, opts) {
    opts = opts || {};
    const L = layout(W, H);
    const out = [];
    out.push(`<svg xmlns="http://www.w3.org/2000/svg" width="${W}" height="${H}" viewBox="0 0 ${W} ${H}" role="img" aria-label="YinYeng proposed editor ${W} by ${H}">`);
    out.push(defs());
    out.push(background(L));
    out.push(stageFrame(L));
    out.push(header(L));
    out.push(couplets(L));
    out.push(dial(L, true, STATE.yin));
    out.push(dial(L, false, STATE.yang));
    out.push(modulePanel(L));
    out.push(meters(L));
    out.push(strip(L));
    if (opts.annotate) out.push(annotations(L));
    out.push(`</svg>`);
    return out.join('\n');
  }

  return { render, layout, PALETTE: P, STATE };
});
