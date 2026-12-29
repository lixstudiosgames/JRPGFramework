// 98_muscledome.js - Muscle Dome (o modo de lutas em sequência; plano em Docs/MUSCLE_DOME.md)
//
// A seção não tem fundo: no jogo ela fica sobre a câmera que filma a parede do mapa.
// Fluxo: open() → "Welcome to the Muscle Dome!" sobre preto → título + placas dos cursos (+ Multiplayer / Options
// embaixo) → curso → lutador → 'start' → roundCard(n) → luta → tally() → roundCard(n+1) ... → courseClear() ou
// gameOver() → menu(). Não existe saída do menu: o modo é o build inteiro.
//
// C++ → JS
//   JRPGMuscleDome.open({courses, fighters, lang, intro})
//       courses:  [{key, name?, rounds, stars, kind, bonus?}]   kind: '' | 'boss' | 'infinity' (sem fim: rounds não conta)
//                 bonus: o reforço em %, número ou {vahn: 80, noa: 95, gala: 65} por lutador: o selo da placa do lutador
//       fighters: [{key, name?}] (padrão Vahn, Noa, Gala; a foto é images/<key>.png)
//       lang:     código do idioma salvo ('en', 'pt'...); intro: false = direto nas placas, sem o Welcome
//       ranks:    o ranking deste PC: [{course, fighter, points, time?, hits?, rounds?, name?}] (course e fighter são keys; time = ms das
//                 lutas somadas, hits = a maior combo; rounds = os vencidos, só no Infinity; dos cursos, só os completos); o painel
//                 ordena (pontos, depois menos tempo) e mostra até 100
//       online:   {mode} o ranking online: -1 = ainda não perguntou (os termos abrem antes das placas), 0 = desligado,
//                 2 = aceitou (1 = só o ranking, de uma versão de teste)
//       version:  a versão no rodapé
//       settings: {quality: 0-3 (-1 = personalizada), res: '1920x1080', resList, desktop, mode: 0 cheia / 1 janela cheia / 2 janela,
//                 master, music, sfx: 0-100}: as opções como estão agora
//       Nomes sem 'name' vêm do arquivo de idioma (course_<key>, fighter_<key>).
//   JRPGMuscleDome.roundCard(n)          ROUND n (+ FIGHT! só no round 1)
//   JRPGMuscleDome.tally({round, hp, hpMax, rows: {round, turns, outcome}, points, total})
//       hp = HP antes da recuperação; rows = HP recuperado por linha (no Infinity só {recovery}); points = do round; total = já somado
//   JRPGMuscleDome.courseClear({total, time?, hits?, register?, note?})  ·   JRPGMuscleDome.gameOver({rounds, total, register?, note?}?)
//       (com o placar no Infinity). register = {name}: depois do placar vem o teclado do nome, já com esse; note = 'offline':
//       a corrida começou sem o servidor e fica só no ranking deste PC
//   JRPGMuscleDome.registered({status, place?, placeAll?, points?})  a resposta ao 'register': ok, review (espera aprovação), queued
//       (sem conexão, vai depois), rejected, update (versão velha), ou bad_name / name_taken (volta ao teclado)
//   JRPGMuscleDome.onlineRanks(aba, {top, me} | null)  a resposta ao 'ranks': as linhas já em ordem, com name e mine (é do jogador);
//       me = a melhor dele nesta aba, com place. null = sem conexão
//   JRPGMuscleDome.setCourses(courses)   chegou um balanceamento novo: os cursos de novo, no formato do open
//   JRPGMuscleDome.setSettings(settings) as opções que ficaram valendo, depois de um 'setting' display
//   JRPGMuscleDome.menu()                volta às placas (com a batida do título), sem o Welcome
//   JRPGMuscleDome.setRanks(ranks)       troca o ranking deste PC (antes do menu(), depois de uma corrida)
//   JRPGMuscleDome.close()   ·   JRPGMuscleDome.preview({lose}) (teste no navegador; lose = perde nesse round)
// JS → C++   bridge.onmuscledome(action, a, b)
//   'start', curso, lutador     os índices escolhidos: monte o grupo e chame roundCard(1)
//   'round_done', n             o cartão acabou e a seção já se fechou (estado hud_only): a luta pode começar
//   'tally_done', n             chame roundCard(n + 1) ou courseClear()
//   'clear_done' · 'gameover_done'   chame menu()
//   'menu_shown'                as placas entraram: a música do menu
//   'online', modo              a resposta do consentimento, ou a troca nas opções (0, 1 ou 2)
//   'register', nome            mande a corrida que acabou com este nome e chame registered(); '' = ele não quis
//   'feedback', tipo, texto    ('bug', 'idea', 'balance', 'other') envie e responda com feedbackSent('ok' | 'offline' | 'wait' | 'short')
//   'ranks', aba                ('all' ou a key do curso) peça ao servidor e chame onlineRanks()
//   'language', código          o jogador trocou o idioma nas opções: salvar
//   'setting', nome, valor      master / music / sfx 0-100 e quality 0-3 (na hora); display 'LxA:modo' (no confirmar)
//
// Ranking: o online e o deste PC (Y / R troca). Aba Geral primeiro (todos os cursos, mais pontos no topo), depois uma por
// curso; a do Infinity mostra o round.
//
// Entrada: só pelas ações semânticas do handleUIInput (o C++ traduz teclado e controle, com os remaps).
// Textos: src/lang/muscledome.<código>.js, um arquivo por idioma. Sons: Next / Select / Cancel e os SFX/VO_MD_*.

