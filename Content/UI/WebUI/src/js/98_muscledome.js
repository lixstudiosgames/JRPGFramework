// 98_muscledome.js - Muscle Dome (o modo de lutas em sequência; plano em Docs/MUSCLE_DOME.md)
//
// A seção não tem fundo: no jogo ela fica sobre a câmera que filma a parede do mapa.
// Fluxo: open() → "Welcome to the Muscle Dome!" sobre preto → título + placas dos cursos (+ Multiplayer / Options
// embaixo) → curso → lutador → 'start' → roundCard(n) → luta → tally() → roundCard(n+1) ... → courseClear() ou
// gameOver() → menu(). Não existe saída do menu: o modo é o build inteiro.
//
// C++ → JS
//   JRPGMuscleDome.open({courses, fighters, lang, intro})
//       courses:  [{key, name?, rounds, stars, kind, level?}]   kind: '' | 'boss' | 'custom' (custom: apagada, não escolhível)
//                 level: número, ou {vahn: 12, noa: 11, gala: 13} por lutador; só aparece na placa do lutador
//       fighters: [{key, name?}] (padrão Vahn, Noa, Gala; a foto é images/<key>.png)
//       lang:     código do idioma salvo ('en', 'pt'...); intro: false = direto nas placas, sem o Welcome
//       ranks:    [{course, fighter, points}] (course e fighter são keys; só cursos completos); o painel ordena e filtra
//       Nomes sem 'name' vêm do arquivo de idioma (course_<key>, fighter_<key>).
//   JRPGMuscleDome.roundCard(n)          ROUND n (+ FIGHT! só no round 1)
//   JRPGMuscleDome.tally({round, hp, hpMax, rows: {round, turns, outcome}, points, total})
//       hp = HP antes da recuperação; rows = HP recuperado por linha; points = do round; total = já somado
//   JRPGMuscleDome.courseClear({total})  ·   JRPGMuscleDome.gameOver()
//   JRPGMuscleDome.menu()                volta às placas (com a batida do título), sem o Welcome
//   JRPGMuscleDome.setRanks(ranks)       troca a lista do ranking (antes do menu(), depois de uma corrida)
//   JRPGMuscleDome.close()   ·   JRPGMuscleDome.preview({lose}) (teste no navegador; lose = perde nesse round)
// JS → C++   bridge.onmuscledome(action, a, b)
//   'start', curso, lutador     os índices escolhidos: monte o grupo e chame roundCard(1)
//   'round_done', n             o cartão acabou e a seção já se fechou (estado hud_only): a luta pode começar
//   'tally_done', n             chame roundCard(n + 1) ou courseClear()
//   'clear_done' · 'gameover_done'   chame menu()
//   'language', código          o jogador trocou o idioma nas opções: salvar
//
// Ranking: por enquanto só local (o jogador e seus lutadores); quando houver multiplayer, online. Aba Geral primeiro
// (todos os cursos, mais pontos no topo), depois uma por curso; cursos 'custom' não entram.
//
// Entrada: só pelas ações semânticas do handleUIInput (o C++ traduz teclado e controle, com os remaps).
// Textos: src/lang/muscledome.<código>.js, um arquivo por idioma. Sons: Next / Select / Cancel e os SFX/VO_MD_*.

