// 95_battle_banner.js — O banner "NEW / HYPER / SUPER / MIRACLE ARTS!!" do dash especial. Só desenha.
//
//   const b = ArtBanner.play(box, 'hyper');   // box = um elemento do tamanho do canvas (1920 x 1080)
//   b.stop();   // a saída (OUT_S) e some          b.kill();   // some já
//
// Um talho cruza a tela e se parte em dois fios que se afastam; as duas palavras deslizam de dentro dele, uma de cada lado, e batem de
// frente. Na saída os fios voltam e fecham em cima delas. A conta é fechada no tempo: draw(t, o) dá o quadro inteiro.
//
// O que pesa no Ultralight é pintar texto e canvas a cada quadro. Aqui a palavra é: a imagem do contorno, a textura correndo num
// clip-path com a forma das letras e a imagem do brilho (Extras/generate_art_banners.py); lâminas e estilhaços são um path por cor.

window.ArtBanner = (function () {
    const G = window.BANNER_GLYPHS, SIZE = G.size, PAD = G.pad, IMG = 'images/battle/v2/';
    /** A textura de cada palavra é a do bloco daquele tipo de Art na barra (.k-* do 96_battle.css; NEW = a Art comum). ARTS!! é neutro. */
    const PAL = {
        hyper: { tex: 'ember', hot: '#ffc27a', edge: '#ff4a1c', deep: '#7a0a12' },
        super: { tex: 'rose', hot: '#ffe6fb', edge: '#ff45c8', deep: '#4c0a6a' },
        miracle: { tex: 'sun', hot: '#fff6c8', edge: '#ffb01f', deep: '#6b2a00' },
        new: { tex: 'aqua', hot: '#e2fdff', edge: '#35d6ff', deep: '#0a4a7a' },
        arts: { tex: 'silver', hot: '#ffffff', edge: '#d5def5', deep: '#3a4468' }
    };
    /** Os instantes (s): o talho se abre, as palavras batem (o som UI_Art_Banner tem a batida neste ponto), quanto dura a saída. */
    const CUT = .13, HIT = .36, OUT_S = .26;
    /** A inclinação (rad). O lugar na tela é o .ab do CSS. */
    const TILT = -.075;
    /** Meia largura do recorte (sobra dos dois lados da tela) e o lado da textura. */
    const HALF = 1300, TILE = Math.round(384 * SIZE);
    const GHOSTS = 2;

    const at = (t, a, b) => Math.max(0, Math.min(1, (t - a) / (b - a)));
    const mix = (a, b, k) => a + (b - a) * k;
    const outC = k => 1 - Math.pow(1 - k, 3), outX = k => k >= 1 ? 1 : 1 - Math.pow(2, -10 * k);
    const rnd = s => { const v = Math.sin(s * 127.1 + 11.7) * 43758.5453; return v - Math.floor(v); };
    const n = v => v.toFixed(1);
    const move = (x, y) => `translate(${n(x)}px, ${n(y)}px)`;

    /** Um polígono (pontos em volta de 0,0) girado e posto em x, y: o pedaço de path dele. */
    function shape(points, x, y, ang) {
        const c = Math.cos(ang), s = Math.sin(ang);
        return 'M' + points.map(([a, b]) => n(x + a * c - b * s) + ' ' + n(y + a * s + b * c)).join('L') + 'Z';
    }
    /** Lâmina: um losango comprido, afiado nas duas pontas. */
    const blade = (x, y, len, th, ang) => len < 1 || th < .3 ? '' :
        shape([[-len / 2, 0], [-len * .12, -th / 2], [len * .3, -th * .34], [len / 2, 0], [len * .12, th / 2], [-len * .3, th * .34]], x, y, ang);

    /** Estilhaços: from(s) -> [x, y, ângulo]; put(cor 0..3, path) recebe cada um. */
    function shards(t, count, seed, power, from, put) {
        if (t <= 0 || t > .72) return;
        for (let i = 0; i < count; i++) {
            const s = seed + i * 7.3, life = .3 + .42 * rnd(s + 1);
            if (t > life) continue;
            const p = from(s, i), a = p[2] + (rnd(s + 2) - .5) * .9, v = (500 + 1500 * Math.pow(rnd(s + 3), 2)) * power, slow = Math.exp(-5 * t), k = (1 - slow) / 5;
            const q = 1 - t / life, len = (26 + 70 * rnd(s + 4)) * q * Math.min(1, t * 22 + .2), th = (5 + 11 * rnd(s + 5)) * q;
            const vx = Math.cos(a) * v, vy = Math.sin(a) * v;
            put(i % 4, shape([[len, 0], [-len * .25, -th / 2], [-len * .6, 0], [-len * .25, th / 2]],
                p[0] + vx * k, p[1] + vy * k + 420 * t * t, Math.atan2(vy * slow + 840 * t, vx * slow)));
        }
    }
    /** O tremor de uma pancada em t = 0. */
    const quake = (t, power) => { if (t < 0 || t > .32) return [0, 0]; const q = power * Math.pow(1 - t / .32, 2); return [Math.sin(t * 95) * q, Math.cos(t * 81) * q * .7]; };

    function wordHtml(key) {
        const g = G.words[key], box = `width:${n(g.w * SIZE)}px;height:${n(g.h * SIZE)}px`, cut = `${box};clip-path:path('${g.d}')`;
        let html = '';
        for (let i = 0; i < GHOSTS; i++) html += `<div class="ab-ghost" style="${cut};background:${PAL[key].hot}"></div>`;
        return html + `<div class="ab-word" style="${box}"><img src="${IMG}ab_${key}_back.png"><div style="${cut}">` +
            `<div class="ab-tex" style="background-image:url(${IMG}t_${PAL[key].tex}.png);background-size:${TILE}px ${TILE}px;margin:-${TILE}px 0 0 -${TILE}px"></div>` +
            `<div class="ab-heat" style="background:${PAL[key].hot}"></div></div><img src="${IMG}ab_${key}_rim.png"></div>`;
    }

    function play(box, key) {
        const A = G.words[key], B = G.words.arts, pa = PAL[key], pb = PAL.arts;
        // de baixo para cima
        const COLORS = [pa.deep, pb.deep, pa.edge, pb.edge, pa.hot, pb.hot, '#fff'], DEEP = 0, EDGE = 2, HOT = 4, WHITE = 6;
        const root = document.createElement('div');
        root.className = 'ab';
        root.innerHTML = `<div class="ab-cut" style="left:${-HALF}px;width:${HALF * 2}px"><div class="ab-in" style="left:${HALF}px"><div>${wordHtml(key)}</div><div>${wordHtml('arts')}</div></div></div>` +
            `<svg width="10" height="10">${COLORS.map(c => `<path fill="${c}"/>`).join('')}</svg>`;
        box.append(root);
        const cut = root.children[0], inner = cut.children[0], svg = root.children[1], paths = Array.from(svg.children);
        const words = Array.from(inner.children).map(w => ({ ghosts: Array.from(w.querySelectorAll('.ab-ghost')), body: w.querySelector('.ab-word'), tex: w.querySelector('.ab-tex'), heat: w.querySelector('.ab-heat') }));

        // tudo daqui para baixo em px de antes do SIZE, com o 0,0 no meio do banner
        const tot = (A.w - PAD * 2) + (B.w - PAD * 2) * .52, ax = -tot / 2 - PAD, bx = tot / 2 - B.w + PAD, ay = -280, by = -28;

        function draw(t, o) {
            const e = o >= 0 ? Math.pow(at(o, 0, .24), 3) : 0, out = o >= 0;
            const open = t < CUT ? 0 : outC(at(t, CUT, HIT)) * (1 - e), spread = at(t, CUT, HIT + .06), h = 264 * open, hit = t - HIT, k = at(t, HIT, HIT + .3);
            const q1 = quake(t - CUT, 14), q2 = quake(hit, 32);
            root.style.transform = `${move((q1[0] + q2[0]) * SIZE, (q1[1] + q2[1]) * SIZE)} rotate(${TILT}rad)`;

            // cada palavra vem do seu lado, bate, recua e segue andando devagar
            const off = hit < 0 ? mix(-860, 46, Math.pow(at(t, CUT, HIT), 1.6)) : 46 * (1 - outC(at(t, HIT, HIT + .16))) - Math.sin(k * Math.PI) * 46 * (1 - k) + hit * 9;
            const half = spread < 1 || out ? h * SIZE : 400;
            cut.style.display = open > .01 ? '' : 'none';
            cut.style.top = n(-half) + 'px';
            cut.style.height = n(half * 2) + 'px';
            inner.style.transform = `${move(0, half)} scale(1, ${mix(.45, 1, open).toFixed(3)})`;
            const heat = hit < 0 ? .55 : .95 * (1 - at(t, HIT, HIT + .28)), trail = hit < 0 || out;
            words.forEach((w, i) => {
                const x = i ? bx : ax, y = i ? by : ay, side = i ? -1 : 1, d = off - e * 420;
                w.ghosts.forEach((g, j) => {
                    g.style.display = trail ? '' : 'none';
                    if (trail) g.style.transform = move((x + side * (d - (j + 1) * 80 * (out ? -1 : 1))) * SIZE, y * SIZE);
                });
                w.body.style.transform = move((x + side * d) * SIZE, y * SIZE);
                w.tex.style.transform = move(-((t * 210 * SIZE) % TILE), (t * 40 * SIZE) % TILE);
                w.heat.style.opacity = heat.toFixed(3);
            });

            const d = COLORS.map(() => ''), S = SIZE, px = 120 * S;
            if (k > 0 && k < 1) {                              // o X da pancada
                d[HOT + 1] += blade(px, 0, 1240 * S * outX(k * 1.4), 60 * S * (1 - k), -.5);
                d[EDGE] += blade(px, 0, 1000 * S * outX(k * 1.4), 44 * S * (1 - k), .95);
            }
            const of = side => (c, path) => { d[(c === 0 ? HOT : c === 3 ? DEEP : EDGE) + side] += path; };
            const burst = (dir, spreadA) => s => [px + (rnd(s) - .5) * 260 * S, 0, dir + (rnd(s + 9) - .5) * spreadA];
            shards(hit, 30, 17, 1.35 * S, burst(Math.PI, 2.6), of(0));
            shards(hit, 26, 57, 1.35 * S, burst(0, 2.6), of(1));
            shards(t - CUT, 26, 2100, .9 * S, (s, i) => [1920 * (rnd(s) - .5), 0, (i % 2 ? 1 : -1) * (Math.PI / 2 + rnd(s + 8) - .5)], of(0));
            // o talho; os dois fios que se afastam; na saída, os fios que voltam e fecham
            const z = 1 - at(t, CUT, CUT + .12), c = outC(at(t, 0, CUT));
            if (z > 0) {
                d[EDGE] += blade(mix(-1160, 0, c), 0, 2300 * c, 20 * z, 0);
                d[WHITE] += blade(mix(-1160, 0, c), 0, 2300 * c, 8 * z, 0);
            }
            const f = out ? Math.sin(e * Math.PI) : t < CUT ? 0 : 1 - spread, len = out ? mix(.6, 1.1, e) : mix(1, .5, spread);
            if (f > 0) [-1, 1].forEach((side, i) => {
                d[EDGE + i] += blade(0, side * h * S, 2200 * len, 16 * f, 0);
                d[WHITE] += blade(0, side * h * S, 1900 * len, 6 * f, 0);
            });
            const any = d.some(v => v);
            svg.style.display = any ? '' : 'none';
            if (any) d.forEach((v, i) => paths[i].setAttribute('d', v || 'M0 0'));
        }

        let t = 0, o = -1, last = Date.now(), dead = false;
        const kill = () => { dead = true; root.remove(); };
        // setTimeout e não requestAnimationFrame: no jogo ele para no quadro em que nada muda (ARCHITECTURE.md, regra 2)
        const frame = () => {
            if (dead) return;
            const now = Date.now(), dt = Math.min(now - last, 60) / 1000;
            last = now;
            t += dt;
            if (o >= 0) o += dt;
            if (o > OUT_S) { kill(); if (typeof kickUIRepaint === 'function') kickUIRepaint(); return; }
            draw(t, o);
            setTimeout(frame, 15);
        };
        draw(0, -1);
        setTimeout(frame, 15);
        return { stop() { if (o < 0) o = 0; }, kill, draw(a, b) { dead = true; draw(a, b === undefined ? -1 : b); } };
    }

    return { play, images: Object.keys(PAL).map(k => [`ab_${k}_back`, `ab_${k}_rim`]).reduce((a, b) => a.concat(b), []) };
})();