window.JRPGMuscleDome = (function () {

    // As falas do narrador vão até VO_MD_Round_16; dali em diante o cartão aparece sem voz
    const MAX_ROUNDS = 16;
    // Durações das falas (segundos * 1000): o som toca pela ponte e o JS não sabe quando ele acaba
    const VO_MS = { welcome: 3650, round: 2450, fight: 1950, gameover: 2240 };
    // O forte e o fraco de cada lutador (o crescimento deles: a Gala bate e aguenta mas é lenta, a Noa é rápida e tem mais
    // blocos de Arts mas pouco HP, o Vahn bate e corre acima da média mas defende um pouco abaixo). [stat, +1 / -1 / 0]
    const DEFAULT_TRAITS = {
        vahn: [['atk', 1], ['spd', 1], ['def', -1]],
        noa: [['spd', 1], ['agl', 1], ['hp', -1]],
        gala: [['atk', 1], ['hp', 1], ['spd', -1]],
    };
    const DEFAULT_FIGHTERS = [{ key: 'vahn' }, { key: 'noa' }, { key: 'gala' }];
    // Só para o preview: os bônus achados pelo Extras/muscle_dome_sim.py (parte 7 do MUSCLE_DOME.md)
    const PREVIEW_COURSES = [
        { key: 'beginner', rounds: 8, stars: 1, kind: '' },
        { key: 'expert', rounds: 8, stars: 2, kind: '' },
        { key: 'master', rounds: 13, stars: 3, kind: '' },
        { key: 'boss', rounds: 15, stars: 0, kind: 'boss', bonus: { vahn: 80, noa: 95, gala: 65 } },
        { key: 'infinity', rounds: 0, stars: 0, kind: 'infinity' },
    ];
    // Só para o preview: pontuações inventadas na escala da pontuação própria (parte 7) para ver o painel cheio
    const PREVIEW_RANKS = [
        { course: 'beginner', fighter: 'vahn', points: 14773, time: 402310, hits: 11, name: 'Caruban' },
        { course: 'beginner', fighter: 'noa', points: 14652, time: 377800, hits: 17 },
        { course: 'beginner', fighter: 'gala', points: 13394, time: 455120, hits: 9, name: 'Tetsu' },
        { course: 'expert', fighter: 'gala', points: 28415, time: 611400, hits: 14, name: 'MMMMMMMMMMMM' },
        { course: 'expert', fighter: 'vahn', points: 26056, time: 652900, hits: 12, name: 'Zeto' },
        { course: 'master', fighter: 'vahn', points: 144581, time: 1123450, hits: 14, name: 'Songi' },
        { course: 'master', fighter: 'noa', points: 146456, time: 1067200, hits: 18, name: 'Meta' },
        { course: 'boss', fighter: 'noa', points: 399041, time: 1502330, hits: 18, name: 'WWWWWWWWWWWW' },
        { course: 'boss', fighter: 'gala', points: 397536, time: 3725010, hits: 13, name: 'Muscle_Dome1' },
        { course: 'infinity', fighter: 'vahn', points: 286940, time: 2410330, hits: 14, rounds: 21, name: 'Songi' },
        { course: 'infinity', fighter: 'gala', points: 162088, time: 2260100, hits: 12, rounds: 17 },
    ];
    const PREVIEW_MULT = { beginner: 1, expert: 2, master: 4, boss: 8, infinity: 4 };
    const PREVIEW_SETTINGS = { quality: 3, res: '1920x1080', resList: ['1280x720', '1600x900', '1920x1080', '2560x1440'], desktop: '2560x1440',
        mode: 1, master: 100, music: 80, sfx: 100 };
    let version = '1.0.0';   // o rodapé do menu
    const ALL_ROW_ITEMS = [{ id: 'multiplayer', icon: 'md-i-duo', off: true }, { id: 'rankings', icon: 'md-i-cup' },
        { id: 'feedback', icon: 'md-i-msg' }, { id: 'options', icon: 'md-i-gear' }];
    let ROW_ITEMS = ALL_ROW_ITEMS;
    const RANK_ROWS = 8;     // linhas visíveis no quadro; cima / baixo rolam uma, LB / RB (Q / E) uma página
    let OPTIONS = [];
    const ALL_OPTIONS = ['language', 'quality', 'resolution', 'display', 'master', 'music', 'sfx', 'online', 'back'];
    const BORDERLESS = 1;    // a janela cheia usa sempre a resolução da área de trabalho
    const RANK_LIMIT = 100;  // o quadro para aqui (o online manda o top 100; o resto vê a própria linha no rodapé)

    const section = document.getElementById('screen-muscledome');
    const stage = document.getElementById('md-stage');
    const shaker = document.getElementById('md-shake');
    const el = (id) => document.getElementById(id);
    const screens = {};
    ['intro', 'course', 'fighter', 'round', 'tally', 'score', 'over', 'ranks', 'options', 'consent', 'name', 'result', 'feedback'].forEach((k) => (screens[k] = el('md-' + k)));

    let courses = [];
    let fighters = [];
    let plates = [];       // placas dos cursos
    let bars = [];         // linha de baixo (Multiplayer, Options)
    let fplates = [];      // placas dos lutadores
    let optRows = [];
    let settings = Object.assign({}, PREVIEW_SETTINGS);
    let picked = { res: '', mode: 0 };   // a resolução e a tela escolhidas; só valem no confirmar
    let ranks = [];
    let onlineMode = null;   // null = o jogo não tem servidor; -1 = não perguntou; 0 offline, 1 ranking, 2 ranking e estatísticas
    let boards = {};         // {all|curso: {top, me}} do servidor; null = não veio; sem a chave = carregando
    let localRanks = false;  // a tela do ranking mostra o deste PC, com o online ligado
    let rtabs = [], rtab = 0, rtop = 0;
    let sel = 0, rowSel = 1, fsel = 0, osel = 0;
    let focus = 'plates';  // na tela de cursos: 'plates' | 'row'
    // 'closed' | 'busy' (animação, sem input) | 'pick' | 'fighter' | 'ranks' | 'options' | 'consent' | 'popup' | 'name' | 'feedback' | 'tally' (confirm acelera)
    let phase = 'closed';
    let run = 0;           // cada sequência nova invalida as assíncronas em andamento
    let fast = false;      // confirm durante a contagem: termina na hora
    let previewMode = false;

    const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
    const rand = (a, b) => a + Math.random() * (b - a);
    const fmt = (s, vars) => s.replace(/\{(\w+)\}/g, (_, k) => (vars[k] === undefined ? '' : vars[k]));

    // ---------- Idioma ----------
    let lang = 'en';
    const langs = () => window.JRPGMuscleDomeLang || {};

    function T(key, vars) {
        const L = langs();
        let s = L[lang] ? L[lang][key] : undefined;
        if (s === undefined && L.en) s = L.en[key];
        if (s === undefined) s = key;
        return vars ? fmt(s, vars) : s;
    }

    function storedLang() {
        try { return window.localStorage ? localStorage.getItem('md_lang') : null; } catch (e) { return null; }
    }

    function useLang(code) {
        lang = code && langs()[code] ? code : 'en';
        try { if (window.localStorage) localStorage.setItem('md_lang', lang); } catch (e) { /* sem storage no Ultralight: o C++ salva */ }
    }

    function send(action, a, b) {
        if (previewMode) return previewReply(action, a, b);
        const bridge = getBridge();
        if (bridge && typeof bridge.onmuscledome === 'function') bridge.onmuscledome(action, a === undefined ? -1 : a, b === undefined ? -1 : b);
        else log(`MuscleDome (ponte offline): ${action} ${a === undefined ? '' : a} ${b === undefined ? '' : b}`);
    }

    // Palco: 480 de altura e largura pela proporção da tela, de 16:9 a 21:9
    // Na parede (wall(true)): o palco fica na proporção da malha, no meio da página; o material corta o resto
    let wallAspect = 0;
    function fitStage() {
        if (!window.innerWidth || !window.innerHeight) return;
        const w = Math.round(480 * (wallAspect || Math.min(21 / 9, Math.max(16 / 9, window.innerWidth / window.innerHeight))));
        stage.style.width = w + 'px';
        const k = Math.min(window.innerWidth / w, window.innerHeight / 480);
        // zoom, não transform: scale — o Ultralight desenha o texto de uma camada ampliada com as letras emboladas.
        // Com zoom, left/top também são multiplicados por k, daí a divisão
        stage.style.transform = 'none';
        stage.style.zoom = String(k);
        stage.style.left = ((window.innerWidth - w * k) / 2 / k) + 'px';
        stage.style.top = ((window.innerHeight - 480 * k) / 2 / k) + 'px';
        if (k !== stageK) { stageK = k; paintAll(); }
    }

    // ---------- Letras de metal, desenhadas num canvas ----------
    // O Ultralight não pinta background-clip: text, e filter em texto custa um quadro inteiro a cada mudança na tela. Então
    // cada título (.md-fx) e cada nome de placa (.md-name) é desenhado uma vez num canvas com os efeitos do design: aço em
    // degradê que vira ferrugem para a direita, a textura de ferrugem e os pontinhos dentro das letras, as sombras em
    // degraus, o contorno e a sombra grande. Na tela fica uma imagem só (barata). O texto continua no DOM, invisível,
    // para o layout e para medir onde as letras ficam; sem canvas (falhou ou ainda não pintou) ele aparece chapado.
    // No canvas do Ultralight, gradiente e textura como fillStyle saem pretos e drawImage com source-atop não pinta:
    // as silhuetas são texto em cor sólida, fillRect com source-atop e drawImage normal; o metal é calculado por pixel
    const ART = {
        fx: {
            grad: [[0, '#f6f2ec'], [0.36, '#c9c2b8'], [0.5, '#6c645b'], [0.62, '#b0a69a'], [0.8, '#efe4d4'], [1, '#776b5f']],
            rustSide: [0.48, 0.6, '#f4a35c'],          // multiplica o aço: branco até 48%, ferrugem a partir de 60%
            tex: [['rust', 240], ['speck', 160]],
            under: [['#24180f', 1, 4], ['#24180f', 1, 2], ['#3b2a1d', 0, 2]],
            ink: 2,
            shadow: [6, 9, 1.5, 0.8],                   // dx, dy, desfoque, opacidade
        },
        name: {
            grad: [[0, '#fdf9f2'], [0.45, '#cbc4ba'], [0.56, '#78716a'], [0.85, '#dbd3c8'], [1, '#dbd3c8']],
            rustSide: null,
            tex: [['speck', 160]],
            under: [],
            ink: 1,
            shadow: [2, 3, 0, 0.7],
        },
    };
    const ART_M = [6, 6, 22, 24];                       // folga do canvas em volta do elemento: esquerda, cima, direita, baixo
    const artTex = { rust: new Image(), speck: new Image() };
    artTex.rust.src = 'images/muscledome/md_rustmap.png';
    artTex.speck.src = 'images/muscledome/md_speck.png';
    Object.keys(artTex).forEach((k) => { artTex[k].onload = () => { artEpoch++; paintAll(); }; });
    const artEls = new Set();
    let stageK = 1, artEpoch = 0;

    function hexRgb(h) { return [parseInt(h.substr(1, 2), 16), parseInt(h.substr(3, 2), 16), parseInt(h.substr(5, 2), 16)]; }
    function stopsAt(stops, t) {
        for (let i = 1; i < stops.length; i++) {
            if (t <= stops[i][0]) {
                const a = hexRgb(stops[i - 1][1]), b = hexRgb(stops[i][1]);
                const f = (t - stops[i - 1][0]) / Math.max(1e-6, stops[i][0] - stops[i - 1][0]);
                return [a[0] + (b[0] - a[0]) * f, a[1] + (b[1] - a[1]) * f, a[2] + (b[2] - a[2]) * f];
            }
        }
        return hexRgb(stops[stops.length - 1][1]);
    }
    function newCanvas(w, h) { const c = document.createElement('canvas'); c.width = w; c.height = h; return c; }
    // Cópia de src numa cor só (mantém o alfa)
    function tint(src, color) {
        const c = newCanvas(src.width, src.height), x = c.getContext('2d');
        x.drawImage(src, 0, 0);
        x.globalCompositeOperation = 'source-atop';
        x.fillStyle = color;
        x.fillRect(0, 0, c.width, c.height);
        return c;
    }
    // Pixels de uma textura (lidos uma vez); s = tamanho do ladrilho no canvas
    const texCache = {};
    function texPixels(name, s) {
        const img = artTex[name];
        if (!img.complete || !img.naturalWidth) return null;
        if (!texCache[name]) {
            const c = newCanvas(img.naturalWidth, img.naturalHeight), x = c.getContext('2d');
            x.drawImage(img, 0, 0);
            texCache[name] = { w: c.width, h: c.height, d: x.getImageData(0, 0, c.width, c.height).data };
        }
        return Object.assign({ s: s }, texCache[name]);
    }
    // src carimbado em cada deslocamento (em pixels do canvas)
    function stamp(src, offs) {
        const c = newCanvas(src.width, src.height), x = c.getContext('2d');
        offs.forEach((o) => x.drawImage(src, o[0], o[1]));
        return c;
    }

    // Texto de um título ou nome: entra no DOM (invisível depois de pintado) e vai para o canvas
    function setArt(node, text) {
        node.innerHTML = '<span class="md-tx"></span>';
        node.firstChild.textContent = String(text);
        node.firstChild.appendChild(document.createElement('i')).className = 'md-bl';
        node.classList.remove('md-painted');
        node._artKey = '';
        artEls.add(node);
        if (node.offsetHeight) paintArt(node);
    }
    function setFx(wrap, text) { setArt(wrap.firstElementChild, text); }

    // Pinta o que estiver no layout e mudou (texto, tamanho da fonte, zoom do palco ou fontes/texturas que chegaram)
    function paintAll() {
        artEls.forEach((n) => {
            if (!n.isConnected) { artEls.delete(n); return; }
            if (n.offsetHeight) paintArt(n);
        });
    }

    function paintArt(node) {
        const tx = node.firstChild, bl = tx && tx.lastChild;
        if (!bl) return;
        const cs = getComputedStyle(node);
        const fs = parseFloat(cs.fontSize), lh = parseFloat(cs.lineHeight);
        const key = tx.textContent + '|' + fs + '|' + stageK + '|' + artEpoch;
        if (node._artKey === key) return;
        try {
            const st = node.classList.contains('md-name') ? ART.name : ART.fx;
            // offset* podem vir em pixels do palco ou da tela (zoom): u converte para pixels do palco
            const u = isFinite(lh) && node.offsetHeight ? lh / node.offsetHeight : 1;
            const W = node.offsetWidth * u, H = node.offsetHeight * u;
            const x0 = tx.offsetLeft * u, base = bl.offsetTop * u;
            const R = stageK, m = ART_M;
            const cw = Math.ceil((W + m[0] + m[2]) * R), ch = Math.ceil((H + m[1] + m[3]) * R);
            let text = tx.textContent;
            if (cs.textTransform === 'uppercase') text = text.toUpperCase();
            const ls = parseFloat(cs.letterSpacing) || 0;

            // M: as letras em branco
            const M = newCanvas(cw, ch), mx = M.getContext('2d');
            mx.font = cs.fontStyle + ' ' + cs.fontWeight + ' ' + (fs * R) + 'px ' + cs.fontFamily;
            mx.fillStyle = '#fff';
            mx.textBaseline = 'alphabetic';
            const by = (m[1] + base) * R;
            if (ls) {
                let x = (m[0] + x0) * R;
                for (const chr of text) { mx.fillText(chr, x, by); x += mx.measureText(chr).width + ls * R; }
            } else {
                mx.fillText(text, (m[0] + x0) * R, by);
            }

            // T: as letras com o metal, calculado por pixel (no Ultralight, drawImage com source-atop não pinta nada):
            // o degradê do elemento inteiro (como o background do design), a ferrugem da direita multiplicando, e as
            // texturas por cima, presas no canto do elemento
            const T = newCanvas(cw, ch), tc = T.getContext('2d');
            const md = mx.getImageData(0, 0, cw, ch).data, ti = tc.createImageData(cw, ch), td = ti.data;
            const ex = m[0] * R, ey = m[1] * R, ew = W * R, eh = H * R;
            const rowC = [], colK = [];
            for (let y = 0; y < ch; y++) rowC.push(stopsAt(st.grad, Math.min(1, Math.max(0, (y + 0.5 - ey) / eh))));
            const side = st.rustSide, sideRgb = side ? hexRgb(side[2]) : null;
            for (let x = 0; x < cw; x++) {
                const f = side ? Math.min(1, Math.max(0, ((x + 0.5 - ex) / ew - side[0]) / (side[1] - side[0]))) : 0;
                colK.push(side ? [1 + (sideRgb[0] / 255 - 1) * f, 1 + (sideRgb[1] / 255 - 1) * f, 1 + (sideRgb[2] / 255 - 1) * f] : [1, 1, 1]);
            }
            const texs = st.tex.map((t) => texPixels(t[0], t[1] * R)).filter((t) => t);
            for (let y = 0, o = 0; y < ch; y++) {
                const v = rowC[y];
                for (let x = 0; x < cw; x++, o += 4) {
                    const al = md[o + 3];
                    if (!al) continue;
                    const kk = colK[x];
                    let r = v[0] * kk[0], g = v[1] * kk[1], b = v[2] * kk[2];
                    for (let i = 0; i < texs.length; i++) {
                        const t = texs[i];
                        let tx2 = Math.floor((x - ex) / t.s * t.w) % t.w, ty2 = Math.floor((y - ey) / t.s * t.h) % t.h;
                        if (tx2 < 0) tx2 += t.w;
                        if (ty2 < 0) ty2 += t.h;
                        const q = (ty2 * t.w + tx2) * 4, ta = t.d[q + 3] / 255;
                        if (ta) { r += (t.d[q] - r) * ta; g += (t.d[q + 1] - g) * ta; b += (t.d[q + 2] - b) * ta; }
                    }
                    td[o] = r; td[o + 1] = g; td[o + 2] = b; td[o + 3] = al;
                }
            }
            tc.putImageData(ti, 0, 0);

            // B: as sombras em degraus por baixo, coloridas, e o metal por cima
            const B = newCanvas(cw, ch), bx = B.getContext('2d');
            st.under.forEach((d) => bx.drawImage(tint(M, d[0]), d[1] * R, d[2] * R));
            bx.drawImage(T, 0, 0);
            // contorno: a silhueta de B engordada ink px para cada lado (como os drop-shadows de 4 direções)
            const k = st.ink * R;
            const S = stamp(M, [[0, 0]].concat(st.under.map((d) => [d[1] * R, d[2] * R])));
            const ink = stamp(stamp(S, [[-k, 0], [0, 0], [k, 0]]), [[0, -k], [0, 0], [0, k]]);

            const C = newCanvas(cw, ch), cx = C.getContext('2d');
            const sh = st.shadow, shade = tint(ink, '#000');
            if (sh[2]) {
                // desfoque aproximado: 9 cópias deslocadas que somam a opacidade pedida no miolo
                const a = 1 - Math.pow(1 - sh[3], 1 / 9), b = sh[2] * R;
                cx.globalAlpha = a;
                for (let j = -1; j <= 1; j++) for (let i = -1; i <= 1; i++) cx.drawImage(shade, sh[0] * R + i * b, sh[1] * R + j * b);
            } else {
                cx.globalAlpha = sh[3];
                cx.drawImage(shade, sh[0] * R, sh[1] * R);
            }
            cx.globalAlpha = 1;
            cx.drawImage(tint(ink, '#110b07'), 0, 0);
            cx.drawImage(B, 0, 0);

            // Na tela entra uma imagem, não o canvas: o canvas do Ultralight refaz os desenhos dele a cada quadro
            const img = document.createElement('img');
            img.className = 'md-art';
            img.src = C.toDataURL('image/png');
            img.style.left = -m[0] + 'px';
            img.style.top = -m[1] + 'px';
            img.style.width = (W + m[0] + m[2]) + 'px';
            img.style.height = (H + m[1] + m[3]) + 'px';
            const old = node.querySelector('.md-art');
            if (old) old.remove();
            node.appendChild(img);
            node.classList.add('md-painted');
            node._artKey = key;
        } catch (e) {
            log('[MuscleDome] letras de metal falharam: ' + e);
            node._artKey = key;
        }
    }

    window.addEventListener('resize', () => { if (phase !== 'closed') fitStage(); });

    function restart(node, cls) {
        node.classList.remove(cls);
        void node.offsetWidth;  // reinicia a animação
        node.classList.add(cls);
    }

    function show(name) {
        Object.keys(screens).forEach((k) => screens[k].classList.toggle('md-on', k === name));
        if (name) paintAll();
    }

    // Troca de tela num fade do palco inteiro (na parede, uma cortina preta viraria um retângulo preto).
    // before() roda com a tela nova já no layout e ainda invisível (para medir e encolher textos).
    async function cut(name, ms, before) {
        stage.style.transitionDuration = ms + 'ms';
        stage.style.opacity = '0';
        await wait(ms);
        show(name);
        if (before) before();
        stage.style.opacity = '1';
        await wait(ms);
    }

    async function fadeOut(ms) {
        stage.style.transitionDuration = ms + 'ms';
        stage.style.opacity = '0';
        await wait(ms);
        show(null);
    }

    // Espera que o confirm (fast) encurta
    async function hold(ms) {
        for (let t = 0; t < ms && !fast; t += 50) await wait(50);
    }

    // ---------- Dica do rodapé ----------
    const icon = (id, cls) => `<svg${cls ? ` class="${cls}"` : ''}><use href="#${id}"/></svg>`;
    const ARROWS = { l: ['md-i-tri', 'md-l'], r: ['md-i-tri', ''], u: ['md-i-tri', 'md-u'], d: ['md-i-tri', 'md-d'] };

    // back: mostra também o "Voltar" (o cancelar: B, Esc ou Backspace)
    function setHint(dirs, key, back, extra) {
        const h = el('md-hint');
        if (!key) { h.classList.remove('md-on'); return; }
        h.innerHTML = `<span>${dirs.split('').map((c) => icon(ARROWS[c][0], ARROWS[c][1])).join(' ')} ${T(key)}</span>` +
            (extra || '') + (back ? `<span class="md-back">${icon('md-i-back', '')} ${T('hint_back')}</span>` : '');
        h.classList.add('md-on');
    }

    // ---------- Batida: o texto crava, racha a parede e solta poeira ----------
    function crack(wrap, count) {
        const screen = wrap.parentNode;
        const span = wrap.firstElementChild;
        const x = wrap.offsetLeft + span.offsetLeft, y = wrap.offsetTop + span.offsetTop;
        const w = span.offsetWidth, h = span.offsetHeight;
        let paths = '';
        for (let i = 0; i < count; i++) {
            // nasce na borda do texto e corre para fora, em zigue-zague, com um galho
            let px = x + rand(0.05, 0.95) * w, py = Math.random() < 0.5 ? y + h * rand(0.15, 0.35) : y + h * rand(0.65, 0.9);
            let a = Math.atan2(py - (y + h / 2), px - (x + w / 2)) + rand(-0.5, 0.5);
            let d = `M${px.toFixed(1)} ${py.toFixed(1)}`;
            const steps = 5 + Math.floor(rand(0, 5));
            for (let s = 0; s < steps; s++) {
                a += rand(-0.6, 0.6);
                px += Math.cos(a) * rand(8, 22);
                py += Math.sin(a) * rand(8, 22);
                d += ` L${px.toFixed(1)} ${py.toFixed(1)}`;
                if (s === 2 && Math.random() < 0.6) {
                    const b = a + rand(-1.2, 1.2);
                    paths += `<path d="M${px.toFixed(1)} ${py.toFixed(1)} l${(Math.cos(b) * 26).toFixed(1)} ${(Math.sin(b) * 26).toFixed(1)}"/>`;
                }
            }
            paths += `<path d="${d}"/>`;
        }
        const W = stage.offsetWidth;
        const svg = document.createElementNS('http://www.w3.org/2000/svg', 'svg');
        svg.setAttribute('class', 'md-crack');
        svg.setAttribute('width', W);
        svg.setAttribute('height', 480);
        svg.setAttribute('viewBox', `0 0 ${W} 480`);
        svg.innerHTML =
            `<g fill="none" stroke-linecap="round" stroke-linejoin="round">` +
            `<g stroke="rgba(255,235,210,.18)" stroke-width="3" transform="translate(1,1.5)">${paths}</g>` +
            `<g stroke="#140804" stroke-width="2.2">${paths}</g></g>`;
        screen.insertBefore(svg, screen.firstChild);  // por baixo de placas e letras

        for (let i = 0; i < 16; i++) {
            const p = document.createElement('div');
            p.className = 'md-dust';
            const sx = x + rand(0, w), sy = y + (Math.random() < 0.5 ? rand(0, h * 0.3) : rand(h * 0.7, h));
            p.style.left = sx + 'px';
            p.style.top = sy + 'px';
            p.style.setProperty('--dx', ((sx - (x + w / 2)) * rand(0.2, 0.5)).toFixed(0) + 'px');
            p.style.setProperty('--dy', rand(-30, 40).toFixed(0) + 'px');
            p.style.setProperty('--ds', rand(1.4, 2.6).toFixed(2));
            const ms = rand(700, 1300);
            p.style.animationDuration = ms.toFixed(0) + 'ms';
            screen.appendChild(p);
            setTimeout(() => p.remove(), ms + 50);
        }
    }

    function clearScreen(screen) {
        screen.querySelectorAll('.md-crack, .md-dust').forEach((n) => n.remove());
        screen.querySelectorAll('.md-slam').forEach((n) => n.classList.remove('md-hit', 'md-gone', 'md-still'));
    }

    // Cada idioma tem largura diferente: encolhe até caber no palco com folga
    function fitLine(wrap) {
        const span = wrap.firstElementChild;
        span.style.fontSize = '';
        for (let size = parseFloat(getComputedStyle(span).fontSize); span.offsetWidth > stage.offsetWidth - 40 && size > 16; size -= 2) {
            span.style.fontSize = size + 'px';
        }
        paintArt(span);  // a imagem das letras foi pintada no tamanho de antes
    }

    async function slam(wrap, cracks) {
        fitLine(wrap);
        restart(wrap, 'md-hit');
        await wait(190);
        playSound('SFX_MD_Hit');
        restart(shaker, 'md-shaking');
        crack(wrap, cracks);
    }

    // Anda numa lista pulando os desligados (com volta)
    function stepIn(list, cur, dir, off) {
        for (let i = 1; i <= list.length; i++) {
            const next = (cur + dir * i + list.length * i) % list.length;
            if (!off(list[next])) return next;
        }
        return cur;
    }

    // Nomes longos encolhem até caber na placa (só mede com a tela no layout)
    function fitNames(list) {
        list.forEach((p) => {
            const n = p.querySelector('.md-name');
            if (!n) return;
            n.style.fontSize = '';
            // mede o texto (o canvas das letras passa da placa de propósito, por causa das sombras)
            const tx = n.querySelector('.md-tx') || n, pad = tx === n ? 0 : 16;
            for (let size = parseFloat(getComputedStyle(n).fontSize); tx.offsetWidth + pad > n.clientWidth && size > 14; size -= 2) {
                n.style.fontSize = size + 'px';
            }
        });
        paintAll();
    }

    // ---------- Cursos ----------
    const isEndless = (c) => c.kind === 'infinity';
    const courseName = (c) => c.name || T('course_' + c.key);

    // O selo leva o relevo em cópias do próprio ícone (o drop-shadow de antes custava um quadro inteiro no Ultralight)
    const mark = (id) => `<svg><use class="md-mk-sh" href="#${id}" transform="translate(1.5 3.5)"/>` +
        `<use class="md-mk-sh" href="#${id}" transform="translate(1 3)"/><use class="md-mk-dk" href="#${id}" transform="translate(0 2)"/>` +
        `<use class="md-mk-hi" href="#${id}" transform="translate(0 -1)"/><use href="#${id}"/></svg>`;
    // Imagem pronta (Extras/muscle_dome_infinity.svg): o Ultralight não pinta degradê no traço do SVG, a fita saía preta
    const INFINITY = '<img src="images/muscledome/md_infinity.png" alt="">';
    function markHtml(c) {
        if (c.kind === 'boss') return mark('md-i-skull');
        if (c.kind === 'infinity') return INFINITY;
        return mark('md-i-star').repeat(Math.max(1, c.stars || 1));
    }

    // ---------- Aura do Boss: fogo em volta do card (ruído de chama do AnimeAura.ush dos VFX, em canvas) ----------
    // Selecionado, o card do Boss pega fogo pelos quatro lados: línguas curtas e densas que saem para fora de cada
    // borda e puxam para cima (mais altas no topo), miolo amarelo rente ao card e pontas vermelhas, um halo quente e
    // fagulhas subindo. O ruído e o truque do ponto lido (que entra no card pelo ruído) vêm do AnimeAura.ush; a silhueta
    // é o retângulo arredondado do card. A borda incandescente e a brasa por dentro são CSS (.md-face).
    // O canvas fica POR CIMA do card: o fogo cobre uma faixa rasgada nas bordas (até INSET px para dentro) e o
    // centro continua à mostra. Só anima com a placa selecionada.
    // A do Infinity não é fogo: fios finos de luz saem de baixo, sobem ondulando pelos dois lados e se encontram em cima, rente à
    // borda, magenta por dentro e azul por fora, com estrelas subindo (strandField).
    const PLATE_W = 146, PLATE_H = 182, PLATE_R = 14;     // .md-plate no CSS
    const AURA_BOX = { l: 24, r: 24, t: 46, b: 20 };       // folga em volta do card (px do palco) = .md-aura no CSS
    const AURA_RES = 1.25;                                 // pixels do canvas por pixel do palco (o palco é ampliado ~2x)
    // O fogo vem pronto de uma folha de quadros (images/muscledome/md_aura.png, gerada por bakeAura): calcular o ruído
    // no jogo custava ~100 ms por quadro no JS do Ultralight (no Chrome, ~10), e travava a UI com o Boss selecionado
    const AURA_COLS = 8, AURA_FPS = 20;  // quadros por linha da folha; quantos quadros: o frames da AURAS
    const INSET = 18;                                      // até onde o fogo entra no card (px do palco)
    // size = raio da chama (px do palco); out/up = quanto a língua sai da borda e quanto puxa para cima
    const AU = { size: 12, out: 0.95, up: 1.15, speed: 3.0, scale: 3.0, softness: 0.12, halo: 0.5 };
    const sheetOf = (name) => { const img = new Image(); img.src = `images/muscledome/${name}.png`; return img; };
    const AURAS = {
        boss: { sheet: sheetOf('md_aura'), frames: 32 },
        infinity: { sheet: sheetOf('md_aura_infinity'), frames: 48, stars: true },
    };
    const AU_CORE = [255, 226, 120], AU_MAIN = [255, 128, 16], AU_TIP = [200, 30, 6], AU_HALO = [255, 80, 8];
    const IRIS = [[255, 40, 150], [255, 70, 215], [150, 70, 255], [60, 110, 255], [70, 215, 255]];   // Infinity: de dentro para fora
    const SPARKS = 22;                                     // fagulhas vivas ao mesmo tempo
    const AURA = '<div class="md-face"></div><div class="md-aura"><canvas></canvas></div>';

    // Value noise do VFXCommon.ush (hash numa tabela no lugar do sin, mais barato no JS)
    const HASH = new Float32Array(256 * 256);
    for (let i = 0; i < HASH.length; i++) {
        const v = Math.sin(i * 127.1 + 311.7) * 43758.5453;
        HASH[i] = v - Math.floor(v);
    }
    function vnoise(x, y) {
        const ix = Math.floor(x), iy = Math.floor(y);
        const fx = x - ix, fy = y - iy;
        const ux = fx * fx * (3 - 2 * fx), uy = fy * fy * (3 - 2 * fy);
        const x0 = ix & 255, x1 = (ix + 1) & 255, y0 = (iy & 255) << 8, y1 = ((iy + 1) & 255) << 8;
        const a = HASH[x0 + y0], b = HASH[x1 + y0], c = HASH[x0 + y1], d = HASH[x1 + y1];
        return (a + (b - a) * ux) + ((c + (d - c) * ux) - (a + (b - a) * ux)) * uy;
    }
    function fbm(x, y) {
        let sum = 0, amp = 0.5;
        for (let i = 0; i < 4; i++) {
            sum += amp * vnoise(x, y);
            x = x * 2.03 + 17.3;
            y = y * 2.03 + 9.1;
            amp *= 0.5;
        }
        return sum / 0.9375;
    }
    const sat = (v) => (v < 0 ? 0 : v > 1 ? 1 : v);
    const smooth = (e0, e1, v) => { const k = sat((v - e0) / (e1 - e0)); return k * k * (3 - 2 * k); };

    // A cor da paleta em h (0 a 1)
    function irisAt(h) {
        const x = sat(h) * (IRIS.length - 1), i = Math.min(Math.floor(x), IRIS.length - 2), k = x - i;
        const a = IRIS[i], b = IRIS[i + 1];
        return [a[0] + (b[0] - a[0]) * k, a[1] + (b[1] - a[1]) * k, a[2] + (b[2] - a[2]) * k];
    }

    let aura = AURAS.boss, auraCanvas = null, auraCtx = null, auraTimer = 0, auraMs = 0, auraLast = 0;
    const auraT0 = Date.now();
    const sparks = [];

    function auraOn() {
        return !!auraCanvas && auraCanvas.isConnected && phase !== 'closed' && screens.course.classList.contains('md-on') &&
            auraCanvas.parentNode.parentNode.classList.contains('md-sel');
    }

    // Liga o laço se uma placa com aura acabou de ser selecionada (chamado a cada mudança de seleção)
    function auraUpdate() {
        const cv = plates.map((p) => (p.classList.contains('md-sel') ? p.querySelector('.md-aura canvas') : null)).filter(Boolean)[0] || null;
        if (cv !== auraCanvas) {
            auraCanvas = cv;
            auraCtx = null;
            if (cv) {
                aura = AURAS[courses[sel].kind];
                sparks.length = 0;
                cv.width = Math.round((PLATE_W + AURA_BOX.l + AURA_BOX.r) * AURA_RES);
                cv.height = Math.round((PLATE_H + AURA_BOX.t + AURA_BOX.b) * AURA_RES);
                auraCtx = cv.getContext('2d');
            }
        }
        if (!auraTimer && auraCtx && auraOn()) { auraLast = Date.now(); drawAura(); }
    }

    // Fagulha nova: nasce na borda de cima ou nos lados (mais em cima) e sobe balançando
    function newSpark(sp) {
        if (aura.stars) {
            // estrela do Infinity: nasce nos lados (ou na borda de cima) e sobe devagar com os fios
            const top = Math.random() < 0.4, side = Math.random() < 0.5 ? 0 : 1;
            sp.x = AURA_BOX.l + (top ? Math.random() * PLATE_W : side * PLATE_W + (side ? 1 : -1) * (Math.random() * 16 - 3));
            sp.y = AURA_BOX.t + (top ? Math.random() * 4 : (0.15 + 0.85 * Math.random()) * PLATE_H);
            sp.vx = 0;
            sp.vy = -(16 + Math.random() * 26);
            sp.life = sp.max = 0.7 + Math.random() * 1.1;
            sp.ph = Math.random() * 6.28;
            return;
        }
        const top = Math.random() < 0.6;
        const side = Math.random() < 0.5 ? 0 : 1;
        sp.x = AURA_BOX.l + (top ? Math.random() * PLATE_W : side * PLATE_W + (side ? 4 : -4));
        sp.y = AURA_BOX.t + (top ? -4 : Math.random() * PLATE_H * 0.8);
        sp.vx = (Math.random() - 0.5) * 30 + (top ? 0 : (side ? 18 : -18));
        sp.vy = -(50 + Math.random() * 70);
        sp.life = sp.max = 0.5 + Math.random() * 0.8;
        sp.ph = Math.random() * 6.28;
    }

    // Um quadro do fogo no tempo t (segundos x AU.speed), em img (ImageData do tamanho que for)
    function fireField(t, img) {
        const cw = img.width, ch = img.height, px = img.data;
        const kx = (PLATE_W + AURA_BOX.l + AURA_BOX.r) / cw, ky = (PLATE_H + AURA_BOX.t + AURA_BOX.b) / ch;
        const R = AU.size, soft = AU.softness;
        const cx = AURA_BOX.l + PLATE_W / 2, cy = AURA_BOX.t + PLATE_H / 2;
        const hx = PLATE_W / 2 - PLATE_R, hy = PLATE_H / 2 - PLATE_R;
        const reach = R * (AU.out + AU.up + 1.2);          // além disso não há chama, só halo
        const halo = AU.halo * (0.9 + 0.1 * Math.sin(t * 5.3) + 0.06 * Math.sin(t * 13.1));
        const W = cw * kx, H = ch * ky;
        let o = 0;
        for (let j = 0; j < ch; j++) {
            const sy = (j + 0.5) * ky;
            const py = sy / 480 * AU.scale;
            const ry = sy - cy, ay = Math.abs(ry), qy0 = ay - hy;
            for (let i = 0; i < cw; i++, o += 4) {
                const sx = (i + 0.5) * kx;
                // distância do ponto ao card (sem deslocar) e a normal da borda mais perto
                const rx = sx - cx, ax = Math.abs(rx), qx0 = ax - hx;
                let nx, ny, d0;
                if (qx0 > 0 && qy0 > 0) {
                    const l = Math.sqrt(qx0 * qx0 + qy0 * qy0);
                    d0 = l - PLATE_R; nx = qx0 / l; ny = qy0 / l;
                } else if (qx0 > qy0) { d0 = qx0 - PLATE_R; nx = 1; ny = 0; } else { d0 = qy0 - PLATE_R; nx = 0; ny = 1; }
                if (d0 < -INSET) { px[o + 3] = 0; continue; }         // centro do card: fica à mostra
                if (rx < 0) nx = -nx;
                if (ry < 0) ny = -ny;
                // tudo some antes da beira do canvas (senão aparece o retângulo dele)
                const win = smooth(0, 10, Math.min(sx, W - sx, sy, H - sy));
                // halo: brilho quente que cai com a distância
                const hd = sat(Math.max(d0, 0) / 20);
                const hA = d0 < 0 ? 0 : halo * (1 - hd) * (1 - hd) * win;
                if (d0 > reach) { px[o] = AU_HALO[0]; px[o + 1] = AU_HALO[1]; px[o + 2] = AU_HALO[2]; px[o + 3] = hA * 255; continue; }
                // ruído de chama do AnimeAura: fino na horizontal, comprido na vertical, subindo
                const pxn = sx / 480 * AU.scale;
                const w = vnoise(pxn * 6.0, py * 3.0 + t * 1.3) - 0.5;
                const n1 = fbm(pxn * 22.0 + w * 3.0, py * 6.0 + t * 3.0);
                const n2 = fbm(pxn * 47.0 - w * 2.0 + 3.7, py * 12.0 + t * 5.2);
                const n = sat(((n1 * 0.7 + n2 * 0.3) - 0.5) * 2.0 + 0.5);
                // o ponto lido entra no card pela normal e desce, proporcional ao ruído: onde o ruído é alto a chama
                // "alcança" a borda de mais longe -> línguas que saem de cada lado e puxam para cima
                const lx = rx - nx * R * AU.out * n + w * R * 0.6;
                const ly = ry - ny * R * AU.out * n + R * AU.up * n;
                const qx = Math.abs(lx) - hx, qy = Math.abs(ly) - hy;
                const ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
                const dist = Math.sqrt(ox * ox + oy * oy) + Math.min(Math.max(qx, qy), 0) - PLATE_R;
                const f = (1 - sat(dist / R)) + n * 0.5 - 0.62;
                const fl = smooth(0.0, soft, f);
                // cor de fogo: ponta vermelha, corpo laranja, miolo amarelo rente ao card
                const m1 = smooth(0.0, 0.25, f), m2 = smooth(0.35, 0.75, f);
                const flick = 0.9 + 0.1 * Math.sin(t * 7.0 + n * 6.0);
                let r = AU_TIP[0] + (AU_MAIN[0] - AU_TIP[0]) * m1, g = AU_TIP[1] + (AU_MAIN[1] - AU_TIP[1]) * m1, b = AU_TIP[2] + (AU_MAIN[2] - AU_TIP[2]) * m1;
                r += (AU_CORE[0] - r) * m2; g += (AU_CORE[1] - g) * m2; b += (AU_CORE[2] - b) * m2;
                // dentro do card o fogo some numa beira rasgada pelo ruído (mais fundo onde o ruído é alto)
                const inner = d0 >= 0 ? 1 : smooth(-INSET * (0.3 + 0.7 * n), -INSET * 0.05, d0);
                const fa = fl * (0.7 + 0.3 * m1) * flick * win * inner;
                // chama por cima do halo
                const A = fa + hA * (1 - fa);
                if (A <= 0.003) { px[o + 3] = 0; continue; }
                px[o] = (r * fa + AU_HALO[0] * hA * (1 - fa)) / A;
                px[o + 1] = (g * fa + AU_HALO[1] * hA * (1 - fa)) / A;
                px[o + 2] = (b * fa + AU_HALO[2] * hA * (1 - fa)) / A;
                px[o + 3] = A * 255;
            }
        }
    }

    // Um quadro dos fios do Infinity, t de 0 a 1 no loop (cada onda anda um número inteiro de voltas, então fecha sozinho).
    // Cada pixel vira (a, d): o caminho pela borda desde o meio de baixo até o meio de cima, igual dos dois lados, e a distância da
    // borda; os fios são ondas de d que correm por a: sobem pelos lados e se encontram em cima
    const STRANDS = [];
    for (let k = 0; k < 18; k++) {
        const r = (n) => HASH[k * 37 + n * 101 + 5], out = k / 17;
        STRANDS.push({ base: -4 + out * 13, amp: 2.5 + r(1) * 4.5, f: 1.1 + r(2) * 1.5, n: r(3) < 0.6 ? 1 : 2, ph: r(4) * 6.28, skew: (r(5) - 0.5) * 7,
            pf: 1 + r(6) * 1.4, pp: r(7) * 6.28, w: 0.3 + 0.55 * r(8), color: sat(out + (r(9) - 0.5) * 0.35) });
    }
    STRANDS.forEach((l) => (l.rgb = irisAt(l.color)));
    function strandField(t, img) {
        const TAU = Math.PI * 2;
        const cw = img.width, ch = img.height, px = img.data;
        const W = PLATE_W + AURA_BOX.l + AURA_BOX.r, H = PLATE_H + AURA_BOX.t + AURA_BOX.b;
        const hx = PLATE_W / 2 - PLATE_R, hy = PLATE_H / 2 - PLATE_R, arc = Math.PI / 2 * PLATE_R;
        const L = 2 * (hx + arc + hy);
        for (let j = 0, o = 0; j < ch; j++) {
            for (let i = 0; i < cw; i++, o += 4) {
                const sx = (i + 0.5) * W / cw, sy = (j + 0.5) * H / ch;
                const rx = sx - AURA_BOX.l - PLATE_W / 2, ry = sy - AURA_BOX.t - PLATE_H / 2;
                const qx = Math.abs(rx) - hx, qy = Math.abs(ry) - hy;
                px[o + 3] = 0;
                let a, d;
                if (qy > 0 && qx > 0) { a = hx + Math.atan2(qx, qy) * PLATE_R; d = Math.sqrt(qx * qx + qy * qy) - PLATE_R; }
                else if (qy > qx) { a = hx + qx; d = qy - PLATE_R; }
                else { a = hx + arc - qy; d = qx - PLATE_R; }
                if (d < -INSET) continue;
                if (ry < 0) a = L - a;                                      // a metade de cima espelha a de baixo
                let r = 0, g = 0, b = 0;
                // a onda chega deitada no meio de cima e no de baixo: os dois lados se emendam sem bico
                const m = a / L, E = 0.14, flat = Math.min(1, m / E, (1 - m) / E);
                const u = m < E ? m * m / (2 * E) : m > 1 - E ? 1 - E - (1 - m) * (1 - m) / (2 * E) : m - E / 2;
                const side = rx < 0 ? -1 : 1, lean = side * 0.6 * Math.sin(Math.PI * m);
                for (let k = 0; k < STRANDS.length; k++) {
                    const l = STRANDS[k], w = TAU * (l.f * u - l.n * t) + l.ph;
                    const off = l.base + l.skew * lean + l.amp * Math.sin(w), slope = l.amp * Math.cos(w) * TAU * l.f / L * flat;
                    const dd = Math.abs(d - off) / Math.sqrt(1 + slope * slope);
                    if (dd > 14) continue;
                    // pulsos de luz que correm pelo fio
                    const v = l.w * (0.3 + 0.9 * Math.pow(0.5 + 0.5 * Math.cos(TAU * (l.pf * u - l.n * t) + l.pp), 3));
                    const line = Math.exp(-dd * dd / 0.55), tint = v * (line * 0.8 + Math.exp(-dd / 2.6) * 0.26), white = 255 * v * line * 0.16;
                    r += l.rgb[0] * tint + white; g += l.rgb[1] * tint + white; b += l.rgb[2] * tint + white;
                }
                const win = smooth(0, 8, Math.min(sx, W - sx, sy, H - sy)) * smooth(-INSET, -INSET + 8, d);
                r *= win; g *= win; b *= win;
                // soma de luz num canvas de mistura normal: o alfa é o canal mais forte
                const A = Math.min(255, Math.max(r, g, b));
                if (A < 3) continue;
                px[o] = Math.min(255, r) * 255 / A;
                px[o + 1] = Math.min(255, g) * 255 / A;
                px[o + 2] = Math.min(255, b) * 255 / A;
                px[o + 3] = A;
            }
        }
    }

    // Gera a folha de quadros da aura: md_aura.png (bakeAura()) ou md_aura_infinity.png (bakeAura('infinity'), cujo loop já fecha
    // sozinho, na resolução do canvas porque os fios são finos). O fogo fecha em loop assim: cada quadro mistura o fogo
    // de agora com o de um ciclo antes, na proporção de onde está no ciclo. Ferramenta: roda no Chrome
    // (JRPGMuscleDome.bakeAura()), nunca no jogo, onde o JS é lento demais para isso
    function bakeAura(kind) {
        const AURA_FRAMES = AURAS[kind || 'boss'].frames, res = kind === 'infinity' ? AURA_RES : 1;
        const fw = Math.round((PLATE_W + AURA_BOX.l + AURA_BOX.r) * res), fh = Math.round((PLATE_H + AURA_BOX.t + AURA_BOX.b) * res);
        const rows = Math.ceil(AURA_FRAMES / AURA_COLS);
        const sheet = document.createElement('canvas');
        sheet.width = fw * AURA_COLS;
        sheet.height = fh * rows;
        const sc = sheet.getContext('2d');
        const a = sc.createImageData(fw, fh), b = sc.createImageData(fw, fh), out = sc.createImageData(fw, fh);
        const L = AURA_FRAMES / AURA_FPS * AU.speed;
        for (let f = 0; f < AURA_FRAMES; f++) {
            const t = f / AURA_FRAMES * L, w = f / AURA_FRAMES;
            if (kind === 'infinity') {
                strandField(w, out);
                sc.putImageData(out, (f % AURA_COLS) * fw, Math.floor(f / AURA_COLS) * fh);
                continue;
            }
            fireField(t, a);
            fireField(t - L, b);
            const pa = a.data, pb = b.data, po = out.data;
            for (let o = 0; o < po.length; o += 4) {
                const A1 = pa[o + 3] / 255 * (1 - w), A2 = pb[o + 3] / 255 * w, A = A1 + A2;
                if (A <= 0.003) { po[o + 3] = 0; continue; }
                po[o] = (pa[o] * A1 + pb[o] * A2) / A;
                po[o + 1] = (pa[o + 1] * A1 + pb[o + 1] * A2) / A;
                po[o + 2] = (pa[o + 2] * A1 + pb[o + 2] * A2) / A;
                po[o + 3] = A * 255;
            }
            sc.putImageData(out, (f % AURA_COLS) * fw, Math.floor(f / AURA_COLS) * fh);
        }
        return sheet.toDataURL('image/png');
    }

    // No jogo a aura só toca os quadros da folha (barato); as fagulhas (ou estrelas) continuam vivas por cima
    function drawAura() {
        auraTimer = 0;
        if (!auraOn()) return;
        const now = Date.now(), dt = Math.min(0.1, (now - auraLast) / 1000);
        auraLast = now;
        const t = (now - auraT0) / 1000 * AU.speed;
        const cw = auraCanvas.width, ch = auraCanvas.height;
        const auraSheet = aura.sheet, AURA_FRAMES = aura.frames;
        auraCtx.clearRect(0, 0, cw, ch);
        if (auraSheet.complete && auraSheet.naturalWidth) {
            const fw = auraSheet.naturalWidth / AURA_COLS, fh = auraSheet.naturalHeight / Math.ceil(AURA_FRAMES / AURA_COLS);
            const f = Math.floor((now - auraT0) / (1000 / AURA_FPS)) % AURA_FRAMES;
            auraCtx.imageSmoothingEnabled = true;
            auraCtx.drawImage(auraSheet, (f % AURA_COLS) * fw, Math.floor(f / AURA_COLS) * fh, fw, fh, 0, 0, cw, ch);
        }
        // fagulhas (em pixels do palco, convertidas para o canvas)
        const fx = (PLATE_W + AURA_BOX.l + AURA_BOX.r) / cw, fy = (PLATE_H + AURA_BOX.t + AURA_BOX.b) / ch;
        while (sparks.length < SPARKS) { const sp = {}; newSpark(sp); sp.life *= Math.random(); sparks.push(sp); }
        for (let i = 0; i < sparks.length; i++) {
            const sp = sparks[i];
            sp.life -= dt;
            if (sp.life <= 0) newSpark(sp);
            sp.x += (sp.vx + Math.sin(t * 2 + sp.ph) * 14) * dt;
            sp.y += sp.vy * dt;
            const k = sp.life / sp.max;
            if (aura.stars) {
                // uma estrela de quatro pontas que abre e fecha
                const s = Math.sin(k * Math.PI), len = (3 + (i % 4) * 1.6) * s, x = sp.x / fx, y = sp.y / fy;
                auraCtx.globalAlpha = s;
                auraCtx.fillStyle = i % 3 === 0 ? '#ffc4f2' : i % 3 === 1 ? '#bdf4ff' : '#ffffff';
                auraCtx.fillRect(x - len, y - 0.5, len * 2, 1);
                auraCtx.fillRect(x - 0.5, y - len, 1, len * 2);
                auraCtx.fillRect(x - 1, y - 1, 2, 2);
                continue;
            }
            auraCtx.globalAlpha = Math.min(1, k * 1.6);
            auraCtx.fillStyle = k > 0.5 ? '#fff0a0' : '#ff8a20';
            const sz = k > 0.6 ? 2 : 1.5;
            auraCtx.fillRect(sp.x / fx, sp.y / fy, sz, sz);
        }
        auraCtx.globalAlpha = 1;
        auraMs = Date.now() - now;
        auraTimer = setTimeout(drawAura, 1000 / AURA_FPS);
    }

    function buildCourse() {
        setFx(el('md-tag'), T('title'));
        const box = el('md-plates');
        box.innerHTML = courses.map((c) =>
            `<div class="md-plate${c.kind ? ' md-' + c.kind : ''}">${AURAS[c.kind] ? AURA : ''}<div class="md-brush"></div>` +
            `<div class="md-name"></div><div class="md-mark${c.kind ? ' md-big' : ''}">${markHtml(c)}</div>` +
            `<div class="md-count"></div></div>`).join('');
        plates = Array.from(box.children);
        plates.forEach((p, i) => {
            setArt(p.querySelector('.md-name'), courseName(courses[i]));
            withNumber(p.querySelector('.md-count'), isEndless(courses[i]) ? 'endless' : 'rounds', courses[i].rounds);
        });

        const row = el('md-row');
        ROW_ITEMS = ALL_ROW_ITEMS.filter((it) => it.id !== 'feedback' || onlineMode !== null);
        row.classList.toggle('md-four', ROW_ITEMS.length > 3);
        row.innerHTML = ROW_ITEMS.map((it) =>
            `<div class="md-bar${it.off ? ' md-off' : ''}">${icon(it.icon)}<span class="md-bar-name"></span>${it.off ? '<span class="md-soon"></span>' : ''}</div>`).join('');
        bars = Array.from(row.children);
        bars.forEach((b, i) => {
            b.querySelector('.md-bar-name').textContent = T(ROW_ITEMS[i].id);
            if (ROW_ITEMS[i].off) b.querySelector('.md-soon').textContent = T('coming_soon');
        });
        el('md-version').textContent = T('version', { v: version });
    }

    function renderCourseSel() {
        plates.forEach((p, i) => p.classList.toggle('md-sel', focus === 'plates' && i === sel));
        bars.forEach((b, i) => b.classList.toggle('md-sel', focus === 'row' && i === rowSel));
        auraUpdate();
    }

    function courseHint() {
        setHint(focus === 'plates' ? 'lrd' : 'lru', 'hint_choose');
    }

    function readyCourse() {
        renderCourseSel();
        courseHint();
        phase = 'pick';
    }

    // Tela de cursos com a batida do título (abertura, volta de uma luta)
    async function chooseCourse(myRun) {
        send('menu_shown');   // a música do menu (o C++ toca)
        clearScreen(screens.course);
        buildCourse();
        setHint('', null);
        stage.style.transitionDuration = '300ms';
        stage.style.opacity = '0';
        await wait(300);
        if (myRun !== run) return;
        await cut('course', 0, () => fitNames(plates));
        if (myRun !== run) return;
        await slam(el('md-tag'), 9);
        await wait(500);
        for (const p of plates.concat(bars)) {
            if (myRun !== run) return;
            restart(p, 'md-in');
            await wait(200);
            playSound('Next');
            await wait(120);
        }
        if (myRun !== run) return;
        readyCourse();
    }

    // Volta rápida às placas (das opções ou da escolha de lutador): sem nova batida
    async function backToCourse() {
        const myRun = ++run;
        phase = 'busy';
        setHint('', null);
        buildCourse();
        await cut('course', 250, () => {
            el('md-tag').classList.add('md-still');
            fitLine(el('md-tag'));
            fitNames(plates);
            plates.concat(bars).forEach((p) => p.classList.add('md-in'));
            renderCourseSel();
        });
        if (myRun !== run) return;
        readyCourse();
    }

    function courseInput(action) {
        if (focus === 'plates') {
            if (action === 'left' || action === 'right') {
                const next = stepIn(courses, sel, action === 'left' ? -1 : 1, () => false);
                if (next === sel) return;
                sel = next;
            } else if (action === 'down') {
                focus = 'row';
                if (ROW_ITEMS[rowSel].off) rowSel = stepIn(ROW_ITEMS, rowSel, 1, (it) => it.off);
                courseHint();
            } else {
                if (action === 'confirm') confirmCourse();
                return;
            }
        } else {
            if (action === 'left' || action === 'right') {
                const next = stepIn(ROW_ITEMS, rowSel, action === 'left' ? -1 : 1, (it) => it.off);
                if (next === rowSel) return;
                rowSel = next;
            } else if (action === 'up') {
                focus = 'plates';
                courseHint();
            } else {
                if (action === 'confirm' && ROW_ITEMS[rowSel].id === 'options') openOptions();
                else if (action === 'confirm' && ROW_ITEMS[rowSel].id === 'rankings') openRanks();
                else if (action === 'confirm' && ROW_ITEMS[rowSel].id === 'feedback') openFeedback();
                return;
            }
        }
        renderCourseSel();
        playSound('Next');
    }

    async function confirmCourse() {
        const myRun = run;
        phase = 'busy';
        setHint('', null);
        playSound('Select');
        restart(plates[sel], 'md-chosen');
        plates.concat(bars).forEach((p, i) => i !== sel && p.classList.add('md-fall'));
        await wait(300);
        restart(shaker, 'md-shaking');
        await wait(900);
        if (myRun !== run) return;
        await chooseFighter(myRun);
    }

    // ---------- Lutador ----------
    // Um campo do curso que vale para todos (número) ou por lutador ({vahn, noa, gala})
    function perFighter(field, f) {
        const v = courses[sel] && courses[sel][field];
        return v && typeof v === 'object' ? v[f.key] : v;
    }

    // As plaquinhas do forte e do fraco: ícone + "+ATK" / "-HP" (ou "Equilibrado")
    function traitsHtml(f) {
        const list = f.traits || DEFAULT_TRAITS[f.key] || [];
        return list.slice(0, 3).map((t) => {
            const stat = Array.isArray(t) ? t[0] : t.stat, sign = Array.isArray(t) ? t[1] : t.sign;
            const cls = sign > 0 ? 'md-up' : sign < 0 ? 'md-down' : 'md-even';
            const text = (sign > 0 ? '+' : sign < 0 ? '\u2212' : '') + T('stat_' + stat);
            return `<span class="md-trait ${cls}"><svg><use href="#md-i-${stat}"/></svg><b></b></span>`.replace('<b></b>', `<b>${text}</b>`);
        }).join('');
    }

    function buildFighters() {
        setFx(el('md-fighter-tag'), T('fighter_title'));
        const box = el('md-fighters');
        box.innerHTML = fighters.map((f) =>
            `<div class="md-plate md-fplate"><div class="md-portrait"><img src="images/${f.key}.png" alt=""></div>` +
            `<div class="md-bonus"><i></i><b></b></div>` +
            `<div class="md-name"></div><div class="md-traits">${traitsHtml(f)}</div></div>`).join('');
        fplates = Array.from(box.children);
        fplates.forEach((p, i) => {
            const f = fighters[i], bonus = perFighter('bonus', f);
            setArt(p.querySelector('.md-name'), f.name || T('fighter_' + f.key));
            // O reforço do curso (Master / Boss): um selo no canto do retrato
            const tag = p.querySelector('.md-bonus');
            tag.style.display = bonus ? '' : 'none';
            tag.querySelector('i').textContent = T('bonus');
            tag.querySelector('b').textContent = `+${bonus || 0}%`;
        });
    }

    function renderFighterSel() {
        fplates.forEach((p, i) => p.classList.toggle('md-sel', i === fsel));
    }

    async function chooseFighter(myRun) {
        clearScreen(screens.fighter);
        buildFighters();
        await cut('fighter', 300, () => fitNames(fplates));
        if (myRun !== run) return;
        await slam(el('md-fighter-tag'), 7);
        await wait(400);
        for (const p of fplates) {
            if (myRun !== run) return;
            restart(p, 'md-in');
            await wait(200);
            playSound('Next');
            await wait(120);
        }
        if (myRun !== run) return;
        if (fsel >= fplates.length) fsel = 0;
        renderFighterSel();
        setHint('lr', 'hint_choose', true);
        phase = 'fighter';
    }

    function fighterInput(action) {
        if (action === 'left' || action === 'right') {
            fsel = stepIn(fighters, fsel, action === 'left' ? -1 : 1, () => false);
            renderFighterSel();
            playSound('Next');
        } else if (action === 'confirm') {
            confirmFighter();
        } else if (action === 'cancel') {
            playSound('Cancel');
            backToCourse();
        }
    }

    async function confirmFighter() {
        const myRun = run;
        phase = 'busy';
        setHint('', null);
        playSound('Select');
        restart(fplates[fsel], 'md-chosen');
        fplates.forEach((p, i) => i !== fsel && p.classList.add('md-fall'));
        await wait(300);
        restart(shaker, 'md-shaking');
        await wait(900);
        if (myRun !== run) return;
        send('start', sel, fsel);
    }

    // ---------- Ranking ----------
    function rankTabs() {
        return [{ key: '', name: T('ranks_all') }].concat(courses.map((c) => ({ key: c.key, name: courseName(c), endless: isEndless(c) })));
    }

    // A aba Geral junta todos os cursos
    const onlineRanks = () => onlineMode > 0 && !localRanks;
    const boardKey = () => rtabs[rtab].key || 'all';

    function rankList() {
        const key = rtabs[rtab].key;
        if (onlineRanks()) return (boards[boardKey()] || { top: [] }).top;
        const counts = (r) => courses.some((c) => c.key === r.course);
        // Desempate: menos tempo; sem tempo vai depois; o resto fica na ordem recebida (a mais antiga primeiro)
        const t = (r) => (r.time > 0 ? r.time : Infinity);
        return ranks.filter((r) => (key ? r.course === key : counts(r)))
            .map((r, i) => [r, i])
            .sort((a, b) => b[0].points - a[0].points || t(a[0]) - t(b[0]) || a[1] - b[1])
            .map((p) => p[0])
            .slice(0, RANK_LIMIT);
    }

    // As colunas de uma linha (da lista ou do rodapé)
    function rankCells(row, r, n, general, endless) {
        row.appendChild(span('md-rk-n', String(n)));
        // O nome do jogador (só no online): até 12 caracteres, sem nome um traço
        const name = String(r.name || '').slice(0, 12);
        row.appendChild(span('md-rk-name' + (name ? '' : ' md-rk-none'), name || '-'));
        row.appendChild(span('md-rk-who', T('fighter_' + r.fighter)));
        if (general) {
            const c = courses.filter((x) => x.key === r.course)[0];
            row.appendChild(span('md-rk-course', c ? courseName(c) : r.course));
        }
        if (endless) row.appendChild(span('md-rk-hits', r.rounds > 0 ? String(r.rounds) : '-'));
        row.appendChild(span('md-rk-time', clock(r.time)));
        row.appendChild(span('md-rk-hits', r.hits > 0 ? String(r.hits) : '-'));
        row.appendChild(span('md-rk-pts', String(r.points)));
    }

    function span(cls, text) {
        const s = document.createElement('span');
        s.className = cls;
        s.textContent = text;
        return s;
    }

    // O tempo das lutas: m:ss, ou h:mm:ss passando de uma hora; sem tempo (entrada antiga), um traço
    function clock(ms) {
        if (!(ms > 0)) return '-';
        const s = Math.floor(ms / 1000), h = Math.floor(s / 3600), m = Math.floor((s % 3600) / 60), r = s % 60;
        const two = (v) => (v < 10 ? '0' : '') + v;
        return h ? `${h}:${two(m)}:${two(r)}` : `${m}:${two(r)}`;
    }

    // Um texto traduzido com o número ({n}) num <b> à parte, para ele ter a fonte dos números ("<b>8</b> Rounds")
    function withNumber(node, key, n) {
        node.textContent = '';
        if (!key) return;
        const parts = T(key, { n: '\u0001' }).split('\u0001');
        parts.forEach((text, i) => {
            if (i) {
                const b = document.createElement('b');
                b.className = 'md-n';
                b.textContent = String(n);
                node.appendChild(b);
            }
            if (text) node.appendChild(document.createTextNode(text));
        });
    }

    function renderRanks() {
        const tabs = el('md-tabs');
        tabs.innerHTML = '';
        rtabs.forEach((t, i) => {
            const d = span('md-tab' + (i === rtab ? ' md-sel' : ''), t.name);
            tabs.appendChild(d);
        });

        const general = !rtabs[rtab].key, endless = rtabs[rtab].endless;
        const list = rankList();
        const board = el('md-ranks-board');
        board.classList.toggle('md-general', general);
        const online = onlineRanks(), answer = online ? boards[boardKey()] : null;
        board.classList.toggle('md-has-me', !!answer);
        board.innerHTML = '';
        // O rodapé (online): a melhor corrida do jogador nesta aba, fixa, com a posição que o servidor calculou
        const footer = () => {
            if (!answer) return;
            const me = answer.me;
            const foot = document.createElement('div');
            foot.className = 'md-rk md-rk-me';
            if (me) rankCells(foot, me, me.place > 0 ? me.place : '-', general, endless);
            else foot.appendChild(span('md-rk-me-none', T('ranks_me_none')));
            board.appendChild(foot);
        };
        if (!list.length) {
            board.appendChild(span('md-rk-empty', T(!online ? 'ranks_empty' : answer ? 'ranks_empty_online' : answer === null ? 'ranks_offline' : 'ranks_loading')));
            footer();
            return list;
        }
        const head = document.createElement('div');
        head.className = 'md-rk md-rk-head';
        head.appendChild(span('md-rk-n', '#'));
        head.appendChild(span('md-rk-name', T('ranks_name')));
        head.appendChild(span('md-rk-who', T('ranks_fighter')));
        if (general) head.appendChild(span('md-rk-course', T('ranks_course')));
        if (endless) head.appendChild(span('md-rk-hits', T('ranks_rounds')));
        head.appendChild(span('md-rk-time', T('ranks_time')));
        head.appendChild(span('md-rk-hits', T('ranks_hits')));
        head.appendChild(span('md-rk-pts', T('points')));
        board.appendChild(head);
        list.slice(rtop, rtop + RANK_ROWS).forEach((r, k) => {
            const n = rtop + k + 1;
            const row = document.createElement('div');
            row.className = 'md-rk' + (n <= 3 ? ' md-rk-' + n : '') + (r.mine ? ' md-rk-mine' : '');
            rankCells(row, r, n, general, endless);
            board.appendChild(row);
        });
        footer();
        return list;
    }

    // Com mais de uma página: LB / RB (Q / E) pulam uma página e o canto diz quais linhas estão à vista
    function ranksHint(list) {
        const swap = onlineMode > 0 ? `<span class="md-page"><i>Y</i><i>R</i> ${T(localRanks ? 'hint_see_online' : 'hint_see_local')}</span>` : '';
        if (list.length <= RANK_ROWS) return setHint('lr', 'hint_browse', true, swap);
        const last = Math.min(rtop + RANK_ROWS, list.length);
        setHint('lrud', 'hint_browse', true, swap +
            `<span class="md-page"><i>LB</i><i>RB</i> ${T('hint_page')} <b>${rtop + 1}–${last} / ${list.length}</b></span>`);
    }

    // Mostra a aba, pedindo ao servidor se ela ainda não veio. A que falhou é pedida de novo na próxima visita
    function showTab() {
        rtop = 0;
        if (onlineRanks() && !boards[boardKey()]) {
            delete boards[boardKey()];
            send('ranks', boardKey());
        }
        const list = renderRanks();
        if (phase === 'ranks') ranksHint(list);
        return list;
    }

    async function openRanks() {
        const myRun = ++run;
        phase = 'busy';
        setHint('', null);
        playSound('Select');
        clearScreen(screens.ranks);
        setFx(el('md-ranks-tag'), T('rankings'));
        rtabs = rankTabs();
        rtab = 0;
        boards = {};
        localRanks = false;
        showTab();
        el('md-tabs').classList.remove('md-in');
        el('md-ranks-board').classList.remove('md-in');
        await cut('ranks', 250);
        if (myRun !== run) return;
        await slam(el('md-ranks-tag'), 6);
        el('md-tabs').classList.add('md-in');
        restart(el('md-ranks-board'), 'md-in');
        await wait(250);
        if (myRun !== run) return;
        phase = 'ranks';
        // O servidor pode ter respondido com a tela ainda abrindo: desenha o que já chegou (senão ficava no "Carregando")
        ranksHint(renderRanks());
    }

    function ranksInput(action) {
        // LB / RB (Q / E) chegam como tab_prev / tab_next: aqui pulam página (como na lista de Arts da luta); as abas
        // trocam no esquerda / direita
        if (action === 'tab_prev' || action === 'tab_next') action = action === 'tab_prev' ? 'page_prev' : 'page_next';
        if (action === 'left' || action === 'right') {
            const dir = action === 'left' ? -1 : 1;
            rtab = (rtab + dir + rtabs.length) % rtabs.length;
            showTab();
            playSound('Next');
        } else if (action === 'list' && onlineMode > 0) {
            localRanks = !localRanks;
            showTab();
            playSound('Next');
        } else if (action === 'up' || action === 'down' || action === 'page_prev' || action === 'page_next') {
            const max = Math.max(0, rankList().length - RANK_ROWS);
            const step = { up: -1, down: 1, page_prev: -RANK_ROWS, page_next: RANK_ROWS }[action];
            const next = Math.max(0, Math.min(max, rtop + step));
            if (next === rtop) return;
            rtop = next;
            ranksHint(renderRanks());
            playSound('Next');
        } else if (action === 'cancel' || action === 'confirm') {
            playSound('Cancel');
            backToCourse();
        }
    }

    // ---------- Opções ----------
    function buildOptions() {
        OPTIONS = ALL_OPTIONS.filter((id) => id !== 'online' || onlineMode !== null);
        el('md-options-board').innerHTML = OPTIONS.map((id) => (id === 'back'
            ? '<div class="md-opt md-opt-back"><span class="md-lbl"></span></div>'
            : `<div class="md-opt"><span class="md-lbl"></span>` +
              `<span class="md-pickv">${icon('md-i-tri', 'md-l')}<span class="md-v"></span>${icon('md-i-tri')}</span></div>`)).join('');
        optRows = Array.from(el('md-options-board').children);
        picked = { res: settings.res, mode: settings.mode };
        optionTexts();
    }

    // A resolução e a tela trocam juntas, no confirmar: passar por cada valor trocaria o modo do monitor a cada toque
    const displayRes = () => (picked.mode === BORDERLESS ? settings.desktop : picked.res);
    const displayChanged = () => picked.mode !== settings.mode || (picked.mode !== BORDERLESS && picked.res !== settings.res);

    function optionValue(id) {
        if (id === 'language') return (langs()[lang] && langs()[lang]._name) || lang;
        if (id === 'quality') return T('quality_' + (settings.quality >= 0 && settings.quality <= 4 ? settings.quality : 'custom'));
        if (id === 'resolution') return displayRes().replace('x', ' x ');
        if (id === 'display') return T('display_' + picked.mode);
        if (id === 'online') return T(onlineMode > 0 ? 'online_on' : 'online_off');
        return settings[id] + '%';
    }

    function optionTexts() {
        optRows.forEach((row, i) => {
            const id = OPTIONS[i];
            row.querySelector('.md-lbl').textContent = T(id);
            if (id === 'back') return;
            row.querySelector('.md-v').textContent = optionValue(id);
            row.classList.toggle('md-fixed', id === 'resolution' && picked.mode === BORDERLESS);
        });
        setFx(el('md-options-tag'), T('options'));
    }

    function renderOptionSel() {
        optRows.forEach((r, i) => r.classList.toggle('md-sel', i === osel));
        const back = OPTIONS[osel] === 'back';
        setHint(back ? 'ud' : 'udlr', back ? 'hint_choose' : 'hint_change', true,
            displayChanged() ? `<span class="md-page"><i>A</i><i>ENTER</i> ${T('hint_apply')}</span>` : '');
    }

    // Esquerda / direita numa linha. false = não há o que mudar
    function stepOption(id, dir) {
        if (id === 'language') {
            const codes = Object.keys(langs());
            if (codes.length < 2) return false;
            useLang(codes[(codes.indexOf(lang) + dir + codes.length) % codes.length]);
            send('language', lang);
        } else if (id === 'quality') {
            // Personalizada (-1) ou acima do Épico: o primeiro toque cai numa das quatro
            const next = Math.max(0, Math.min(3, settings.quality < 0 ? (dir < 0 ? 0 : 3) : settings.quality + dir));
            if (next === settings.quality) return false;
            settings.quality = next;
            send('setting', id, next);
        } else if (id === 'resolution') {
            const list = settings.resList, next = list.indexOf(picked.res) + dir;
            if (picked.mode === BORDERLESS || next < 0 || next >= list.length) return false;
            picked.res = list[next];
        } else if (id === 'display') {
            picked.mode = (picked.mode + dir + 3) % 3;
        } else if (id !== 'back') {
            const next = Math.max(0, Math.min(100, Math.round(settings[id] / 10 + dir) * 10));
            if (next === settings[id]) return false;
            settings[id] = next;
            send('setting', id, next);
        } else {
            return false;
        }
        return true;
    }

    async function openOptions(startAt) {
        const myRun = ++run;
        phase = 'busy';
        setHint('', null);
        playSound('Select');
        clearScreen(screens.options);
        buildOptions();
        await cut('options', 250);
        if (myRun !== run) return;
        await slam(el('md-options-tag'), 6);
        restart(el('md-options-board'), 'md-in');
        await wait(250);
        if (myRun !== run) return;
        osel = Math.max(0, OPTIONS.indexOf(startAt));
        renderOptionSel();
        phase = 'options';
    }

    function optionsInput(action) {
        if (action === 'up' || action === 'down') {
            osel = (osel + (action === 'up' ? -1 : 1) + optRows.length) % optRows.length;
            renderOptionSel();
            playSound('Next');
        } else if (OPTIONS[osel] === 'online' && (action === 'left' || action === 'right' || action === 'confirm')) {
            toggleOnline();
        } else if (action === 'left' || action === 'right') {
            if (!stepOption(OPTIONS[osel], action === 'left' ? -1 : 1)) return;
            optionTexts();
            if (OPTIONS[osel] === 'language') {
                el('md-options-tag').classList.add('md-still');
                fitLine(el('md-options-tag'));
            }
            renderOptionSel();
            playSound('Next');   // depois do 'setting': já toca no volume novo
        } else if (action === 'cancel' || (action === 'confirm' && OPTIONS[osel] === 'back')) {
            playSound('Cancel');
            backToCourse();
        } else if (action === 'confirm' && displayChanged()) {
            playSound('Select');
            send('setting', 'display', `${displayRes()}:${picked.mode}`);
        }
    }

    // ---------- Pergunta por cima da tela: resolve true no sim. O não já vem escolhido ----------
    let popDone = null, popSel = 1;

    function renderPopup() {
        Array.from(el('md-popup-board').querySelectorAll('.md-opt')).forEach((r, i) => r.classList.toggle('md-sel', i === popSel));
    }

    const optionLine = '<div class="md-opt md-opt-back"><span class="md-lbl"></span></div>';

    function ask(text, yes, no) {
        const before = phase, board = el('md-popup-board');
        board.innerHTML = '<p></p>' + optionLine + optionLine;
        board.firstChild.textContent = T(text);
        board.querySelectorAll('.md-lbl').forEach((n, i) => (n.textContent = T(i ? no : yes)));
        popSel = 1;
        renderPopup();
        el('md-popup').classList.add('md-on');
        restart(board, 'md-in');
        phase = 'popup';
        return new Promise((resolve) => (popDone = (answer) => {
            el('md-popup').classList.remove('md-on');
            phase = before;
            resolve(answer);
        }));
    }

    function popupInput(action) {
        if (action === 'up' || action === 'down') {
            popSel = 1 - popSel;
            renderPopup();
            playSound('Next');
        } else if (action === 'confirm' || action === 'cancel') {
            const yes = action === 'confirm' && popSel === 0;
            playSound(yes ? 'Select' : 'Cancel');
            popDone(yes);
        }
    }

    // ---------- Os termos do online: antes das placas (uma vez) ou ao ligar nas opções ----------
    let csel = 0, termsDone = null, termsFromOptions = false;

    function renderTerms() {
        Array.from(el('md-consent-board').querySelectorAll('.md-opt')).forEach((r, i) => r.classList.toggle('md-sel', i === csel));
    }

    // Resolve depois da resposta, já com o onlineMode certo e o C++ avisado
    async function askTerms(myRun, fromOptions) {
        clearScreen(screens.consent);
        setFx(el('md-consent-tag'), T('terms_title'));
        const board = el('md-consent-board');
        board.classList.remove('md-in');
        board.innerHTML = '<p></p><p></p>' + optionLine + optionLine;
        ['terms_dev', 'terms_data'].forEach((k, i) => (board.children[i].textContent = T(k)));
        board.querySelectorAll('.md-lbl').forEach((n, i) => (n.textContent = T(i ? 'terms_decline' : 'terms_accept')));
        csel = 0;
        termsFromOptions = !!fromOptions;
        renderTerms();
        await cut('consent', 300);
        if (myRun !== run) return;
        await slam(el('md-consent-tag'), 6);
        restart(board, 'md-in');
        await wait(250);
        if (myRun !== run) return;
        setHint('ud', 'hint_choose', termsFromOptions);
        phase = 'consent';
        await new Promise((resolve) => (termsDone = resolve));
    }

    async function termsInput(action) {
        if (action === 'up' || action === 'down') {
            csel = 1 - csel;
            renderTerms();
            playSound('Next');
            return;
        }
        const accept = action === 'confirm' && csel === 0;
        if (!accept && action !== 'confirm' && !(action === 'cancel' && termsFromOptions)) return;
        playSound(accept ? 'Select' : 'Cancel');
        // Nas opções o online já está desligado: recusar só volta
        if (!accept && !termsFromOptions && !(await ask('decline_text', 'decline_yes', 'decline_no'))) return;
        if (accept || !termsFromOptions) {
            onlineMode = accept ? 2 : 0;
            send('online', onlineMode);
        }
        phase = 'busy';
        termsDone();
    }

    async function toggleOnline() {
        if (onlineMode > 0) {
            playSound('Next');
            if (!(await ask('turn_off_text', 'turn_off_yes', 'decline_no'))) return;
            onlineMode = 0;
            send('online', 0);
            optionTexts();
            return;
        }
        const myRun = ++run;
        phase = 'busy';
        setHint('', null);
        playSound('Select');
        await askTerms(myRun, true);
        if (myRun === run) openOptions('online');
    }

    // ---------- Teclado da tela (o do nome e o do feedback) ----------
    function buildKeys(box, rows) {
        box.innerHTML = rows.map((r) => '<div>' + r.map((k) => `<span class="md-key${k.length > 1 ? ' md-wide' : ''}"></span>`).join('') + '</div>').join('');
        rows.forEach((r, y) => r.forEach((k, x) => {
            box.children[y].children[x].textContent = k.length > 1 || k === ' ' ? T('key_' + (k === ' ' ? 'space' : k)) : k;
        }));
    }

    function paintKeys(box, rows, row, col) {
        rows.forEach((r, y) => r.forEach((k, x) => {
            box.children[y].children[x].classList.toggle('md-sel', y === row && x === col);
        }));
    }

    // Entre a linha de letras e a de botões, a coluna mais perto na tela
    const nearCol = (col, from, to) => Math.min(to - 1, Math.floor((col + 0.5) * to / from));

    // ---------- Feedback / bug ----------
    const FB_KINDS = ['bug', 'idea', 'balance', 'other'];
    const FB_ROWS = ['ABCDEFGHIJ', 'KLMNOPQRST', 'UVWXYZ.,?!', '0123456789'].map((r) => r.split(''));
    FB_ROWS.push(['space', 'erase', 'back', 'send']);
    const FB_MAX = 500, FB_MIN = 5;
    // frow -1 = a linha das categorias. O texto fica se ele sair e voltar
    // fbCaps: só a primeira letra sai maiúscula (a Cinzel desenha as minúsculas como maiúsculas menores: não há tecla para trocar)
    let fbKind = 0, fbText = '', frow = -1, fcol = 0, fbCaps = true, fbTyping = false;

    function fbMessage(key) {
        const m = el('md-fb-msg');
        m.textContent = key ? T(key) : T(FB_KINDS[fbKind] === 'bug' ? 'fb_log' : 'fb_nolog') + (fbText ? `   ${fbText.length}/${FB_MAX}` : '');
        m.classList.toggle('md-warn', !!key && key !== 'fb_sending' && key !== 'fb_ok');
    }

    function renderFeedback() {
        const kinds = el('md-fb-kinds');
        kinds.classList.toggle('md-sel', frow < 0);
        Array.from(kinds.children).forEach((n, i) => n.classList.toggle('md-on', i === fbKind));
        el('md-fb-text').classList.toggle('md-empty', !fbText);
        el('md-fb-text').firstElementChild.textContent = fbText ? fbText + '_' : T(FB_KINDS[fbKind] === 'bug' ? 'fb_ask_bug' : 'fb_ask');
        el('md-fb-text').classList.toggle('md-full', el('md-fb-text').firstElementChild.offsetHeight > 88);
        paintKeys(el('md-fb-keys'), FB_ROWS, frow, fcol);
        fbMessage('');
    }

    async function openFeedback() {
        const myRun = ++run;
        phase = 'busy';
        setHint('', null);
        playSound('Select');
        clearScreen(screens.feedback);
        setFx(el('md-feedback-tag'), T('fb_title'));
        const kinds = el('md-fb-kinds');
        kinds.innerHTML = '';
        FB_KINDS.forEach((k) => kinds.appendChild(span('', T('fb_' + k))));
        el('md-fb-pc').textContent = T('pc_keyboard');
        buildKeys(el('md-fb-keys'), FB_ROWS);
        frow = -1;
        fbTyping = false;
        renderFeedback();
        el('md-feedback-board').classList.remove('md-in');
        await cut('feedback', 250);
        if (myRun !== run) return;
        await slam(el('md-feedback-tag'), 5);
        restart(el('md-feedback-board'), 'md-in');
        await wait(250);
        if (myRun !== run) return;
        feedbackReady();
    }

    function feedbackReady() {
        phase = 'feedback';
        setHint('lrud', 'hint_choose', false, `<span class="md-page">${icon('md-i-back', '')} ${T(fbText ? 'hint_erase' : 'hint_back')}</span>`);
    }

    function fbType(c) {
        if (fbText.length >= FB_MAX || (c === ' ' && (!fbText || fbText.slice(-1) === ' '))) return playSound('Cancel');
        const first = !fbText;
        fbText += c;
        if (fbCaps && c.toLowerCase() !== c.toUpperCase()) fbCaps = false;
        renderFeedback();
        if (first) feedbackReady();
        playSound('Next');
    }

    function fbErase() {
        fbText = fbText.slice(0, -1);
        if (!fbText) { fbCaps = true; feedbackReady(); }
        renderFeedback();
        playSound('Cancel');
    }

    function fbSend() {
        if (fbText.trim().length < FB_MIN) {
            fbMessage('fb_short');
            return playSound('Cancel');
        }
        phase = 'busy';
        setHint('', null);
        fbMessage('fb_sending');
        playSound('Select');
        send('feedback', FB_KINDS[fbKind], fbText.trim());
    }

    function feedbackInput(action) {
        if (action === 'up' || action === 'down') {
            // As categorias são mais uma linha, em cima do teclado
            const from = frow < 0 ? FB_KINDS.length : FB_ROWS[frow].length;
            fcol = frow < 0 ? fbKind : fcol;
            frow = (frow + 1 + (action === 'up' ? -1 : 1) + FB_ROWS.length + 1) % (FB_ROWS.length + 1) - 1;
            if (frow >= 0) fcol = nearCol(fcol, from, FB_ROWS[frow].length);
        } else if (action === 'left' || action === 'right') {
            const dir = action === 'left' ? -1 : 1;
            if (frow < 0) fbKind = (fbKind + dir + FB_KINDS.length) % FB_KINDS.length;
            else fcol = (fcol + dir + FB_ROWS[frow].length) % FB_ROWS[frow].length;
        } else if (action === 'tab_prev' || action === 'tab_next') {
            fbKind = (fbKind + (action === 'tab_prev' ? -1 : 1) + FB_KINDS.length) % FB_KINDS.length;
        } else if (action === 'cancel') {
            if (fbText) return fbErase();
            playSound('Cancel');
            return backToCourse();
        } else if (action === 'confirm') {
            const last = FB_ROWS.length - 1, k = frow < 0 ? '' : FB_ROWS[frow][fcol];
            if (fbTyping || frow < 0) {
                // Quem digitou: o primeiro Enter leva ao Enviar, o segundo envia
                if (fbTyping) { frow = last; fcol = FB_ROWS[last].indexOf('send'); } else { frow = 0; fcol = 0; }
            } else if (k === 'send') return fbSend();
            else if (k === 'back') { playSound('Cancel'); return backToCourse(); }
            else if (k === 'erase') return fbText ? fbErase() : playSound('Cancel');
            else if (k === 'space') return fbType(' ');
            else return fbType(fbCaps ? k : k.toLowerCase());
        } else return;
        fbTyping = false;
        renderFeedback();
        playSound('Next');
    }

    // O texto do teclado do PC vem do keypress (o caractere pronto, com acento). true = o keydown acabou aqui
    function feedbackKey(key) {
        if (key === 'Backspace') {
            if (fbText) fbErase();
            return true;
        }
        return key.length === 1;
    }

    // Os emojis de um caractere só (☺ ❤ ⭐) e os invisíveis que os montam; os de duas metades o C++ e o keypress já barram
    const EMOJI = /[\u200D\u203C\u2049\u20E3\u2300-\u23FF\u2600-\u27BF\u2B00-\u2BFF\u3030\u303D\u3297\u3299\uFE00-\uFE0F]/;

    function feedbackChar(c) {
        if (EMOJI.test(c)) return;
        fbTyping = true;
        fbType(c);
    }

    // ---------- O nome no ranking: o teclado da tela, ou o do PC (digitar e Enter) ----------
    const KEY_ROWS = ['ABCDEFGHIJ', 'KLMNOPQRST', 'UVWXYZ0123', '456789-_'].map((r) => r.split(''));
    KEY_ROWS[3].push(' ');
    KEY_ROWS.push(['erase', 'skip', 'ok']);
    const NAME_MAX = JRPGMuscleDomeNames.MAX;
    let nick = '', krow = 0, kcol = 0, upper = true, typing = false, doneAction = '';

    function renderName() {
        const slots = el('md-name-slots');
        slots.innerHTML = '';
        for (let i = 0; i < NAME_MAX; i++) slots.appendChild(span('md-slot' + (i === nick.length ? ' md-cur' : ''), nick[i] || ''));
        paintKeys(el('md-keys'), KEY_ROWS, krow, kcol);
    }

    function nameMessage(key) {
        const m = el('md-name-msg');
        m.textContent = T(key || 'name_rule');
        m.classList.toggle('md-warn', !!key);
    }

    async function enterName(name, action) {
        const myRun = ++run;
        phase = 'busy';
        doneAction = action;
        nick = JRPGMuscleDomeNames.check(name || '') === '' ? name : '';
        upper = !nick;
        typing = false;
        // Com um nome de antes, é só confirmar
        krow = nick ? KEY_ROWS.length - 1 : 0;
        kcol = nick ? KEY_ROWS[krow].indexOf('ok') : 0;
        clearScreen(screens.name);
        setFx(el('md-name-tag'), T('name_title'));
        el('md-name-pc').textContent = T('pc_keyboard');
        buildKeys(el('md-keys'), KEY_ROWS);
        el('md-keys').children[3].lastChild.classList.add('md-space');
        nameMessage('');
        renderName();
        el('md-name-board').classList.remove('md-in');
        await cut('name', 250);
        if (myRun !== run) return;
        await slam(el('md-name-tag'), 6);
        restart(el('md-name-board'), 'md-in');
        await wait(250);
        if (myRun !== run) return;
        nameReady();
    }

    function nameReady() {
        phase = 'name';
        setHint('lrud', 'hint_type', false, `<span class="md-page">${icon('md-i-back', '')} ${T('hint_erase')}</span>`);
    }

    function typeChar(c) {
        if (nick.length >= NAME_MAX || (c === ' ' && (!nick || nick.slice(-1) === ' '))) return playSound('Cancel');
        nick += c;
        if (upper && c.toLowerCase() !== c.toUpperCase()) upper = false;
        nameMessage('');
        renderName();
        playSound('Next');
    }

    function eraseChar() {
        if (!nick) return false;
        nick = nick.slice(0, -1);
        if (!nick) upper = true;
        nameMessage('');
        renderName();
        playSound('Cancel');
        return true;
    }

    async function leaveName() {
        const myRun = ++run;
        phase = 'busy';
        setHint('', null);
        playSound('Cancel');
        send('register', '');
        await fadeOut(300);
        if (myRun === run) send(doneAction);
    }

    function submitName() {
        const name = nick.replace(/ +$/, ''), problem = JRPGMuscleDomeNames.check(name);
        if (problem) {
            nameMessage('name_' + problem);
            return playSound('Cancel');
        }
        phase = 'busy';
        setHint('', null);
        playSound('Select');
        nick = name;
        renderName();
        el('md-name-msg').textContent = T('name_sending');
        el('md-name-msg').classList.remove('md-warn');
        send('register', name);
    }

    function nameInput(action) {
        const move = { up: [-1, 0], down: [1, 0], left: [0, -1], right: [0, 1] }[action];
        if (move) {
            typing = false;
            const from = KEY_ROWS[krow].length;
            krow = (krow + move[0] + KEY_ROWS.length) % KEY_ROWS.length;
            const n = KEY_ROWS[krow].length;
            kcol = move[0] ? nearCol(kcol, from, n) : (kcol + move[1] + n) % n;
            renderName();
            playSound('Next');
        } else if (action === 'cancel') {
            if (!eraseChar()) leaveName();
        } else if (action === 'confirm') {
            const k = KEY_ROWS[krow][kcol];
            if (typing || k === 'ok') submitName();
            else if (k === 'skip') leaveName();
            else if (k === 'erase') eraseChar();
            else typeChar(upper ? k : k.toLowerCase());
        }
    }

    // As teclas do PC na tela do nome: letras digitam (o WASD também), Enter confirma. true = o keydown acabou aqui
    // A letra vem do keypress: no Ultralight o key do keydown é o do teclado americano (sem ñ, ä, é, nem o espaço)
    function nameKey(key) {
        if (key === 'Backspace') eraseChar();
        return key === 'Backspace' || key.length === 1;
    }

    function nameChar(c) {
        if (!JRPGMuscleDomeNames.allowed(c)) return;
        const big = c.toUpperCase();   // 'ß' vira 'SS' e 'ÿ' vira 'Ÿ', que o ranking não aceita: ficam como estão
        typing = true;
        typeChar(upper && JRPGMuscleDomeNames.allowed(big) ? big : c);
    }

    // ---------- Contagens (tally, placar final) ----------
    // Conta de from até to em passos de 33 ms (setTimeout: o setInterval não é confiável no Ultralight)
    function count(node, from, to, ms, text, onStep, myRun) {
        return new Promise((resolve) => {
            const steps = Math.max(1, Math.round(ms / 33));
            let i = 0;
            const tick = () => {
                if (myRun !== run) return resolve(false);
                i = fast ? steps : i + 1;
                const v = Math.round(from + (to - from) * i / steps);
                node.textContent = text(v);
                if (onStep) onStep(v);
                if (i >= steps) resolve(true);
                else setTimeout(tick, 33);
            };
            tick();
        });
    }

    // O fim do placar: o teclado do nome se a corrida vai para o online, senão volta ao menu
    async function leaveScore(d, action, myRun) {
        if (d && d.register) return enterName(d.register.name, action);
        await fadeOut(300);
        if (myRun === run) send(action);
    }

    const line = (cls) => `<div class="md-tl${cls ? ' ' + cls : ''}"><span class="md-lbl"></span><span class="md-val"></span></div>`;

    // Abre a seção se o C++ chamou uma tela com ela fechada (depois de uma luta)
    function ensureOpen() {
        if (phase !== 'closed') return true;
        if (!UIState.canOpen('muscledome')) {
            log(`JRPGMuscleDome: estado atual '${UIState.get()}' não permite abrir.`);
            return false;
        }
        UIState.set('muscledome_open');
        show(null);
        setHint('', null);
        stage.style.transitionDuration = '0ms';
        stage.style.opacity = '0';
        section.classList.add('active');
        fitStage();
        phase = 'busy';
        if (typeof kickUIRepaint === 'function') kickUIRepaint();
        return true;
    }

    // Some com a seção e devolve o estado ao jogo (antes de cada luta e no close)
    function release() {
        run++;
        phase = 'closed';
        section.classList.remove('active');
        show(null);
        setHint('', null);
        UIState.set('hud_only');
        if (typeof kickUIRepaint === 'function') kickUIRepaint();
        const bridge = getBridge();
        if (bridge && typeof bridge.closemenu === 'function') bridge.closemenu();
    }

    // ---------- Teste no navegador: faz o papel do C++ ----------
    function previewReply(action, a, b) {
        log(`MuscleDome preview: ${action} ${a === undefined ? '' : a} ${b === undefined ? '' : b}`);
        const P = previewMode;
        if (action === 'start') {
            Object.assign(P, { course: a, fighter: b, rounds: isEndless(courses[a]) ? Infinity : courses[a].rounds, total: 0, hpMax: 300, hp: 300 });
            setTimeout(() => api.roundCard(1), 300);
        } else if (action === 'round_done') {
            // "luta" de mentira: perde HP e volta com a fórmula do original (RE: FUN_801D1184)
            setTimeout(() => {
                const endless = isEndless(courses[P.course]);
                if (a >= (P.lose || (endless ? 4 : Infinity))) return api.gameOver(endless ? Object.assign({ rounds: a - 1, total: P.total }, previewEnd()) : undefined);
                P.hp = Math.max(1, P.hp - Math.round(rand(0.3, 0.7) * P.hpMax));
                const turns = 2 + Math.floor(rand(0, 6));
                const rows = endless ? { recovery: Math.floor(P.hpMax / 5) } : {
                    round: Math.floor(a * 2 * P.hpMax / 100),
                    turns: Math.floor(Math.min(turns, 8) * P.hpMax / 100),
                    outcome: Math.floor(8 * P.hpMax / 100),
                };
                // a pontuação própria: base do round x (100% + bônus), aqui com bônus ao acaso
                const points = Math.floor(100 * a * (PREVIEW_MULT[courses[P.course].key] || 1) * rand(1.6, 2.6));
                P.total += points;
                api.tally({ round: a, hp: P.hp, hpMax: P.hpMax, rows, points, total: P.total });
                P.hp = Math.min(P.hpMax, P.hp + (endless ? rows.recovery : rows.round + rows.turns + rows.outcome));
            }, 1200);
        } else if (action === 'tally_done') {
            if (a < P.rounds) api.roundCard(a + 1);
            else api.courseClear(Object.assign({ total: P.total, time: 402310, hits: 11 }, previewEnd()));
        } else if (action === 'clear_done' || action === 'gameover_done') {
            // Só curso completo entra no ranking; game over não registra nada
            if (action === 'clear_done') {
                ranks.push({ course: courses[P.course].key, fighter: fighters[P.fighter].key, points: P.total,
                    time: Math.floor(rand(300, 900) * 1000), hits: 6 + Math.floor(rand(0, 12)) });
            }
            api.menu();
        } else if (action === 'ranks') {
            setTimeout(() => api.onlineRanks(a, P.offline ? null : previewBoard(a)), 600);
        } else if (action === 'register' && a) {
            const status = P.offline ? 'queued' : a === 'Caruban' ? 'name_taken' : 'ok';
            setTimeout(() => api.registered({ status, place: 26, placeAll: 214, points: P.total }), 900);
        } else if (action === 'feedback') {
            setTimeout(() => api.feedbackSent(P.offline ? 'offline' : 'ok'), 700);
        } else if (action === 'setting' && a === 'display') {
            const [res, mode] = b.split(':');
            api.setSettings(Object.assign({}, settings, { res, mode: Number(mode) }));
        }
    }

    const previewEnd = () => (onlineMode > 0 ? { register: { name: previewMode.name || '' } } : {});

    // 130 corridas por curso com nomes; a do jogador no top 100 do Iniciante e fora no resto
    function previewBoard(key) {
        const names = ['Caruban', 'Tetsu', 'Songi', 'Meta', 'Zeto', 'Muscle_Dome1', 'WWWWWWWWWWWW', 'Mei', 'Kazan', 'Rapp'];
        const fk = ['vahn', 'noa', 'gala'];
        const best = { beginner: 22000, expert: 44000, master: 218000, boss: 574000, infinity: 538000 };
        const top = [];
        for (let i = 0; i < RANK_LIMIT; i++) {
            const c = key === 'all' ? (i < 60 ? 'boss' : 'infinity') : key;
            top.push({ course: c, fighter: fk[i % 3], name: names[i % names.length].slice(0, i >= names.length ? 9 : 12) + (i >= names.length ? i : ''),
                points: Math.floor(best[c] * (0.7 - i * 0.004)), time: 300000 + i * 4000, hits: 6 + (i * 7) % 13, rounds: c === 'infinity' ? 29 - Math.floor(i / 6) : 0 });
        }
        if (key === 'expert') return { top: top.slice(0, 5), me: null };
        const me = { course: key === 'all' ? 'boss' : key, fighter: 'noa', name: 'Thiago', points: 13300, time: 377800, hits: 17, rounds: 4, mine: true, place: 214 };
        if (key === 'beginner') { me.place = 26; top[25] = me; }
        return { top, me };
    }

    const api = {
        open(payload) {
            payload = payload || {};
            courses = (payload.courses || PREVIEW_COURSES).map((c) => Object.assign({}, c));
            fighters = (payload.fighters || DEFAULT_FIGHTERS).map((f) => Object.assign({}, f));
            useLang(payload.lang || storedLang() || lang);
            if (payload.ranks) api.setRanks(payload.ranks);
            onlineMode = payload.online ? payload.online.mode : null;
            if (payload.version) version = payload.version;
            if (payload.settings) settings = Object.assign({}, payload.settings);
            if (!ensureOpen()) return;
            const myRun = ++run;
            phase = 'busy';
            sel = 0;
            fsel = 0;
            focus = 'plates';
            const withIntro = payload.intro !== false;
            (async () => {
                if (withIntro) {
                    clearScreen(screens.intro);
                    setFx(el('md-welcome'), T('welcome'));   // direto sobre a câmera da parede, sem fundo
                    await cut('intro', 300);
                    await wait(400);
                    if (myRun !== run) return;
                    playSound('VO_MD_Welcome');
                    await slam(el('md-welcome'), 8);
                    await wait(VO_MS.welcome - 190 + 300);
                    if (myRun !== run) return;
                }
                if (onlineMode === -1) await askTerms(myRun);
                if (myRun !== run) return;
                await chooseCourse(myRun);
            })();
        },

        // A UI foi para a parede (C++, AJRPGMuscleDome::WallScreen) ou voltou para a tela. Repetido a cada 0,25 s
        wall(on, aspect) {
            const a = on ? (Number(aspect) > 0 ? Number(aspect) : 16 / 9) : 0;
            if (a === wallAspect) return;
            wallAspect = a;
            if (phase !== 'closed') fitStage();
        },

        setRanks(list) {
            ranks = (list || []).map((r) => Object.assign({}, r));
        },

        setCourses(list) {
            courses = list.map((c) => Object.assign({}, c));
            if (phase !== 'pick') return;   // as placas são refeitas a cada volta ao menu
            plates.forEach((p, i) => courses[i] && !isEndless(courses[i]) && withNumber(p.querySelector('.md-count'), 'rounds', courses[i].rounds));
        },

        onlineRanks(key, answer) {
            boards[key] = answer && Array.isArray(answer.top) ? answer : null;
            if (phase !== 'ranks' && phase !== 'busy') return;
            if (!rtabs.length || !screens.ranks.classList.contains('md-on') || !onlineRanks() || boardKey() !== key) return;
            const list = renderRanks();
            if (phase === 'ranks') ranksHint(list);
        },

        // A resposta ao formulário: 'ok', 'offline', 'wait' (mensagens demais) ou 'short' (recusado: só símbolos, sem uma letra). Só o ok apaga o texto e volta ao menu
        async feedbackSent(status) {
            if (phase !== 'busy' || !screens.feedback.classList.contains('md-on')) return;
            if (status !== 'ok') {
                fbMessage(status === 'wait' || status === 'short' ? 'fb_' + status : 'fb_offline');
                playSound('Cancel');
                return feedbackReady();
            }
            const myRun = run;
            fbText = '';
            fbCaps = true;
            fbMessage('fb_ok');
            playSound('Select');
            await wait(1500);
            if (myRun === run) backToCourse();
        },

        // A resposta do servidor ao nome: de volta ao teclado, ou a tela final com a posição
        async registered(d) {
            if (phase !== 'busy' || !screens.name.classList.contains('md-on')) return;
            if (d.status === 'bad_name' || d.status === 'name_taken') {
                nameMessage(d.status === 'bad_name' ? 'name_bad' : 'name_taken');
                playSound('Cancel');
                return nameReady();
            }
            const myRun = ++run;
            phase = 'tally';
            fast = false;
            clearScreen(screens.result);
            setFx(el('md-result-tag'), T('result_' + d.status));
            const board = el('md-result-board');
            board.classList.remove('md-in');
            const rows = d.status === 'ok' && d.place > 0 ? [['result_place', '#' + d.place], ['result_place_all', d.placeAll > 0 ? '#' + d.placeAll : '-']] : [];
            board.innerHTML = '<div class="md-who"></div>' + rows.map(() => line('md-tot')).join('') + '<p></p>';
            board.querySelector('.md-who').textContent = nick;
            board.querySelectorAll('.md-tl').forEach((n, i) => {
                n.querySelector('.md-lbl').textContent = T(rows[i][0]);
                n.querySelector('.md-val').textContent = rows[i][1];
            });
            board.querySelector('p').textContent = rows.length ? '' : T('result_text_' + d.status);
            await cut('result', 250);
            if (myRun !== run) return;
            await slam(el('md-result-tag'), 8);
            restart(board, 'md-in');
            playSound('SFX_MD_TallyCoinLast');
            await hold(rows.length ? 3500 : 5000);
            if (myRun !== run) return;
            await fadeOut(300);
            if (myRun === run) send(doneAction);
        },

        setSettings(s) {
            settings = Object.assign({}, s);
            picked = { res: settings.res, mode: settings.mode };
            if (phase !== 'options') return;
            optionTexts();
            renderOptionSel();
        },

        // Volta às placas depois do fim de um curso ou do game over
        menu() {
            if (!courses.length) return api.open({ intro: false });
            if (!ensureOpen()) return;
            const myRun = ++run;
            phase = 'busy';
            focus = 'plates';
            chooseCourse(myRun);
        },

        async roundCard(n) {
            if (!ensureOpen()) return;
            const myRun = ++run;
            phase = 'busy';
            setHint('', null);
            clearScreen(screens.round);
            setFx(el('md-round-word'), T('round'));
            setFx(el('md-round-num'), String(n));
            setFx(el('md-fight'), T('fight'));
            await cut('round', 300);
            if (myRun !== run) return;
            if (n <= MAX_ROUNDS) playSound('VO_MD_Round_' + String(n).padStart(2, '0'));
            await slam(el('md-round-word'), 6);
            await wait(250);
            await slam(el('md-round-num'), 9);
            await wait(Math.max(600, VO_MS.round - 690));
            if (myRun !== run) return;
            // ROUND sai; só o round 1 tem o FIGHT! (nos outros iria demorar demais entre as lutas)
            restart(el('md-round-word'), 'md-gone');
            restart(el('md-round-num'), 'md-gone');
            screens.round.querySelectorAll('.md-crack').forEach((c) => (c.style.opacity = '0'));
            await wait(300);
            if (n === 1) {
                playSound('VO_MD_Fight');
                await slam(el('md-fight'), 10);
                await wait(VO_MS.fight - 190);
                if (myRun !== run) return;
                restart(el('md-fight'), 'md-gone');
                screens.round.querySelectorAll('.md-crack').forEach((c) => (c.style.opacity = '0'));
                await wait(350);
            }
            if (myRun !== run) return;
            // A UI fica por cima do fade da luta: o cartão sai e a seção se fecha antes da transição
            release();
            send('round_done', n);
        },

        // Depois de um round vencido: três linhas de HP enchem a barra, depois os pontos do round e o total
        async tally(d) {
            if (!ensureOpen()) return;
            const myRun = ++run;
            phase = 'tally';
            fast = false;
            setHint('', null);
            clearScreen(screens.tally);
            setFx(el('md-tally-tag'), T('round_clear', { n: d.round }));
            const rows = d.rows || {};
            const lines = rows.recovery !== undefined ? [['row_recovery', rows.recovery]]
                : [['row_round', rows.round || 0], ['row_turns', rows.turns || 0], ['row_outcome', rows.outcome || 0]];
            const board = el('md-tally-board');
            board.classList.remove('md-in');
            board.innerHTML = lines.map(() => line('')).join('') +
                `<div class="md-hp"><span class="md-lbl"></span><div class="md-hpbar"><div class="md-hpfill"></div></div><span class="md-hpv"></span></div>` +
                `<div class="md-sep"></div>` + line('md-pts') + line('md-tot');
            const ls = board.querySelectorAll('.md-tl'), pts = ls[lines.length], tot = ls[lines.length + 1];
            lines.forEach((l, i) => {
                ls[i].querySelector('.md-lbl').textContent = T(l[0]);
                ls[i].querySelector('.md-val').textContent = '+0';
            });
            pts.querySelector('.md-lbl').textContent = T('points');
            tot.querySelector('.md-lbl').textContent = T('total');
            const points = d.points || 0, total = d.total || 0;
            pts.querySelector('.md-val').textContent = '+0';
            tot.querySelector('.md-val').textContent = String(total - points);
            board.querySelector('.md-hp .md-lbl').textContent = T('hp');
            const hpMax = Math.max(1, d.hpMax || 1);
            let hp = Math.max(0, Math.min(hpMax, d.hp || 0));
            const fill = board.querySelector('.md-hpfill'), hpv = board.querySelector('.md-hpv');
            const setHp = (v) => {
                const shown = Math.min(hpMax, v);
                fill.style.width = (100 * shown / hpMax).toFixed(1) + '%';
                hpv.textContent = `${shown} / ${hpMax}`;
            };
            setHp(hp);

            await cut('tally', 300);
            if (myRun !== run) return;
            await slam(el('md-tally-tag'), 7);
            await wait(300);
            restart(board, 'md-in');
            await wait(350);
            for (let i = 0; i < lines.length; i++) {
                if (myRun !== run) return;
                const v = lines[i][1], base = hp;
                if (v > 0) playSound('SFX_MD_TallyCoin');
                if (!await count(ls[i].querySelector('.md-val'), 0, v, v > 0 ? 500 : 0, (k) => '+' + k, (k) => setHp(base + k), myRun)) return;
                hp = Math.min(hpMax, base + v);
                await wait(fast ? 0 : 150);
            }
            playSound('SFX_MD_TallyCoinLast');
            if (!await count(pts.querySelector('.md-val'), 0, points, 600, (k) => '+' + k, null, myRun)) return;
            if (!await count(tot.querySelector('.md-val'), total - points, total, 600, String, null, myRun)) return;
            await hold(1600);
            if (myRun !== run) return;
            await fadeOut(300);
            if (myRun !== run) return;
            send('tally_done', d.round);
        },

        // Curso completo: a pontuação final, depois o C++ chama menu()
        async courseClear(d) {
            if (!ensureOpen()) return;
            const myRun = ++run;
            phase = 'tally';
            fast = false;
            setHint('', null);
            clearScreen(screens.score);
            setFx(el('md-score-tag'), T('course_clear'));
            const board = el('md-score-board');
            board.classList.remove('md-in');
            const facts = [[d && d.time > 0, 'ranks_time', () => clock(d.time)], [d && d.hits > 0, 'ranks_hits', () => String(d.hits)]].filter((f) => f[0]);
            board.innerHTML = line('md-final') + facts.map(() => line('')).join('') + (d && d.note ? '<p></p>' : '');
            board.querySelector('.md-lbl').textContent = T('final_score');
            facts.forEach((f, i) => {
                const row = board.children[i + 1];
                row.querySelector('.md-lbl').textContent = T(f[1]);
                row.querySelector('.md-val').textContent = f[2]();
            });
            if (d && d.note) board.querySelector('p').textContent = T('note_' + d.note);
            const val = board.querySelector('.md-val');
            val.textContent = '0';
            await cut('score', 300);
            if (myRun !== run) return;
            await slam(el('md-score-tag'), 10);
            await wait(400);
            restart(board, 'md-in');
            await wait(350);
            playSound('SFX_MD_TallyCoinLast');
            if (!await count(val, 0, (d && d.total) || 0, 1200, String, null, myRun)) return;
            await hold(2600);
            if (myRun !== run) return;
            await leaveScore(d, 'clear_done', myRun);
        },

        // Derrota: GAME OVER na parede (no Infinity, com os rounds vencidos e os pontos), depois o C++ chama menu()
        async gameOver(d) {
            if (!ensureOpen()) return;
            const myRun = ++run;
            phase = 'tally';
            fast = false;
            setHint('', null);
            clearScreen(screens.over);
            setFx(el('md-over-tag'), T('game_over'));
            const board = el('md-over-board');
            screens.over.classList.toggle('md-scored', !!d);
            board.classList.remove('md-in');
            if (d) {
                board.innerHTML = line('') + line('md-tot') + (d.note ? '<p></p>' : '');
                if (d.note) board.querySelector('p').textContent = T('note_' + d.note);
                const labels = board.querySelectorAll('.md-lbl'), values = board.querySelectorAll('.md-val');
                labels[0].textContent = T('rounds_cleared');
                labels[1].textContent = T('final_score');
                values[0].textContent = String(d.rounds || 0);
                values[1].textContent = '0';
            }
            await cut('over', 300);
            await wait(300);
            if (myRun !== run) return;
            playSound('VO_MD_GameOver');
            await slam(el('md-over-tag'), 12);
            if (d) {
                await wait(900);
                if (myRun !== run) return;
                restart(board, 'md-in');
                await wait(350);
                playSound('SFX_MD_TallyCoinLast');
                if (!await count(board.querySelector('.md-tot .md-val'), 0, d.total || 0, 1200, String, null, myRun)) return;
            }
            await hold(VO_MS.gameover + 900);
            if (myRun !== run) return;
            await leaveScore(d, 'gameover_done', myRun);
        },

        // Fecha devolvendo o input ao jogo (padrão timed-close do shell)
        close() {
            if (phase === 'closed') return;
            const myRun = ++run;
            phase = 'busy';
            stage.style.transitionDuration = '300ms';
            stage.style.opacity = '0';
            setTimeout(() => {
                if (myRun !== run) return;  // reaberta durante o fade
                release();
                previewMode = false;
            }, 320);
        },

        handleInput(action) {
            if (phase === 'pick') courseInput(action);
            else if (phase === 'fighter') fighterInput(action);
            else if (phase === 'ranks') ranksInput(action);
            else if (phase === 'options') optionsInput(action);
            else if (phase === 'consent') termsInput(action);
            else if (phase === 'popup') popupInput(action);
            else if (phase === 'feedback') feedbackInput(action);
            else if (phase === 'name') nameInput(action);
            else if (phase === 'tally' && action === 'confirm') fast = true;
        },

        // Teste no navegador (ponte offline): abre com os cursos de exemplo e faz o papel do C++
        // preview({online: true}): com o servidor de mentira (consent: abre perguntando; name: o nome salvo; offline: ele não responde)
        preview(opts) {
            previewMode = Object.assign({ lose: 0 }, opts);
            const online = previewMode.online ? { online: { mode: previewMode.consent ? -1 : 1 } } : {};
            api.open(Object.assign({ ranks: PREVIEW_RANKS, intro: previewMode.intro !== false }, online));
        },

        // Quanto custou o último quadro da aura (ms), para conferir no Ultralight
        auraCost() { return auraMs; },
        bakeAura,

        forceCloseIfVisible() {
            if (section.classList.contains('active') && UIState.get() !== 'muscledome_open') api.reset();
        },

        // Limpa estado herdado (resetUIShell entre sessões PIE)
        reset() {
            run++;
            phase = 'closed';
            previewMode = false;
            section.classList.remove('active');
            show(null);
            el('md-popup').classList.remove('md-on');
            setHint('', null);
            Object.keys(screens).forEach((k) => clearScreen(screens[k]));
            stage.style.opacity = '0';
        }
    };

    // --- Teclado local (mesmas ações semânticas do controle, que o C++ traduz). No jogo o Escape não chega aqui (o C++ o
    // troca pelo triggerAnimateOutAndClose do 99_boot.js, que dá no mesmo cancelar); no navegador, chega ---
    const KEYS = {
        ArrowUp: 'up', w: 'up', W: 'up', ArrowDown: 'down', s: 'down', S: 'down',
        ArrowLeft: 'left', a: 'left', A: 'left', ArrowRight: 'right', d: 'right', D: 'right',
        Enter: 'confirm', ' ': 'confirm', Backspace: 'cancel', Escape: 'cancel',
        q: 'tab_prev', Q: 'tab_prev', e: 'tab_next', E: 'tab_next', r: 'list', R: 'list',
    };
    window.addEventListener('keydown', (event) => {
        if (UIState.get() !== 'muscledome_open') return;
        if (event.ctrlKey && event.altKey) return;   // AltGr: só digita (@, €), não navega
        // Sem preventDefault: ele cancelaria o keypress, que traz o caractere
        if (phase === 'name' && !event.ctrlKey && !event.altKey && nameKey(event.key)) return;
        if (phase === 'feedback' && !event.ctrlKey && !event.altKey && feedbackKey(event.key)) return;
        if (!KEYS[event.key]) return;
        handleUIInput(KEYS[event.key]);
        event.preventDefault();
    });
    window.addEventListener('keypress', (event) => {
        const code = event.charCode || event.which || 0;
        if (UIState.get() !== 'muscledome_open' || (phase !== 'name' && phase !== 'feedback') || code < 32 || (code >= 127 && code < 160) || (code >= 0xD800 && code < 0xE000)) return;
        (phase === 'name' ? nameChar : feedbackChar)(String.fromCharCode(code));
    });

    return api;
})();