window.JRPGMuscleDome = (function () {

    // As falas do narrador vão até VO_MD_Round_16; dali em diante o cartão aparece sem voz
    const MAX_ROUNDS = 16;
    // Durações das falas (segundos * 1000): o som toca pela ponte e o JS não sabe quando ele acaba
    const VO_MS = { welcome: 3650, round: 2450, fight: 1950, gameover: 2240 };
    const DEFAULT_FIGHTERS = [{ key: 'vahn' }, { key: 'noa' }, { key: 'gala' }];
    // Só para o preview: os levels são provisórios (o balanceamento é a parte 7)
    const PREVIEW_COURSES = [
        { key: 'beginner', rounds: 8, stars: 1, kind: '', level: 10 },
        { key: 'expert', rounds: 8, stars: 2, kind: '', level: 20 },
        { key: 'master', rounds: 13, stars: 3, kind: '', level: 30 },
        { key: 'boss', rounds: 5, stars: 0, kind: 'boss', level: 35 },
        { key: 'custom', rounds: 8, stars: 0, kind: 'custom' },
    ];
    // Só para o preview: pontuações inventadas para ver o painel cheio
    const PREVIEW_RANKS = [
        { course: 'beginner', fighter: 'vahn', points: 818 }, { course: 'beginner', fighter: 'noa', points: 702 },
        { course: 'beginner', fighter: 'gala', points: 655 }, { course: 'expert', fighter: 'gala', points: 1390 },
        { course: 'expert', fighter: 'vahn', points: 1104 }, { course: 'master', fighter: 'vahn', points: 9120 },
        { course: 'master', fighter: 'noa', points: 7480 }, { course: 'boss', fighter: 'noa', points: 2240 },
        { course: 'boss', fighter: 'gala', points: 1980 }, { course: 'custom', fighter: 'vahn', points: 99999 },
    ];
    const ROW_ITEMS = [{ id: 'multiplayer', off: true }, { id: 'rankings' }, { id: 'options' }];
    const RANK_ROWS = 6;   // linhas visíveis no quadro; cima / baixo rolam o resto

    const section = document.getElementById('screen-muscledome');
    const stage = document.getElementById('md-stage');
    const shaker = document.getElementById('md-shake');
    const el = (id) => document.getElementById(id);
    const screens = {};
    ['intro', 'course', 'fighter', 'round', 'tally', 'score', 'over', 'ranks', 'options'].forEach((k) => (screens[k] = el('md-' + k)));

    let courses = [];
    let fighters = [];
    let plates = [];       // placas dos cursos
    let bars = [];         // linha de baixo (Multiplayer, Options)
    let fplates = [];      // placas dos lutadores
    let optRows = [];
    let ranks = [];
    let rtabs = [], rtab = 0, rtop = 0;
    let sel = 0, rowSel = 1, fsel = 0, osel = 0;
    let focus = 'plates';  // na tela de cursos: 'plates' | 'row'
    // 'closed' | 'busy' (animação, sem input) | 'pick' | 'fighter' | 'ranks' | 'options' | 'tally' (confirm acelera)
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
    function fitStage() {
        if (!window.innerWidth || !window.innerHeight) return;
        const w = Math.round(480 * Math.min(21 / 9, Math.max(16 / 9, window.innerWidth / window.innerHeight)));
        stage.style.width = w + 'px';
        const k = Math.min(window.innerWidth / w, window.innerHeight / 480);
        stage.style.transform = `translate(-50%, -50%) scale(${k})`;
    }
    window.addEventListener('resize', () => { if (phase !== 'closed') fitStage(); });

    function restart(node, cls) {
        node.classList.remove(cls);
        void node.offsetWidth;  // reinicia a animação
        node.classList.add(cls);
    }

    function show(name) {
        Object.keys(screens).forEach((k) => screens[k].classList.toggle('md-on', k === name));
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

    function setHint(dirs, key) {
        const h = el('md-hint');
        if (!key) { h.classList.remove('md-on'); return; }
        h.innerHTML = dirs.split('').map((c) => icon(ARROWS[c][0], ARROWS[c][1])).join(' ') + ' ' + T(key);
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
            for (let size = parseFloat(getComputedStyle(n).fontSize); n.scrollWidth > n.clientWidth && size > 14; size -= 2) {
                n.style.fontSize = size + 'px';
            }
        });
    }

    // ---------- Cursos ----------
    // Custom: placeholder da customização completa (nível, inimigos...); até lá a placa não é escolhível
    const isOff = (c) => c.kind === 'custom';
    const courseName = (c) => c.name || T('course_' + c.key);

    function markHtml(c) {
        if (c.kind === 'boss') return icon('md-i-skull');
        if (c.kind === 'custom') return icon('md-i-gear');
        return icon('md-i-star').repeat(Math.max(1, c.stars || 1));
    }

    function buildCourse() {
        el('md-tag').firstElementChild.textContent = T('title');
        const box = el('md-plates');
        box.innerHTML = courses.map((c) =>
            `<div class="md-plate${c.kind ? ' md-' + c.kind : ''}${isOff(c) ? ' md-off' : ''}"><div class="md-brush"></div>` +
            `<div class="md-name"></div><div class="md-mark${c.kind ? ' md-big' : ''}">${markHtml(c)}</div>` +
            `<div class="md-count"></div></div>`).join('');
        plates = Array.from(box.children);
        plates.forEach((p, i) => {
            p.querySelector('.md-name').textContent = courseName(courses[i]);
            p.querySelector('.md-count').textContent = isOff(courses[i]) ? '' : T('rounds', { n: courses[i].rounds });
        });

        const row = el('md-row');
        row.innerHTML =
            `<div class="md-bar md-off">${icon('md-i-duo')}<span class="md-bar-name"></span><span class="md-soon"></span></div>` +
            `<div class="md-bar">${icon('md-i-cup')}<span class="md-bar-name"></span></div>` +
            `<div class="md-bar">${icon('md-i-gear')}<span class="md-bar-name"></span></div>`;
        bars = Array.from(row.children);
        bars[0].querySelector('.md-bar-name').textContent = T('multiplayer');
        bars[0].querySelector('.md-soon').textContent = T('coming_soon');
        bars[1].querySelector('.md-bar-name').textContent = T('rankings');
        bars[2].querySelector('.md-bar-name').textContent = T('options');
    }

    function renderCourseSel() {
        plates.forEach((p, i) => p.classList.toggle('md-sel', focus === 'plates' && i === sel));
        bars.forEach((b, i) => b.classList.toggle('md-sel', focus === 'row' && i === rowSel));
    }

    function courseHint() {
        setHint(focus === 'plates' ? 'lrd' : 'lru', 'hint_choose');
    }

    function readyCourse() {
        if (isOff(courses[sel])) sel = stepIn(courses, sel, 1, isOff);
        renderCourseSel();
        courseHint();
        phase = 'pick';
    }

    // Tela de cursos com a batida do título (abertura, volta de uma luta)
    async function chooseCourse(myRun) {
        clearScreen(screens.course);
        buildCourse();
        setHint('', null);
        stage.style.transitionDuration = '300ms';
        stage.style.opacity = '0';
        await wait(300);
        if (section.classList.contains('md-dark') || section.classList.contains('md-dim')) {
            section.classList.remove('md-dark', 'md-dim');   // o preto some e o mapa aparece (0.6 s, no CSS)
            await wait(600);
        }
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
                const next = stepIn(courses, sel, action === 'left' ? -1 : 1, isOff);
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
    function fighterLevel(f) {
        const lv = courses[sel] && courses[sel].level;
        return lv && typeof lv === 'object' ? lv[f.key] : lv;
    }

    function buildFighters() {
        el('md-fighter-tag').firstElementChild.textContent = T('fighter_title');
        const box = el('md-fighters');
        box.innerHTML = fighters.map((f) =>
            `<div class="md-plate md-fplate"><div class="md-portrait"><img src="images/${f.key}.png" alt=""></div>` +
            `<div class="md-name"></div><div class="md-count"></div></div>`).join('');
        fplates = Array.from(box.children);
        fplates.forEach((p, i) => {
            const f = fighters[i], lv = fighterLevel(f);
            p.querySelector('.md-name').textContent = f.name || T('fighter_' + f.key);
            p.querySelector('.md-count').textContent = lv ? T('level', { n: lv }) : '';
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
        setHint('lr', 'hint_choose');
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
        return [{ key: '', name: T('ranks_all') }].concat(courses.filter((c) => !isOff(c)).map((c) => ({ key: c.key, name: courseName(c) })));
    }

    // A aba Geral junta todos os cursos que contam (o Livre fica fora mesmo se o C++ mandar)
    function rankList() {
        const key = rtabs[rtab].key;
        const counts = (r) => courses.some((c) => c.key === r.course && !isOff(c));
        return ranks.filter((r) => (key ? r.course === key : counts(r))).sort((a, b) => b.points - a.points);
    }

    function span(cls, text) {
        const s = document.createElement('span');
        s.className = cls;
        s.textContent = text;
        return s;
    }

    function renderRanks() {
        const tabs = el('md-tabs');
        tabs.innerHTML = '';
        rtabs.forEach((t, i) => {
            const d = span('md-tab' + (i === rtab ? ' md-sel' : ''), t.name);
            tabs.appendChild(d);
        });

        const general = !rtabs[rtab].key;
        const list = rankList();
        const board = el('md-ranks-board');
        board.classList.toggle('md-general', general);
        board.innerHTML = '';
        if (!list.length) {
            board.appendChild(span('md-rk-empty', T('ranks_empty')));
            return list;
        }
        const head = document.createElement('div');
        head.className = 'md-rk md-rk-head';
        head.appendChild(span('md-rk-n', '#'));
        head.appendChild(span('md-rk-who', T('ranks_fighter')));
        if (general) head.appendChild(span('md-rk-course', T('ranks_course')));
        head.appendChild(span('md-rk-pts', T('points')));
        board.appendChild(head);
        list.slice(rtop, rtop + RANK_ROWS).forEach((r, k) => {
            const n = rtop + k + 1;
            const row = document.createElement('div');
            row.className = 'md-rk' + (n <= 3 ? ' md-rk-' + n : '');
            row.appendChild(span('md-rk-n', String(n)));
            row.appendChild(span('md-rk-who', r.name || T('fighter_' + r.fighter)));
            if (general) {
                const c = courses.filter((x) => x.key === r.course)[0];
                row.appendChild(span('md-rk-course', c ? courseName(c) : r.course));
            }
            row.appendChild(span('md-rk-pts', String(r.points)));
            board.appendChild(row);
        });
        return list;
    }

    function ranksHint(list) {
        setHint(list.length > RANK_ROWS ? 'lrud' : 'lr', 'hint_browse');
    }

    async function openRanks() {
        const myRun = ++run;
        phase = 'busy';
        setHint('', null);
        playSound('Select');
        clearScreen(screens.ranks);
        el('md-ranks-tag').firstElementChild.textContent = T('rankings');
        rtabs = rankTabs();
        rtab = 0;
        rtop = 0;
        const list = renderRanks();
        el('md-tabs').classList.remove('md-in');
        el('md-ranks-board').classList.remove('md-in');
        await cut('ranks', 250);
        if (myRun !== run) return;
        await slam(el('md-ranks-tag'), 6);
        el('md-tabs').classList.add('md-in');
        restart(el('md-ranks-board'), 'md-in');
        await wait(250);
        if (myRun !== run) return;
        ranksHint(list);
        phase = 'ranks';
    }

    function ranksInput(action) {
        if (action === 'left' || action === 'right' || action === 'tab_prev' || action === 'tab_next') {
            const dir = action === 'left' || action === 'tab_prev' ? -1 : 1;
            rtab = (rtab + dir + rtabs.length) % rtabs.length;
            rtop = 0;
            ranksHint(renderRanks());
            playSound('Next');
        } else if (action === 'up' || action === 'down') {
            const max = Math.max(0, rankList().length - RANK_ROWS);
            const next = Math.max(0, Math.min(max, rtop + (action === 'up' ? -1 : 1)));
            if (next === rtop) return;
            rtop = next;
            renderRanks();
            playSound('Next');
        } else if (action === 'cancel' || action === 'confirm') {
            playSound('Cancel');
            backToCourse();
        }
    }

    // ---------- Opções ----------
    function buildOptions() {
        el('md-options-tag').firstElementChild.textContent = T('options');
        const board = el('md-options-board');
        board.innerHTML =
            `<div class="md-opt"><span class="md-lbl"></span>` +
            `<span class="md-pickv">${icon('md-i-tri', 'md-l')}<span class="md-v"></span>${icon('md-i-tri')}</span></div>` +
            `<div class="md-opt md-opt-back"><span class="md-lbl"></span></div>`;
        optRows = Array.from(board.children);
        optionTexts();
    }

    function optionTexts() {
        optRows[0].querySelector('.md-lbl').textContent = T('language');
        optRows[0].querySelector('.md-v').textContent = (langs()[lang] && langs()[lang]._name) || lang;
        optRows[1].querySelector('.md-lbl').textContent = T('back');
        el('md-options-tag').firstElementChild.textContent = T('options');
    }

    function renderOptionSel() {
        optRows.forEach((r, i) => r.classList.toggle('md-sel', i === osel));
        setHint(osel === 0 ? 'udlr' : 'ud', osel === 0 ? 'hint_change' : 'hint_choose');
    }

    async function openOptions() {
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
        osel = 0;
        renderOptionSel();
        phase = 'options';
    }

    function optionsInput(action) {
        if (action === 'up' || action === 'down') {
            osel = (osel + 1) % optRows.length;
            renderOptionSel();
            playSound('Next');
        } else if ((action === 'left' || action === 'right') && osel === 0) {
            const codes = Object.keys(langs());
            if (codes.length < 2) return;
            const i = codes.indexOf(lang);
            useLang(codes[(i + (action === 'left' ? -1 : 1) + codes.length) % codes.length]);
            send('language', lang);
            optionTexts();
            el('md-options-tag').classList.add('md-still');
            fitLine(el('md-options-tag'));
            renderOptionSel();
            playSound('Next');
        } else if (action === 'cancel' || (action === 'confirm' && osel === 1)) {
            playSound('Cancel');
            backToCourse();
        }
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
        section.classList.remove('active', 'md-dark', 'md-dim');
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
            Object.assign(P, { course: a, fighter: b, rounds: courses[a].rounds, total: 0, hpMax: 300, hp: 300 });
            setTimeout(() => api.roundCard(1), 300);
        } else if (action === 'round_done') {
            // "luta" de mentira: perde HP e volta com a fórmula do original (RE: FUN_801D1184)
            setTimeout(() => {
                if (P.lose && a >= P.lose) return api.gameOver();
                P.hp = Math.max(1, P.hp - Math.round(rand(0.3, 0.7) * P.hpMax));
                const turns = 2 + Math.floor(rand(0, 6));
                const rows = {
                    round: Math.floor(a * 2 * P.hpMax / 100),
                    turns: Math.floor(Math.min(turns, 8) * P.hpMax / 100),
                    outcome: Math.floor(8 * P.hpMax / 100),
                };
                const points = 30 + a * 12;
                P.total += points;
                api.tally({ round: a, hp: P.hp, hpMax: P.hpMax, rows, points, total: P.total });
                P.hp = Math.min(P.hpMax, P.hp + rows.round + rows.turns + rows.outcome);
            }, 1200);
        } else if (action === 'tally_done') {
            if (a < P.rounds) api.roundCard(a + 1);
            else api.courseClear({ total: P.total });
        } else if (action === 'clear_done' || action === 'gameover_done') {
            // Só curso completo entra no ranking; game over não registra nada
            if (action === 'clear_done') ranks.push({ course: courses[P.course].key, fighter: fighters[P.fighter].key, points: P.total });
            api.menu();
        }
    }

    const api = {
        open(payload) {
            payload = payload || {};
            courses = (payload.courses || PREVIEW_COURSES).map((c) => Object.assign({}, c));
            fighters = (payload.fighters || DEFAULT_FIGHTERS).map((f) => Object.assign({}, f));
            useLang(payload.lang || storedLang() || lang);
            if (payload.ranks) api.setRanks(payload.ranks);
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
                    el('md-welcome').firstElementChild.textContent = T('welcome');
                    section.classList.add('md-dark');
                    await cut('intro', 300);
                    await wait(400);
                    if (myRun !== run) return;
                    playSound('VO_MD_Welcome');
                    await slam(el('md-welcome'), 8);
                    await wait(VO_MS.welcome - 190 + 300);
                    if (myRun !== run) return;
                }
                await chooseCourse(myRun);
            })();
        },

        setRanks(list) {
            ranks = (list || []).map((r) => Object.assign({}, r));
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
            el('md-round-word').firstElementChild.textContent = T('round');
            el('md-round-num').firstElementChild.textContent = String(n);
            el('md-fight').firstElementChild.textContent = T('fight');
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
            el('md-tally-tag').firstElementChild.textContent = T('round_clear', { n: d.round });
            const rows = d.rows || {};
            const lines = [['row_round', rows.round || 0], ['row_turns', rows.turns || 0], ['row_outcome', rows.outcome || 0]];
            const board = el('md-tally-board');
            board.classList.remove('md-in');
            board.innerHTML = lines.map(() => line('')).join('') +
                `<div class="md-hp"><span class="md-lbl"></span><div class="md-hpbar"><div class="md-hpfill"></div></div><span class="md-hpv"></span></div>` +
                `<div class="md-sep"></div>` + line('md-pts') + line('md-tot');
            const ls = board.querySelectorAll('.md-tl');
            lines.forEach((l, i) => {
                ls[i].querySelector('.md-lbl').textContent = T(l[0]);
                ls[i].querySelector('.md-val').textContent = '+0';
            });
            ls[3].querySelector('.md-lbl').textContent = T('points');
            ls[4].querySelector('.md-lbl').textContent = T('total');
            const points = d.points || 0, total = d.total || 0;
            ls[3].querySelector('.md-val').textContent = '+0';
            ls[4].querySelector('.md-val').textContent = String(total - points);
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
            if (!await count(ls[3].querySelector('.md-val'), 0, points, 600, (k) => '+' + k, null, myRun)) return;
            if (!await count(ls[4].querySelector('.md-val'), total - points, total, 600, String, null, myRun)) return;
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
            el('md-score-tag').firstElementChild.textContent = T('course_clear');
            const board = el('md-score-board');
            board.classList.remove('md-in');
            board.innerHTML = line('md-final');
            board.querySelector('.md-lbl').textContent = T('final_score');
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
            await fadeOut(300);
            if (myRun !== run) return;
            send('clear_done');
        },

        // Derrota: GAME OVER na parede escurecida, depois o C++ chama menu()
        async gameOver() {
            if (!ensureOpen()) return;
            const myRun = ++run;
            phase = 'tally';
            fast = false;
            setHint('', null);
            clearScreen(screens.over);
            el('md-over-tag').firstElementChild.textContent = T('game_over');
            section.classList.add('md-dim');
            await cut('over', 300);
            await wait(300);
            if (myRun !== run) return;
            playSound('VO_MD_GameOver');
            await slam(el('md-over-tag'), 12);
            await hold(VO_MS.gameover + 900);
            if (myRun !== run) return;
            await fadeOut(300);
            if (myRun !== run) return;
            send('gameover_done');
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
            else if (phase === 'tally' && action === 'confirm') fast = true;
        },

        // Teste no navegador (ponte offline): abre com os cursos de exemplo e faz o papel do C++
        preview(opts) {
            previewMode = Object.assign({ lose: 0 }, opts);
            api.open({ ranks: PREVIEW_RANKS });
        },

        forceCloseIfVisible() {
            if (section.classList.contains('active') && UIState.get() !== 'muscledome_open') api.reset();
        },

        // Limpa estado herdado (resetUIShell entre sessões PIE)
        reset() {
            run++;
            phase = 'closed';
            previewMode = false;
            section.classList.remove('active', 'md-dark', 'md-dim');
            show(null);
            setHint('', null);
            Object.keys(screens).forEach((k) => clearScreen(screens[k]));
            stage.style.opacity = '0';
        }
    };

    // --- Teclado local (mesmas ações semânticas do controle, que o C++ traduz; Escape chega pelo 99_boot.js) ---
    const KEYS = {
        ArrowUp: 'up', w: 'up', W: 'up', ArrowDown: 'down', s: 'down', S: 'down',
        ArrowLeft: 'left', a: 'left', A: 'left', ArrowRight: 'right', d: 'right', D: 'right',
        Enter: 'confirm', ' ': 'confirm', Backspace: 'cancel',
        q: 'tab_prev', Q: 'tab_prev', e: 'tab_next', E: 'tab_next',
    };
    window.addEventListener('keydown', (event) => {
        if (UIState.get() !== 'muscledome_open' || !KEYS[event.key]) return;
        handleUIInput(KEYS[event.key]);
        event.preventDefault();
    });

    return api;
})();
