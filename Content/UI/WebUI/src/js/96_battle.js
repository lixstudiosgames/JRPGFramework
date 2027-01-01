// 96_battle.js — MENU DE COMANDOS DA LUTA (v2)
//
// Só DESENHA e REPASSA. Quem decide cada passo do fluxo é o C++ (FJRPGBattleMenu, Battle/JRPGBattleMenu.h): a cada aperto o
// C++ manda a view inteira e esta tela a redesenha. Nada de regra aqui (regra 39); a prévia das Arts na barra é só desenho
// (95_battle_arts.js). Os apertos (teclado, gamepad, mouse) saem por UMA função da ponte: bridge.onbattleinput(action, a, b).
//
// C++ -> JS
//   JRPGBattle.open()         abre a seção (estado 'battle_open')
//   JRPGBattle.render(view)   desenha a view; view = {
//       screen: 'start'|'escape'|'tactics'|'command'|'attack'|'target'|'final',
//       round, sfx,                           (sfx: o som a tocar com esta tela, '' = nenhum)
//       crumbs: ['Begin','Vahn','Attack'],    (as migalhas, canto de cima à esquerda)
//       party: [{name,lv,hp,maxhp,mp,maxmp,ap,maxap,alive}], focus: índice do herói comandado ou -1,
//       dpad: {left,up,right,down},           (cada um {label,enabled,cost} ou null; cost < 0 = sem custo)
//       refusal: '',                          (o motivo de uma recusa do núcleo ou do menu)
//       art: {chips:[{label,cost}], gauge, left, slots, slotsLeft} | null,    (a janela de entrada)
//       targets: {list:[{name}], cursor} | null,
//       tactics: {rows:[{name,pick}], options:[...], row, confirmRow, confirm} | null,
//       summary: [{who,what,target}],         (a tela Final)
//       artlist: [{name,kind,ap,cost,known,dirs}] | null,   (só na tela Attack, já na ordem; known:false = fora da lista do herói, mas
//                                              sai se digitada: ??? na barra, ou o nome se for uma Super)
//       autobattle: {on, pending} }
//   JRPGBattle.close()        esconde a seção (o C++ já devolveu o input ao jogo)
// JS -> C++
//   bridge.onbattleinput('up'|'down'|'left'|'right'|'confirm'|'cancel')
//   bridge.onbattleinput('pick', a, b)   (um clique por posição: alvo = a; tactics: a = linha, b = opção)

