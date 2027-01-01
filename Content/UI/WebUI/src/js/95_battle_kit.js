// 95_battle_kit.js — As peças que o menu (96_battle.js) e o HUD (97_battle_hud.js) da luta dividem: o card do herói, a placa do
// inimigo, as barras, os dígitos e o cache das imagens. Só desenho.

window.BattleKit = (function () {
    const IMG = 'images/battle/v2/';
    /** Quem tem retrato e o estilhaço da cor dele; os outros saem com o card sem rosto. */
    const FACES = { Vahn: 'ember', Noa: 'gale', Gala: 'storm' };
    const IMAGES = ['bar_frame', 'blade_down', 'blade_hot', 'blade_left', 'blade_off', 'blade_right', 'blade_up', 'pad', 'panel', 'plate',
        'plate_bronze', 'plate_gold', 'shard_ember', 'shard_gale', 'shard_storm', 'vahn', 'noa', 'gala', 't_aqua', 't_azure', 't_crimson',
        't_ember', 't_gold', 't_ink', 't_jade', 't_lapis', 't_rose', 't_silver', 't_sun'];
    const SHIELD = '<svg class="guard" viewBox="0 0 24 28"><path d="M12 1 23 5v8c0 7-5 11.5-11 14C6 24.500 1 20 1 13V5z"/></svg>';

    const el = id => document.getElementById(id);
    const esc = text => String(text === undefined || text === null ? '' : text)
        .replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;').replace(/"/g, '&quot;');

    /** Escreve só quando muda: reescrever igual recomeçaria as animações de entrada. Devolve se escreveu. */
    function set(node, html) {
        if (!node || node._html === html) return false;
        node._html = html;
        node.innerHTML = html;
        return true;
    }

    let images = null;
    /** Guardadas aqui, as imagens já estão decodificadas quando a tela aparece. Só a partir da primeira luta. */
    function preload() {
        if (images) return;
        images = IMAGES.concat(ArtBanner.images).map(n => IMG + n + '.png').map(src => { const i = new Image(); i.src = src; return i; });
        const all = document.createElement('div');             // os dez algarismos do golpe, desenhados antes do primeiro
        all.innerHTML = digits(1234567890);
        images.push(all);
    }

    const ratio = (cur, max) => max > 0 ? Math.max(0, Math.min(1, cur / max)) : 0;
    const low = (cur, max) => cur < max * .4 ? ' low' : '';
    const stat = (kind, cur, max, extra) => `<div class="stat ${kind}${extra || ''}" style="--v:${ratio(cur, max)}"><div class="n"><i>${kind.toUpperCase()}</i><em></em>` +
        `<b>${cur | 0}</b><s>/ ${max | 0}</s></div><div class="track"><div class="trail"></div><div class="fill"></div><div class="ghost"></div></div></div>`;
    const lv = n => n === undefined ? '' : `<span class="lv">Lv<b>${n | 0}</b></span>`;

    /** O card de um herói. o = { x (o canto esquerdo no canvas), delay, guard, above (html em cima do card) }. Sem mp / ap, só o HP. */
    const ZOOM = .84, WIDTH = 620;                             // = o zoom do card no 96_battle.css
    function heroPlate(h, o) {
        const shard = FACES[h.name], face = h.name.toLowerCase();
        const pair = (h.mp === undefined ? '' : stat('mp', h.mp, h.maxmp)) + (h.ap === undefined ? '' : stat('ap', h.ap, h.maxap, h.ap >= h.maxap ? ' full' : ''));
        return `<div class="plate${shard ? '' : ' noface'}${h.alive === false ? ' down' : ''}" style="--w:${WIDTH}px;left:${o.x / ZOOM}px;animation-delay:${o.delay || 0}s">` +
            `<img class="bg" src="${IMG}plate.png">` + (shard ? `<img class="shard" src="${IMG}shard_${shard}.png"><img class="face ${face}" src="${IMG}${face}.png">` : '') +
            `${o.above || ''}<div class="body"><div class="who"><span class="name">${esc(h.name)}</span>${o.guard ? SHIELD : ''}${lv(h.lv)}</div>` +
            stat('hp', h.hp, h.maxhp, low(h.hp, h.maxhp)) + (pair ? `<div class="pair">${pair}</div>` : '') + '</div></div>';
    }
    /** O x do card no canto direito, e o do card i de n na fila de baixo. */
    const cornerX = () => 1920 - 36 - WIDTH * ZOOM;
    const rowX = (i, n) => 960 + (i - (n - 1) / 2) * (WIDTH * ZOOM + 40) - WIDTH * ZOOM / 2 + 12;

    const icon = e => e.el ? `<img class="ico" src="${IMG}el_${e.el}.png">` : '';
    /** O primeiro da família não mostra level: só do 2 para cima, como no original. */
    const foeLv = e => e.lv > 1 ? lv(e.lv) : '';
    const foePlate = (e, x) => `<div class="plate foe" style="left:${x}px"><img class="bg" src="${IMG}plate.png"><div class="body"><div class="who">${icon(e)}` +
        `<span class="name">${esc(e.name)}</span>${e.capture ? `<img class="ico" src="${IMG}capture.png">` : ''}${foeLv(e)}</div>${stat('hp', e.hp, e.maxhp, low(e.hp, e.maxhp))}</div></div>`;

    // O algarismo de um golpe com o degradê do original (vermelho -> amarelo), em duas imagens: o contorno com a sombra e a letra. O
    // Ultralight não pinta degradê em texto, a máscara do CSS fura a página (na luta ela é transparente) e o contorno de texto pisca
    // enorme dentro de um scale. Então a fonte desenha cada algarismo num canvas, uma vez, e o degradê entra só em cima da letra.
    // 120 x 150 (no dobro), com a letra de 132 px em (20, 115): o .dg do 97_battle_hud.css conta com isso
    const glyphs = {};
    function glyph(d) {
        if (glyphs[d]) return glyphs[d];
        const make = (paint) => {
            const c = document.createElement('canvas'), x = c.getContext('2d');
            c.width = 240;
            c.height = 300;
            x.scale(2, 2);
            x.font = 'italic 700 132px GrenzeNum';
            paint(x);
            return c.toDataURL();
        };
        let width = 0;
        const back = make((x) => {
            width = x.measureText(d).width;
            x.fillStyle = 'rgba(0, 0, 0, .55)';
            x.fillText(d, 27, 124);
            x.fillStyle = '#292929';
            for (let i = 0; i < 16; i++) x.fillText(d, 20 + 4.2 * Math.cos(i * Math.PI / 8), 115 + 4.2 * Math.sin(i * Math.PI / 8));
        });
        const face = make((x) => {
            x.fillStyle = '#f6de6a';
            x.fillText(d, 20, 115);
            const g = x.createLinearGradient(0, 30, 0, 115);
            [[0, '#a42008'], [.12, '#a42008'], [.92, '#f6de6a'], [1, '#f6de6a']].forEach(([at, color]) => g.addColorStop(at, color));
            x.globalCompositeOperation = 'source-atop';
            x.fillStyle = g;
            x.fillRect(0, 0, 120, 150);
        });
        return (glyphs[d] = `<span class="dg" style="width:${(width / 132).toFixed(4)}em"><img class="dg-a" src="${back}"><img class="dg-b" src="${face}"><img class="dg-c" src="${face}"></span>`);
    }
    const digits = (value) => String(Math.max(value | 0, 0)).split('').map(glyph).join('');

    /** UM ponto de saída: o aperto vai ao C++, que confere tudo (regra 22). */
    function send(action, a, b) {
        const bridge = getBridge();
        if (bridge && typeof bridge.onbattleinput === 'function') bridge.onbattleinput(action, a | 0, b | 0);
        else log(`Battle: '${action}' ${a | 0},${b | 0} (ponte offline)`);
    }

    return { IMG, el, esc, set, preload, ratio, low, stat, lv, heroPlate, cornerX, rowX, icon, foeLv, foePlate, digits, send };
})();