window.JRPGBattle = (function () {
    const K = BattleKit, el = K.el, esc = K.esc;

    let isOpen = false;
    let view = null;

    // Estado só de tela
    const PER_PAGE = 5;
    let listOpen = true, listPage = 0;
    /** A barra: os blocos na tela [{label, cost, dir, x, el, landed}] e de quem são ('' = a barra não está de pé). */
    let chain = [], chainOf = '';
    /** As Arts de cada herói (a view só as traz na tela Attack), a sequência que cada um digitou e o grupo da última view. */
    let arts = {}, typed = {}, party = [];
    let refuseTimer = null;

    // ------------------------------------------------------------------ medidas
    const TIP = 34;                                            // a ponta do bloco
    const BAR = { x: 64, y: 904 };                             // o canto do miolo da barra, no palco
    const OFF = { left: [-222, 0], right: [222, 0], up: [0, -104], down: [0, 104] };
    const ROT = { left: 270, up: 0, right: 90, down: 180 };
    const isSide = () => !!view && ['command', 'attack', 'target'].includes(view.screen);
    const padAt = () => isSide() ? [1385, 355] : [960, 350];
    const focus = () => view && view.focus >= 0 ? view.party[view.focus] : null;
    const used = list => list.reduce((n, c) => n + c.cost, 0);
    const FULL = 288;                                          // o maior gauge (o teto do Spirit): a barra vai até o fim da tela
    /** gauge 0 = sem limite */
    const gauge = () => view.art && view.art.gauge > 0 ? view.art.gauge : Math.max(FULL, used(chain));
    /** Os blocos têm sempre o mesmo tamanho e é a barra que cresce. */
    const px = () => Math.min(6.05, 1743 / gauge());

    // Os sons do disco ficam no projeto do jogo. O tom sobe um degrau por Art na sequência (um asset por degrau)
    const SND = '/Game/Legaia/Battle/Party/Sounds/';
    const sound = name => playSound(`${SND}${name}.${name}`);
    const artSound = (kind, n) => sound(`UI_Art_${kind}_${Math.min(n, 4)}`);

    // ------------------------------------------------------------------ faíscas e festa
    function sparks(x, y, n, color, reach, spread) {
        for (let i = 0; i < n; i++) {
            const s = document.createElement('div'), ang = -165 + 150 * (i + Math.random()) / n, d = reach * (.6 + Math.random());
            s.className = 'spark';
            s.style.background = `linear-gradient(90deg, #fffbe8, ${color})`;
            el('bt-fx').append(s);
            const ox = x + spread * (i + .5) / n, at = r => `translate(${ox + Math.cos(ang * Math.PI / 180) * r}px, ${y + Math.sin(ang * Math.PI / 180) * r}px) rotate(${ang + 180}deg)`;
            s.animate([{ transform: at(20) + ' scale(1.3)', opacity: 1 }, { transform: at(d) + ' scale(.2)', opacity: 0 }],
                { duration: 320 + Math.random() * 200, easing: 'cubic-bezier(.1, .7, .4, 1)' }).onfinish = () => s.remove();
        }
    }

    // Quanto cada tipo comemora: faíscas, tremor da barra e clarão na tela
    const FX = {
        Regular: { n: 14, shake: 0, screen: 0, color: '#7df3ff' },
        Hyper:   { n: 26, shake: 10, screen: .16, color: '#ff8a3c' },
        Super:   { n: 36, shake: 16, screen: .28, color: '#ff6ccf' },
        Miracle: { n: 60, shake: 24, screen: .6, color: '#ffe27a' }
    };
    function celebrate(a, count) {
        const f = FX[a.art.kind], first = chain[a.first], last = chain[a.last], w = last.x + last.cost * px() - first.x;
        artSound(a.art.kind, count);
        el('bt-mult').animate([{ transform: 'scale(2.1)' }, { transform: 'none' }], { duration: 260, easing: 'cubic-bezier(.2, 1.4, .4, 1)' });
        for (let i = a.first; i <= a.last; i++)                // a onda corre pelos blocos da Art
            chain[i].el.animate([{ transform: 'none' }, { transform: 'translateY(-14px) scale(1.06)' }, { transform: 'none' }], { duration: 260, delay: (i - a.first) * 38, easing: 'ease-out' });
        const sweep = el('bt-sweep');
        sweep.style.left = first.x + 'px';
        sweep.style.width = w + 'px';
        sweep.animate([{ backgroundPosition: `${-w}px 0`, opacity: 1 }, { backgroundPosition: `${w}px 0`, opacity: 1 }], { duration: 460, easing: 'ease-out' });
        sparks(BAR.x + first.x, BAR.y + 20, f.n, f.color, 110 + f.n * 4, w);
        if (f.shake) el('bt-bar').animate([1, -.7, .5, -.3, 0].map(k => ({ transform: `translate(${k * f.shake}px, ${-k * f.shake / 2}px)` })), { duration: 340 });
        if (f.screen) {
            el('bt-burst').style.background = f.color;
            el('bt-burst').animate([{ opacity: f.screen }, { opacity: 0 }], { duration: 420, easing: 'ease-out' });
        }
    }

    // ------------------------------------------------------------------ a barra de ação
    function linkEl(c) {
        const n = document.createElement('div');
        n.className = 'link';
        n.style.setProperty('--w', c.cost * px() + TIP - 4 + 'px');
        n.style.setProperty('--o', -c.x * .7 + 'px');
        n.innerHTML = `<u></u><span>${esc(c.label)}</span>`;
        return n;
    }

    function place(chip, x) {
        // A view não diz a direção de cada bloco: é a do botão com o mesmo nome no d-pad desta tela
        const dir = Object.keys(OFF).find(d => view.dpad[d] && view.dpad[d].label === chip.label) || 'up';
        const c = { label: chip.label, cost: chip.cost, dir, x };
        c.el = linkEl(c);
        c.el.style.left = x + 'px';
        el('bt-chain').append(c.el);
        chain.push(c);
        return c;
    }

    /** O bloco sai do botão, sobe um pouco e crava na barra, com três rastros. */
    function fly(c) {
        c.el.style.opacity = 0;
        const w = c.cost * px() + TIP - 4, [padX, padY] = padAt();
        const from = [padX + OFF[c.dir][0] - w / 2, padY + OFF[c.dir][1] - 38], to = [BAR.x + c.x, BAR.y];
        const m = [(from[0] * 1.1 + to[0] * .9) / 2, Math.min(from[1], to[1]) - 70], frames = [];
        for (let i = 0; i <= 14; i++) {
            const t = i / 14, k = 1 - t;
            const x = k * k * from[0] + 2 * k * t * m[0] + t * t * to[0], y = k * k * from[1] + 2 * k * t * m[1] + t * t * to[1];
            frames.push({ transform: `translate(${x}px, ${y}px) rotate(${-13 * Math.sin(Math.PI * t)}deg) scale(${1 + .16 * Math.sin(Math.PI * t)})` });
        }
        for (let g = 3; g >= 0; g--) {
            const ghost = linkEl(c);
            ghost.style.opacity = g ? .34 - g * .08 : 1;
            el('bt-fx').append(ghost);
            ghost.animate(frames, { duration: 300, easing: 'cubic-bezier(.5, 0, .9, .6)', fill: 'both', delay: g * 26 }).onfinish = () => {
                ghost.remove();
                if (!g && chain.includes(c)) land(c);
            };
        }
    }

    function land(c) {
        c.landed = true;
        c.el.style.opacity = 1;
        c.el.animate([{ transform: 'scale(1.1, 1.28)' }, { transform: 'scale(1, .94)' }, { transform: 'none' }], { duration: 200, easing: 'ease-out' });
        el('bt-bar').animate([{ transform: 'translate(-9px, 4px)' }, { transform: 'translate(3px, -1px)' }, { transform: 'none' }], { duration: 190 });
        el('bt-flash').animate([{ opacity: .6 }, { opacity: 0 }], { duration: 240 });
        sound('UI_Bloco');
        sparks(BAR.x + c.x + 10, BAR.y + 36, 9, '#ffc860', 130, 0);
        const at = chain.indexOf(c), out = drawArts(), hit = out.filter(a => a.last === at);
        if (hit.length) celebrate(hit.sort((a, b) => FX[b.art.kind].n - FX[a.art.kind].n)[0], out.length);
        repaint();
    }

    function dropLast() {
        const n = chain.pop().el;
        n.className = 'link';
        n.style.opacity = 1;
        n.animate([{ transform: 'none', opacity: 1 }, { transform: 'translate(40px, 60px) rotate(9deg)', opacity: 0 }], { duration: 220, easing: 'ease-in', fill: 'forwards' })
            .onfinish = () => n.remove();
    }

    function clearChain() {
        chain = [];
        chainOf = '';
        ['bt-chain', 'bt-mult', 'bt-fx'].forEach(id => { el(id).innerHTML = ''; });
        K.set(el('bt-tags'), '');
        el('bt-tags').style.height = 0;
        el('bt-party').style.setProperty('--lift', '0px');
    }

    /** Leva a barra até os blocos da view: um a mais voa, um a menos cai, qualquer outra diferença redesenha parado. */
    function syncChain() {
        const h = focus();
        if (view.screen !== 'attack' || !view.art || !h) { clearChain(); return; }
        const chips = view.art.chips || [], same = n => chain.slice(0, n).every((c, i) => c.label === chips[i].label && c.cost === chips[i].cost);
        el('bt-action').style.setProperty('--g', gauge() * px() + 'px');
        if (chainOf === h.name && chips.length === chain.length + 1 && same(chain.length)) {
            fly(place(chips[chips.length - 1], used(chain) * px()));
        } else if (chainOf === h.name && chips.length === chain.length - 1 && same(chips.length)) {
            dropLast();
        } else if (chainOf !== h.name || chips.length !== chain.length || !same(chain.length)) {
            const replaced = chainOf === h.name && chain.length > 0 && chips.length === 1;   // o primeiro botão tira a sequência repetida
            clearChain();
            chainOf = h.name;
            if (replaced) fly(place(chips[0], 0));
            else chips.forEach(c => { place(c, used(chain) * px()).landed = true; });
        }
        typed[h.name] = chain.map(c => c.dir);
        const limited = view.art.gauge > 0;
        K.set(el('bt-gauge'), limited ? `<b>${view.art.left}</b> <s>/ ${view.art.gauge}</s>` : '<s>No limit</s>');
        drawArts();
    }

    const preview = dirs => { const h = focus(); return BattleArts.build(arts[h.name] || [], dirs, h.ap, h.maxap); };

    /** Pinta os blocos já na barra e escreve os nomes em cima. Devolve as Arts que saem. */
    function drawArts() {
        const list = chain.filter(c => c.landed), out = preview(list.map(c => c.dir)), rank = ['Regular', 'Hyper', 'Super', 'Miracle'];
        el('bt-mult').textContent = out.entries.length ? 'x' + out.entries.length : '';
        let under = 0;                                         // linhas de nomes que chegam embaixo do card
        chain.forEach(c => { c.el.className = 'link'; });
        [...out.entries].sort((a, b) => rank.indexOf(a.art.kind) - rank.indexOf(b.art.kind)).forEach(e => {
            for (let i = e.first; i <= e.last; i++) list[i].el.className = 'link k-' + e.art.kind;
        });
        const all = [...out.entries, ...out.poor.map(p => Object.assign({}, p, { poor: true }))].sort((a, b) => a.first - b.first || b.last - a.last), rows = [];
        const fresh = K.set(el('bt-tags'), all.map(e => {
            let r = 0;                                         // Arts que dividem um bloco ficam em linhas diferentes
            while (rows[r] !== undefined && rows[r] >= e.first) r++;
            rows[r] = e.last;
            const x = list[e.first].x, w = list[e.last].x + list[e.last].cost * px() - x;
            if (BAR.x + x + w > 1340) under = Math.max(under, r);
            const named = e.art.known || e.art.kind === 'Super';   // a Super sai sem entrar na lista: ??? ficaria para sempre
            const note = e.poor ? 'not enough AP' : named ? apText(e.art.ap) : '';
            return `<div class="tag ${e.poor ? 'k-poor' : 'k-' + e.art.kind}" data-last="${e.last}" style="left:${x + 14}px;width:${w - 6}px;bottom:${r * 42}px"><b>${named ? esc(e.art.label) : '???'}</b><i>${note}</i></div>`;
        }).join(''));
        if (!fresh) return out.entries;
        el('bt-tags').style.height = rows.length * 42 + 'px';
        el('bt-party').style.setProperty('--lift', under * 42 + 'px');
        el('bt-tags').querySelectorAll(`[data-last="${list.length - 1}"]`).forEach(t =>   // só o nome que acabou de sair entra batendo
            t.animate([{ transform: 'translateY(-26px) scale(1.35)', opacity: 0 }, { transform: 'none', opacity: 1 }], { duration: 200, easing: 'cubic-bezier(.2, 1.4, .4, 1)' }));
        return out.entries;
    }

    // ------------------------------------------------------------------ o resto da tela
    const apText = ap => `${ap > 0 ? '+' : ''}${ap} AP`;
    const arrows = (dirs, done) => dirs.map((d, i) => `<span class="link${i < done ? ' done' : ''}" style="--o:${-i * 37}px"><svg viewBox="0 0 20 20">` +
        `<path d="M10 0 19 10h-5v10H6V10H1z" transform="rotate(${ROT[d] || 0} 10 10)"/></svg></span>`).join('');

    /** As Arts da view no formato do 95_battle_arts.js. O DT_Arts distingue as linhas com "(Hyper)"; na tela não. */
    function readArts(list) {
        return list.map(a => ({
            name: a.name, label: a.name.replace(/\s*\(.*$/, ''), kind: a.kind.charAt(0).toUpperCase() + a.kind.slice(1),
            cmd: a.dirs || [], ap: a.cost ? -a.ap : a.ap, known: a.known !== false
        }));
    }

    function drawCrumbs() {
        const list = view.screen === 'final' ? ['Ready'] : view.crumbs || [];
        K.set(el('bt-crumbs'), (list.length > 1 && list[0] === 'Begin' ? list.slice(1) : list).map(c => `<span>${esc(c)}</span>`).join(''));
        el('bt-title').textContent = view.screen === 'escape' ? 'Run away from this battle?' : '';
        const a = view.autobattle || {};
        // Na contagem do auto a rodada sai sozinha; o Cancel (ou este botão) volta ao manual
        K.set(el('bt-auto'), a.pending ? 'Auto-battle starting<span data-act="cancel"><kbd>Esc</kbd>Cancel</span>' : a.on && view.screen === 'start' ? 'Auto-battle on' : '');
    }

    function drawPad() {
        const p = view.dpad || {}, dirs = Object.keys(OFF).filter(d => p[d]);
        // O apagado entra depois: reescrever os botões a cada bloco recomeçaria a entrada deles
        K.set(el('bt-pad'), (dirs.length ? `<img class="cross" src="${K.IMG}pad.png">` : '') + dirs.map(d =>
            `<div class="blade ${d}" data-act="${d}">${esc(p[d].label)}${p[d].cost >= 0 ? `<span class="cost">${p[d].cost}</span>` : ''}</div>`).join(''));
        el('bt-pad').querySelectorAll('.blade').forEach(n => n.classList.toggle('off', !p[n.dataset.act].enabled));
    }

    /** Na tela final, o que cada um vai fazer, em cima do card. */
    function planOf(s) {
        const dirs = /^Attack/.test(s.what) && typed[s.who];
        return `<div class="plan"><b>${esc(s.what)}</b>${s.target ? `<i>${esc(s.target)}</i>` : ''}${dirs ? `<p>${arrows(dirs, 0)}</p>` : ''}</div>`;
    }

    function drawParty() {
        const h = focus(), list = isSide() && h ? [h] : party;
        K.set(el('bt-party'), list.map((p, i) => {
            const s = view.screen === 'final' && (view.summary || []).find(r => r.who === p.name);
            return K.heroPlate(p, { x: isSide() ? K.cornerX() : K.rowX(i, list.length), delay: i * .06, guard: s && s.what === 'Spirit', above: s ? planOf(s) : '' });
        }).join(''));
        if (h && isSide()) drawAP(h);
    }

    /** O AP do card, com a prévia do que a sequência digitada vai dar ou gastar. */
    function drawAP(h) {
        const n = el('bt-party').querySelector('.stat.ap');
        if (!n) return;
        const typing = view.screen === 'attack' || view.screen === 'target', end = typing ? preview(typed[h.name] || []).end : h.ap, d = end - h.ap;
        n.className = `stat ap${h.ap >= h.maxap ? ' full' : ''}${d > 0 ? ' gain' : d < 0 ? ' spend' : ''}`;
        n.style.setProperty('--v', K.ratio(Math.min(h.ap, end), h.maxap));
        n.style.setProperty('--d', K.ratio(Math.abs(d), h.maxap));
        n.querySelector('em').textContent = d ? (d > 0 ? '+' : '') + d : '';
    }

    function drawTargets() {
        const t = view.targets;
        K.set(el('bt-targets'), t ? (t.list || []).map((e, i) => `<div class="pick${i === t.cursor ? ' sel' : ''}" data-pick="${i},0">${esc(e.name)}</div>`).join('') : '');
    }

    function drawTactics() {
        const t = view.tactics;
        K.set(el('bt-rows'), !t ? '' : (t.rows || []).map((r, i) => `<div class="row${i === t.row ? ' cur' : ''}"><span class="name">${esc(r.name)}</span>` +
            (t.options || []).map((o, k) => `<div class="blade ${['', 'up', 'right'][k] || ''}${k === r.pick ? ' sel' : ''}" data-pick="${i},${k}">${esc(o)}</div>`).join('') + '</div>').join('') +
            `<div class="row${t.row === t.confirmRow ? ' cur' : ''}"><div class="blade${t.row === t.confirmRow ? ' sel' : ''}" data-pick="${t.confirmRow},0">${esc(t.confirm || 'Confirm')}</div></div>`);
    }

    /** A folha da esquerda: as Arts que ainda dá para completar. Devolve quantas páginas. */
    function drawList() {
        const h = focus(), on = !!view && view.screen === 'attack' && !!view.artlist && !!h && listOpen, box = el('bt-list');
        box.classList.toggle('on', on);
        if (!on) return 1;
        const costOf = d => view.dpad[d] ? Math.max(0, view.dpad[d].cost) : 0;
        const left = view.art.gauge > 0 ? view.art.left : Infinity;
        const list = BattleArts.reachable(arts[h.name], chain.map(c => c.dir), left, view.art.slotsLeft, costOf);
        const pages = Math.max(1, Math.ceil(list.length / PER_PAGE));
        listPage = Math.max(0, Math.min(listPage, pages - 1));
        box.style.height = 70 + Math.max(1, Math.min(PER_PAGE, list.length)) * 104 + (pages > 1 ? 50 : 0) + 'px';   // a altura não muda ao virar a página
        K.set(box, list.slice(listPage * PER_PAGE, (listPage + 1) * PER_PAGE).map(({ art, done }) =>
            `<div class="art k-${art.kind}${art.ap < -h.ap ? ' short' : ''}"><div><em>${esc(art.label)}</em><b>${apText(art.ap)}</b></div><p>${arrows(art.cmd, done)}</p></div>`).join('') +
            (list.length ? '' : `<div class="none">${arts[h.name].some(a => a.known) ? 'No art fits from here.' : 'No arts learned yet.'}</div>`) +
            (pages > 1 ? `<div class="foot"><kbd>Q</kbd><kbd>R</kbd>Page ${listPage + 1} / ${pages}</div>` : ''));
        return pages;
    }

    function drawHints() {
        const s = view.screen, hint = (k, t) => `<span><kbd>${k}</kbd>${t}</span>`;
        K.set(el('bt-hints'), (s === 'start' ? hint('◀▲▶', 'Choose') : hint('◀▲▶▼', 'Choose')) +
            (['attack', 'target', 'tactics'].includes(s) ? hint('Enter', 'Confirm') : '') +
            (s === 'start' ? '' : hint('Esc', s === 'attack' && chain.length ? 'Undo' : 'Back')) + (s === 'attack' ? hint('E', 'Arts list') : ''));
    }

    function drawRefusal() {
        const box = el('bt-refusal');
        clearTimeout(refuseTimer);
        if (view.refusal) box.textContent = view.refusal;
        box.classList.toggle('on', !!view.refusal);
        if (view.refusal) refuseTimer = setTimeout(() => { box.classList.remove('on'); repaint(); }, 1800);
    }

    function repaint() {
        if (typeof kickUIRepaint === 'function') kickUIRepaint();
    }

    function draw() {
        const stage = el('bt-stage'), h = focus();
        party = view.party || [];
        if (view.artlist && h) arts[h.name] = readArts(view.artlist);
        if (view.screen === 'start') typed = {};
        stage.dataset.screen = view.screen || 'start';
        stage.toggleAttribute('data-side', isSide());
        syncChain();
        drawCrumbs(); drawPad(); drawTargets(); drawTactics(); drawParty(); drawList(); drawHints(); drawRefusal();
    }

    // ------------------------------------------------------------------ entrada
    function toggleArtList() {
        if (!view || !view.artlist) return;
        listOpen = !listOpen;
        listPage = 0;
        playSound(listOpen ? 'Open' : 'Close');
        drawList();
        repaint();
    }

    function pageArtList(delta) {
        if (!listOpen || !view || !view.artlist) return;
        const before = listPage, pages = drawList();
        listPage = Math.max(0, Math.min(pages - 1, before + delta));   // sem dar a volta
        if (listPage === before) return;
        playSound('Next');
        drawList();
        repaint();
    }

    /** O aperto acende uma cópia do botão: a tela já pode trocar, nada segura o próximo comando. */
    function press(dir) {
        const b = view && view.dpad && view.dpad[dir];
        if (b && b.enabled) {
            const [x, y] = padAt(), [ox, oy] = OFF[dir], hot = document.createElement('div');
            hot.className = 'hot';
            hot.textContent = b.label;
            el('bt-pad').parentNode.append(hot);
            const at = k => `translate(${x + ox * k - 190}px, ${y + oy * k - 58}px)`;
            hot.animate([{ transform: at(.9) + ' scale(.96)', opacity: 1 }, { transform: at(1), opacity: 1, offset: .5 }, { transform: at(1), opacity: 0 }], { duration: 230 }).onfinish = () => hot.remove();
        }
        listPage = 0;
        K.send(dir);
    }

    function hideSection() {
        const sec = el('screen-battle');
        if (sec) sec.classList.remove('active');
    }

    const api = {
        /** opts.hidden: só o estado e o input, sem a seção do menu (a tela de resultados da vitória, que é do JRPGBattleHUD). */
        open(opts) {
            if (!UIState.canOpen('battle')) {
                log(`JRPGBattle.open ignorado: estado atual '${UIState.get()}' não permite.`);
                return;
            }
            if (typeof updateUIScaleFactor === 'function') updateUIScaleFactor();
            K.preload();
            isOpen = true;
            view = null;
            const sec = el('screen-battle');
            if (sec && !(opts && opts.hidden)) sec.classList.add('active');
            UIState.set('battle_open');
            repaint();
        },

        render(v) {
            if (!isOpen || !v) return;
            view = v;
            draw();
            if (v.sfx) playSound(v.sfx);
            repaint();
        },

        close() {
            if (!isOpen) return;
            isOpen = false;
            view = null;
            clearChain();
            hideSection();
            // O C++ fechou por conta própria (a rodada toca): nada de bridge.closemenu aqui, o input já voltou ao jogo
            if (UIState.get() === 'battle_open') UIState.set('hud_only');
            repaint();
        },

        forceCloseIfVisible() {
            hideSection();
            isOpen = false;
            view = null;
        },

        /** Para o HUD: o level do herói na última view, e a cor de uma Art pelo nome dela na tela ('' = não conhecida). */
        levelOf(name) {
            const h = party.find(p => p.name === name);
            return h ? h.lv : undefined;
        },
        colorOf(name) {
            const a = [].concat(...Object.values(arts)).find(x => x.label === name);
            return a ? FX[a.kind].color : '';
        },

        /** teclado e gamepad chegam aqui (handleUIInput); o mouse, pelo clique no palco. */
        handleInput(action) {
            // A tela de resultados da vitória está de pé: o confirmar / cancelar é o "pular" dela
            if (window.JRPGBattleHUD && JRPGBattleHUD.resultsActive && JRPGBattleHUD.resultsActive()) {
                JRPGBattleHUD.resultsInput(action);
                return;
            }
            if (!isOpen) return;
            switch (action) {
                case 'up': case 'down': case 'left': case 'right': press(action); break;
                case 'confirm': case 'cancel': K.send(action); break;
                // A lista de consulta das Arts é só tela: abrir, fechar e paginar não falam com o C++
                case 'list':     toggleArtList(); break;
                case 'tab_prev': pageArtList(-1); break;
                case 'tab_next': pageArtList(1);  break;
                default: break;
            }
        },

        reset() {
            hideSection();
            isOpen = false;
            view = null;
            listOpen = true;
            listPage = 0;
            arts = {}; typed = {}; party = [];
            clearTimeout(refuseTimer);
            clearChain();
            ['bt-crumbs', 'bt-auto', 'bt-pad', 'bt-targets', 'bt-rows', 'bt-party', 'bt-list', 'bt-gauge', 'bt-hints'].forEach(id => K.set(el(id), ''));
            el('bt-refusal').classList.remove('on');
        },

        /**
         * Só para ver a tela no Chrome (a ponte fica offline): JRPGBattle.preview('start' | 'command' | 'attack' | 'target' |
         * 'final' | 'tactics' | 'escape', { mais campos da view }). Os dados são de mentira; os apertos só vão para o log.
         */
        preview(screen, more) {
            const heroes = [
                { name: 'Vahn', lv: 6, hp: 347, maxhp: 397, mp: 60, maxmp: 60, ap: 55, maxap: 100, alive: true },
                { name: 'Noa', lv: 7, hp: 108, maxhp: 384, mp: 47, maxmp: 47, ap: 40, maxap: 100, alive: true },
                { name: 'Gala', lv: 6, hp: 358, maxhp: 445, mp: 80, maxmp: 80, ap: 100, maxap: 100, alive: true }
            ];
            const pad = (l, u, r, d) => ({ left: l, up: u, right: r, down: d });
            const b = (label, enabled, cost) => ({ label, enabled, cost: cost === undefined ? -1 : cost });
            const base = {
                round: 1, sfx: '', crumbs: [], party: heroes, focus: -1, refusal: '', art: null, targets: null, tactics: null,
                summary: [], autobattle: { on: false, pending: false }, artlist: null, dpad: pad(null, null, null, null)
            };
            const sampleArts = [
                { name: "Vahn's Craze", kind: 'miracle', ap: 99, cost: true, dirs: ['right', 'down', 'left', 'up', 'left', 'down', 'right', 'up', 'left'] },
                { name: 'Tornado Flame (Hyper)', kind: 'hyper', ap: 30, cost: true, dirs: ['right', 'right', 'left'] },
                { name: 'Tri-Somersault', kind: 'super', ap: 60, cost: true, dirs: ['up', 'down', 'up', 'up', 'up', 'down', 'up'] },
                { name: 'Cross-Kick', kind: 'regular', ap: 12, cost: false, dirs: ['down', 'down', 'down', 'up'] },
                { name: 'Cyclone', kind: 'regular', ap: 12, cost: false, dirs: ['down', 'up', 'up', 'up'], known: false },
                { name: 'Hyper Elbow', kind: 'regular', ap: 9, cost: false, dirs: ['left', 'right', 'left'] },
                { name: 'Power Punch', kind: 'regular', ap: 9, cost: false, dirs: ['left', 'left', 'down'] },
                { name: 'Slash Kick', kind: 'regular', ap: 9, cost: false, dirs: ['up', 'down', 'left'] },
                { name: 'Somersault', kind: 'regular', ap: 9, cost: false, dirs: ['up', 'down', 'up'] }
            ];
            const screens = {
                start: { screen: 'start', dpad: pad(b('Begin', true), b('Tactics', true), b('Escape', true), null) },
                escape: { screen: 'escape', crumbs: ['Escape'], dpad: pad(b('Confirm', true), null, b('Cancel', true), null) },
                command: {
                    screen: 'command', crumbs: ['Begin', 'Vahn'], focus: 0,
                    dpad: pad(b('Attack', true), b('Item', false), b('Meta', false), b('Spirit', true))
                },
                attack: {
                    screen: 'attack', crumbs: ['Begin', 'Vahn', 'Attack'], focus: 0, artlist: sampleArts,
                    dpad: pad(b('Arms', true, 30), b('High', true, 30), b('Ra-Seru', true, 30), b('Low', true, 30)),
                    art: { chips: [], gauge: 200, left: 200, slots: 6, slotsLeft: 6 }
                },
                target: {
                    screen: 'target', crumbs: ['Begin', 'Vahn', 'Attack', 'Target'], focus: 0,
                    art: { chips: [{ label: 'Arms', cost: 30 }], gauge: 160, left: 130, slots: 5, slotsLeft: 4 },
                    targets: { list: [{ name: 'Killer Bee A' }, { name: 'Killer Bee B' }, { name: 'Queen Bee' }], cursor: 1 }
                },
                tactics: {
                    screen: 'tactics', crumbs: ['Tactics'],
                    tactics: {
                        rows: [{ name: 'Vahn', pick: 0 }, { name: 'Noa', pick: 1 }, { name: 'Gala', pick: 2 }],
                        options: ['Aggressive', 'Standard', 'Defensive'], row: 1, confirmRow: 3, confirm: 'Confirm'
                    }
                },
                final: {
                    screen: 'final', crumbs: ['Begin'], dpad: pad(b('Begin', true), null, b('Reselect', true), null),
                    summary: [{ who: 'Vahn', what: 'Attack x3', target: 'Killer Bee A' }, { who: 'Noa', what: 'Spirit', target: '' },
                              { who: 'Gala', what: 'Attack', target: 'Queen Bee' }]
                }
            };
            const chosen = Object.assign({}, base, screens[screen] || screens.start, more);
            if (UIState.get() !== 'battle_open') {
                resetUIShell();
                api.open();
            }
            api.render(chosen);
        }
    };

    // O mouse: os botões e as escolhas dizem o que são no próprio elemento. Nunca move o cursor de navegação
    const stageEl = el('bt-stage');
    stageEl.addEventListener('mouseover', e => { if (e.target.closest('[data-act], [data-pick]') && window.InputMode) InputMode.useMouse(); });
    stageEl.addEventListener('click', e => {
        const n = e.target.closest('[data-act], [data-pick]');
        if (!n || !isOpen) return;
        if (n.dataset.pick) K.send('pick', ...n.dataset.pick.split(',').map(Number));
        else if (n.dataset.act === 'cancel') K.send('cancel');
        else press(n.dataset.act);
    });

    // Teclado local (as mesmas ações semânticas — vale no Chrome e dentro do jogo, onde só o Escape vem por
    // triggerAnimateOutAndClose). O gamepad chega por handleUIInput.
    const KEYS = {
        ArrowUp: 'up', w: 'up', ArrowDown: 'down', s: 'down', ArrowLeft: 'left', a: 'left', ArrowRight: 'right', d: 'right',
        Enter: 'confirm', ' ': 'confirm', Escape: 'cancel', Backspace: 'cancel',
        // A lista de Arts: E abre / fecha (o Triângulo do controle), Q / R (ou PageUp / PageDown) trocam a página (L1 / R1)
        e: 'list', q: 'tab_prev', PageUp: 'tab_prev', r: 'tab_next', PageDown: 'tab_next'
    };
    window.addEventListener('keydown', (event) => {
        const action = KEYS[event.key.length === 1 ? event.key.toLowerCase() : event.key];
        if (!action || UIState.get() !== 'battle_open') return;
        handleUIInput(action);
        event.preventDefault();
    });

    return api;
})();
