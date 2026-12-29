// packs.js — a aba Ondas online: as ondas e os levels do Muscle Dome que o jogo baixa do servidor
//
// O rascunho mora em MuscleDomeServer/balance, neste PC. Nada chega ao jogador antes do Publicar, que cria um pacote
// assinado e numerado e copia para o servidor. Quem confere, simula e assina é o build_pack.py (server_link.py, PackLink):
//   GET  /api/packs                   -> {draft, live, liveNumber, current, online, packs, error}
//   GET  /api/packs/<n>               -> as ondas de um pacote antigo
//   GET  /api/packs/measure/<inimigo> -> os números dele no Infinity, medidos no simulador
//   POST /api/packs/save              -> grava o rascunho (recusa se algo estiver errado)
//   POST /api/packs/run/simulate/<curso> · publish · restore/<n> · send/<n>   -> log em /api/build/packs/log
//
// A outra aba "Ondas" (Batalha) edita os arquivos que vão DENTRO do jogo, não estes.

window.StudioPacks = (function () {
    'use strict';

    let ui, view, info = null, draft = null, saved = '', tab = 'beginner', problem = '', loading = false;
    let sims = {};   // curso -> {of: o curso como estava, lines: [...]}

    const HEROES = ['vahn', 'noa', 'gala'];
    const COURSES = ['beginner', 'expert', 'master', 'boss', 'infinity'];
    const MAX_ROUNDS = 16;
    const RULES = {
        bossEvery: ['Chefe a cada', 'rounds'], slackDrop: ['Queda da folga', '% por round'], minSlack: ['Folga mínima', '% do level justo'],
        heal: ['Cura depois de um inimigo', '% do HP'], bossHeal: ['Cura depois de um chefe', '% do HP'],
        ladderTop: ['Level máximo da subida', 'level justo dos inimigos'], ladderRounds: ['Rounds até o máximo', 'rounds'],
        window: ['Variação do sorteio', 'levels para cima ou para baixo'], noRepeat: ['Sem repetir inimigo por', 'rounds'],
    };

    const title = (s) => s[0].toUpperCase() + s.slice(1);
    const copy = (v) => JSON.parse(JSON.stringify(v));
    const plainName = (key) => (ui.enemy(key) || { name: key }).name;
    /** Há dois Caruban, dois Berserker...: quando o nome não diz qual é, vai a key junto. */
    const nameOf = (key) => { const n = plainName(key); return n.toLowerCase().replace(/[^a-z0-9]+/g, '_') === key ? n : n + ' (' + key + ')'; };
    const dirty = () => draft && JSON.stringify(draft) !== saved;
    const courseText = (c) => JSON.stringify([draft.waves[c], c === 'infinity' ? null : [draft.levels[c].levels, draft.levels[c].bonus]]);
    const button = (label, onClick, cls) => {
        const b = ui.el('button', 'btn sm' + (cls ? ' ' + cls : ''), label);
        b.addEventListener('click', onClick);
        return b;
    };

    // --- o que mudou em relação ao que está no ar ---

    function changes(course) {
        if (!info.live) return [];
        const out = [], now = draft.waves[course], old = info.live.waves[course];
        if (course === 'infinity') {
            Object.keys(RULES).forEach((k) => { if (now.rules[k] !== old.rules[k]) out.push(RULES[k][0] + ': ' + old.rules[k] + ' → ' + now.rules[k]); });
            HEROES.forEach((h) => { if (now.rules.slack[h] !== old.rules.slack[h]) out.push('Folga inicial, ' + title(h) + ': ' + old.rules.slack[h] + ' → ' + now.rules.slack[h]); });
            [['bosses', 'Chefe'], ['enemies', 'Inimigo']].forEach(([list, label]) => {
                const before = new Map(old[list].map((r) => [r.key, r])), after = new Map(now[list].map((r) => [r.key, r]));
                before.forEach((r, k) => { if (!after.has(k)) out.push(label + ' fora: ' + nameOf(k)); });
                after.forEach((r, k) => {
                    if (!before.has(k)) return out.push(label + ' novo: ' + nameOf(k));
                    HEROES.forEach((h) => { if (String(r[h]) !== String(before.get(k)[h])) out.push(nameOf(k) + ', ' + title(h) + ': ' + before.get(k)[h].join(' / ') + ' → ' + r[h].join(' / ')); });
                });
                const both = (rows, other) => rows.map((r) => r.key).filter((k) => other.has(k)).join();
                if (list === 'bosses' && both(now[list], before) !== both(old[list], after)) out.push('Ordem dos chefes');
            });
            return out;
        }
        const a = now.waves, b = old.waves, la = draft.levels[course], lb = info.live.levels[course];
        if (a.length !== b.length) out.push('Rounds: ' + b.length + ' → ' + a.length);
        for (let i = 0; i < Math.min(a.length, b.length); i++) {
            if (a[i].enemies[0].key !== b[i].enemies[0].key) out.push('Round ' + (i + 1) + ': ' + nameOf(b[i].enemies[0].key) + ' → ' + nameOf(a[i].enemies[0].key));
            HEROES.forEach((h) => { if (la.levels[h][i] !== lb.levels[h][i]) out.push('Round ' + (i + 1) + ', ' + title(h) + ': level ' + lb.levels[h][i] + ' → ' + la.levels[h][i]); });
        }
        HEROES.forEach((h) => { if (la.bonus[h] !== lb.bonus[h]) out.push('Bônus, ' + title(h) + ': ' + lb.bonus[h] + '% → ' + la.bonus[h] + '%'); });
        return out;
    }

    // --- peças ---

    /** Um número do rascunho. Vazio vira null, e o Salvar recusa em vez de inventar um valor. */
    function number(get, set, live, label) {
        const i = ui.el('input', 'num-sm');
        i.type = 'number';
        i.min = '0';
        i.setAttribute('aria-label', label);
        const v = get();
        i.value = v === null || v === undefined ? '' : v;
        const mark = () => {
            const moved = live !== undefined && live !== get();
            i.classList.toggle('changed', moved);
            i.title = moved ? 'No ar: ' + live : '';
        };
        i.addEventListener('input', () => {
            set(i.value === '' ? null : Number(i.value));
            mark();
            refresh();
        });
        mark();
        return i;
    }

    function foe(key, onPick, already) {
        const b = ui.el('button', 'pk-foe', nameOf(key));
        b.title = key + (ui.enemy(key) ? '' : ' (não existe no DT_Enemies)');
        if (!onPick) { b.disabled = true; return b; }
        b.addEventListener('click', () => ui.pick(already || [key], onPick));
        return b;
    }

    function table(head, rows) {
        const box = ui.el('div', 'srv-scroll');
        const t = ui.el('table', 'srv-table');
        const tr = t.createTHead().insertRow();
        head.forEach((h) => tr.appendChild(ui.el('th', null, h)));
        const body = t.createTBody();
        rows.forEach((cells) => {
            const r = body.insertRow();
            cells.forEach((c) => {
                const td = r.insertCell();
                if (c instanceof Node) td.appendChild(c); else td.textContent = c;
            });
        });
        box.appendChild(t);
        return box;
    }

    function group(...nodes) {
        const g = ui.el('div', 'srv-actions');
        nodes.filter(Boolean).forEach((n) => g.appendChild(n));
        return g;
    }

    function field(label, unit, input) {
        const f = ui.el('div', 'field');
        const l = ui.el('label', null, label);
        l.appendChild(ui.el('span', 'ftype', unit));
        f.appendChild(l);
        f.appendChild(input);
        return f;
    }

    function section(name, note, ...content) {
        const s = ui.el('section');
        s.appendChild(ui.el('h2', null, name));
        if (note) s.appendChild(ui.el('p', 'muted srv-note', note));
        content.forEach((c) => s.appendChild(c));
        return s;
    }

    const change = (fn) => () => { fn(); render(); };
    const move = (list, i, to) => list.splice(to, 0, list.splice(i, 1)[0]);
    const arrows = (list, i, fn) => [-1, 1].map((d) => {
        const b = button(d < 0 ? '↑' : '↓', change(() => fn(i, i + d)));
        b.title = d < 0 ? 'Subir' : 'Descer';
        b.disabled = i + d < 0 || i + d >= list.length;
        return b;
    });

    // --- os cursos de rounds fixos ---

    function plain(course) {
        const waves = draft.waves[course].waves, setup = draft.levels[course];
        const live = info.live && { waves: info.live.waves[course].waves, setup: info.live.levels[course] };
        const lists = () => [waves, ...HEROES.map((h) => setup.levels[h]), ...HEROES.map((h) => setup.par[h])];   // andam sempre juntos
        const wave = (key) => ({ name: plainName(key), enemiesMin: 1, enemiesMax: 1,
            enemies: [{ key: key, levelMin: 1, levelMax: 1, countMin: 1, countMax: 1, weight: 1, alwaysJoins: true }] });

        const rows = waves.map((w, i) => {
            const enemy = foe(w.enemies[0].key, (key) => { w.enemies[0].key = key; w.name = plainName(key); render(); });
            const was = live && live.waves[i] && live.waves[i].enemies[0].key;
            if (was && was !== w.enemies[0].key) { enemy.classList.add('changed'); enemy.title = 'No ar: ' + nameOf(was); }
            const copyRound = button('Duplicar', change(() => lists().forEach((l) => l.splice(i + 1, 0, copy(l[i])))));
            copyRound.disabled = waves.length >= MAX_ROUNDS;
            const remove = button('✕', change(() => lists().forEach((l) => l.splice(i, 1))));
            remove.title = 'Tirar este round';
            remove.disabled = waves.length <= 1;
            return [i + 1, enemy, ...HEROES.map((h) => number(() => setup.levels[h][i], (v) => { setup.levels[h][i] = v; },
                live ? live.setup.levels[h][i] : undefined, 'Level de ' + title(h) + ' no round ' + (i + 1))),
            HEROES.map((h) => setup.par[h][i]).join(' / '),
            group(...arrows(waves, i, (a, b) => lists().forEach((l) => move(l, a, b))), copyRound, remove)];
        });
        const add = button('+ Round', () => ui.pick([], (key) => {
            const last = waves.length - 1;
            waves.push(wave(key));
            HEROES.forEach((h) => { setup.levels[h].push(setup.levels[h][last]); setup.par[h].push(1); });
            render();
        }));
        add.disabled = waves.length >= MAX_ROUNDS;
        add.title = 'De 1 a ' + MAX_ROUNDS + ' rounds';

        const bonus = ui.el('div', 'fields');
        HEROES.forEach((h) => bonus.appendChild(field(title(h), '% a mais', number(() => setup.bonus[h], (v) => { setup.bonus[h] = v; }, live ? live.setup.bonus[h] : undefined, 'Bônus de ' + title(h)))));
        return [
            section('Rounds', 'O número é o level do lutador naquele round: maior deixa mais fácil. O par (os turnos que dão bônus de velocidade) é calculado sozinho ao publicar.',
                table(['Round', 'Inimigo', 'Vahn', 'Noa', 'Gala', 'Par (V / N / G)', ''], rows), add),
            section('Bônus de atributos', 'Aumenta HP, ataque, defesas e velocidade do lutador no curso inteiro.', bonus),
        ];
    }

    // --- o Infinity ---

    function infinity() {
        const d = draft.waves.infinity, live = info.live && info.live.waves.infinity;
        const rules = ui.el('div', 'fields');
        HEROES.forEach((h) => rules.appendChild(field('Folga inicial, ' + title(h), '% do level justo', number(() => d.rules.slack[h], (v) => { d.rules.slack[h] = v; }, live ? live.rules.slack[h] : undefined, 'Folga de ' + title(h)))));
        Object.keys(RULES).forEach((k) => rules.appendChild(field(RULES[k][0], RULES[k][1], number(() => d.rules[k], (v) => { d.rules[k] = v; }, live ? live.rules[k] : undefined, RULES[k][0]))));

        const inUse = () => [...d.enemies, ...d.bosses].map((r) => r.key);
        const list = (name, ordered, min) => {
            const was = new Map((live ? live[name] : []).map((r) => [r.key, r]));
            const rows = d[name].map((r, i) => {
                const remove = button('✕', change(() => d[name].splice(i, 1)));
                remove.title = 'Tirar do Infinity';
                remove.disabled = d[name].length <= min;
                return [i + 1, foe(r.key), ...HEROES.map((h) => {
                    const box = ui.el('div', 'pk-three');
                    ['level justo', 'level máximo', 'par'].forEach((what, j) => box.appendChild(number(() => r[h][j], (v) => { r[h][j] = v; },
                        was.has(r.key) ? was.get(r.key)[h][j] : undefined, nameOf(r.key) + ', ' + title(h) + ', ' + what)));
                    return box;
                }), group(...(ordered ? arrows(d[name], i, (a, b) => move(d[name], a, b)) : []), remove)];
            });
            const add = button('+ Adicionar', () => ui.pick(inUse(), async (key) => {
                add.disabled = true;
                add.textContent = 'Medindo ' + nameOf(key) + '…';
                try {
                    const res = await ui.api('packs/measure/' + key);
                    if (res.impossible.length) throw new Error(nameOf(key) + ' não entra: o simulador não achou level em que ' + res.impossible.map(title).join(', ') + ' ganhe dele.');
                    if (!inUse().includes(key)) d[name].push(res.row);
                    ui.toast(nameOf(key) + ' entrou, com os levels medidos no simulador' + (res.weak.length ? '. É fraco: deve cair em 1 turno.' : ''));
                } catch (e) {
                    ui.toast(e.message, true);
                }
                if (tab === 'infinity') render();
            }));
            const head = [ordered ? 'Ordem' : 'Nº', 'Inimigo', 'Vahn', 'Noa', 'Gala', ''];
            return [table(head, rows), add];
        };
        const three = 'Os três números de cada lutador: level justo (ele ganha com uns 70% da vida), level máximo e par de turnos.';
        return [
            section('Regras', 'O level do lutador é o level justo do inimigo vezes a folga. A folga começa na inicial e cai a cada round: menor deixa mais difícil.', rules),
            section('Chefes (' + d.bosses.length + ')', 'Aparecem nesta ordem. Depois do último, o jogo sorteia entre os da segunda metade. ' + three, ...list('bosses', true, 2)),
            section('Inimigos (' + d.enemies.length + ')', 'São sorteados: a cada round sai um com level justo perto do level da subida. ' + three, ...list('enemies', false, 1)),
        ];
    }

    // --- o histórico ---

    function history() {
        const rows = info.packs.map((p) => {
            const games = Object.keys(info.current).filter((v) => info.current[v] === p.number);
            const newest = Math.max(0, ...Object.values(info.current));
            const [dot, label] = games.length ? ['ok', 'No ar (jogo ' + games.join(', ') + ')'] : !info.online ? ['no', 'Servidor sem resposta']
                : p.remote === 'different' ? ['warn', 'Diferente do que está no servidor'] : !p.local ? ['warn', 'Só no servidor'] : p.remote ? ['no', 'Antigo'] : ['warn', 'Só neste PC, não foi enviado'];
            const s = ui.el('span', 'srv-state');
            s.appendChild(ui.el('span', 'dot ' + dot));
            s.appendChild(ui.el('span', null, label));
            return [p.number, new Date(p.at * 1000).toLocaleString('pt-BR', { dateStyle: 'short', timeStyle: 'short' }), p.games.join(', ') || '—', s, group(
                p.local && button('Abrir no editor', () => openPack(p.number)),
                p.local && info.online && !games.length && p.remote && button('Colocar no ar de novo', () => run('restore/' + p.number, 'Voltar ao pacote ' + p.number,
                    ['Colocar o pacote ' + p.number + ' no ar de novo?', 'Ele vai para o servidor como um pacote novo, e o jogo de todo mundo passa a usar essas ondas.\n\nO seu rascunho não muda.', 'Colocar no ar', false])),
                p.local && info.online && !p.remote && p.number > newest && button('Enviar', () => run('send/' + p.number, 'Enviar o pacote ' + p.number,
                    ['Enviar o pacote ' + p.number + '?', 'Ele foi criado mas não chegou ao servidor. Enviando, passa a valer para todo mundo.', 'Enviar', false]), 'primary'))];
        });
        return [section('Pacotes', 'Cada publicação vira um pacote numerado, que nunca muda. Vale sempre o de maior número.', table(['Nº', 'Criado', 'Jogo', 'Situação', ''], rows))];
    }

    async function openPack(n) {
        if (dirty() && !(await ui.confirmDialog('Descartar alterações?', 'O rascunho tem alterações não salvas.', 'Descartar'))) return;
        try {
            const p = await ui.api('packs/' + n);
            draft = { levels: p.levels, waves: p.waves };
            tab = 'beginner';
            problem = '';
            render();
            ui.toast('Pacote ' + n + ' aberto no editor. Só vale depois de publicar.');
        } catch (e) {
            ui.toast(e.message, true);
        }
    }

    // --- salvar, simular, publicar ---

    async function save() {
        if (!dirty()) { problem = ''; return true; }
        const text = JSON.stringify(draft);
        try {
            await ui.post('packs/save', draft);
            saved = text;
            problem = '';
        } catch (e) {
            problem = e.message;
        }
        render();
        if (problem) view.firstChild.scrollTop = 0;
        return !problem;
    }

    async function simulate() {
        const course = tab;
        if (!(await save())) return;
        const of = courseText(course);
        await run('simulate/' + course, 'Simular ' + title(course), null, (ok, log) => {
            if (!ok) return;
            const lines = log.split('\n').map((l) => l.match(/^\s+\w+\s+(vahn|noa|gala)\s+(.+)$/)).filter(Boolean);
            sims[course] = { of: of, lines: HEROES.map((h) => lines.find((l) => l[1] === h)).filter(Boolean).map((l) => [title(l[1]), l[2]]) };
            document.getElementById('log-close').click();   // o resultado está na página
            render();
            view.firstChild.scrollTop = 0;
        });
    }

    async function publish() {
        if (!(await save())) return;
        const all = COURSES.map((c) => [c, changes(c)]).filter(([, list]) => list.length);
        const lines = [].concat(...all.map(([c, list]) => list.map((l) => title(c) + ' · ' + l)));
        const shown = lines.slice(0, 14).join('\n') + (lines.length > 14 ? '\n… e mais ' + (lines.length - 14) : '');
        const untested = all.map(([c]) => c).filter((c) => !sims[c] || sims[c].of !== courseText(c)).map(title);
        await run('publish', 'Publicar as ondas', ['Publicar no servidor?', (shown || 'O rascunho é diferente do que está no ar.')
            + (untested.length ? '\n\nAinda não simulado assim: ' + untested.join(', ') + '.' : '')
            + '\n\nVale para todo mundo em até 20 segundos, na próxima vez que abrirem o jogo. O ranking não é zerado.', 'Publicar', false]);
    }

    async function run(path, label, ask, onDone) {
        if (ask && !(await ui.confirmDialog(...ask))) return;
        try {
            await ui.post('packs/run/' + path);
        } catch (e) {
            return ui.toast(e.message, true);
        }
        ui.follow('packs', label, onDone || load);
    }

    // --- a página ---

    /** O que muda a cada tecla, sem refazer a página (o campo perderia o foco). */
    function refresh() {
        const moved = COURSES.filter((c) => changes(c).length);
        const q = (s) => view.querySelector(s);
        q('[data-pk=save]').disabled = q('[data-pk=undo]').disabled = !dirty();
        q('[data-pk=publish]').disabled = !info.online || (!!info.live && !moved.length);
        q('[data-pk=state]').textContent = (info.liveNumber ? (info.online ? 'No ar: pacote ' : 'Último pacote deste PC: ') + info.liveNumber : 'Nenhum pacote no ar')
            + ' · ' + (!info.live ? 'rascunho sem comparação' : moved.length ? 'rascunho mudou em ' + moved.map(title).join(', ') : info.online ? 'rascunho igual ao que está no ar' : 'rascunho igual a ele') + (dirty() ? ' · não salvo' : '');
        view.querySelectorAll('.chip[data-course]').forEach((c) => c.classList.toggle('moved', moved.includes(c.dataset.course)));
        const sim = sims[tab], note = q('[data-pk=old]');
        if (note) note.hidden = sim.of === courseText(tab);
        const list = q('[data-pk=diff]');
        if (list) {
            const lines = changes(tab);
            list.hidden = !lines.length;
            list.textContent = 'Mudou em relação ao que está no ar:\n' + lines.slice(0, 20).join('\n') + (lines.length > 20 ? '\n… e mais ' + (lines.length - 20) : '');
        }
    }

    function render() {
        const top = view.firstChild ? view.firstChild.scrollTop : 0;
        view.innerHTML = '';
        const page = ui.el('div', 'page');
        const head = ui.el('div', 'form-head');
        const left = ui.el('div');
        left.appendChild(ui.el('div', 'form-title', 'Ondas online'));
        const line = ui.el('div', 'form-key', loading ? 'Lendo as ondas e o servidor…' : '');
        line.dataset.pk = 'state';
        left.appendChild(line);
        head.appendChild(left);
        page.appendChild(head);
        view.appendChild(page);

        const alert = [problem, info && info.error].filter(Boolean).join('\n');
        if (alert) {
            const box = ui.el('div', 'srv-error', alert + (info && info.error ? '\nDá para editar e simular. Para publicar, o servidor precisa responder.' : ''));
            if (!info || info.error) { box.appendChild(ui.el('br')); box.appendChild(button('Tentar de novo', load)); }
            page.appendChild(box);
        }
        if (!draft || !info) return;

        const actions = ui.el('div', 'form-actions');
        const act = (key, label, fn, cls) => {
            const b = ui.el('button', 'btn' + (cls || ''), label);
            b.dataset.pk = key;
            b.addEventListener('click', fn);
            actions.appendChild(b);
            return b;
        };
        act('undo', 'Descartar', async () => {
            if (!(await ui.confirmDialog('Descartar alterações?', 'O rascunho volta ao último que você salvou.', 'Descartar'))) return;
            draft = JSON.parse(saved);
            problem = '';
            render();
        });
        act('save', 'Salvar rascunho', async () => { if (await save()) ui.toast('Rascunho salvo neste PC'); });
        if (tab !== 'history') act('simulate', 'Simular ' + title(tab), simulate);
        act('publish', 'Publicar no servidor', publish, ' primary');
        head.appendChild(actions);

        const chips = ui.el('div', 'chips srv-bar');
        [...COURSES, 'history'].forEach((id) => {
            const c = ui.el('button', 'chip' + (tab === id ? ' on' : ''), id === 'history' ? 'Histórico' : title(id));
            if (id !== 'history') c.dataset.course = id;
            c.addEventListener('click', () => { tab = id; render(); view.firstChild.scrollTop = 0; });
            chips.appendChild(c);
        });
        page.appendChild(chips);

        const content = ui.el('div', 'srv-content');
        if (tab !== 'history') {
            const diff = ui.el('div', 'pk-diff');
            diff.dataset.pk = 'diff';
            content.appendChild(diff);
        }
        if (sims[tab]) {
            const old = ui.el('p', 'muted', 'Você mudou este curso depois desta simulação.');
            old.dataset.pk = 'old';
            const note = tab === 'infinity' ? 'Um bom jogador, 100 corridas por lutador.' : 'Um bom jogador, até 200 corridas por lutador. "Fecha" é quantas chegam ao fim do curso.';
            content.appendChild(section('Simulação', note, table(['Lutador', 'Resultado'], sims[tab].lines), old));
        }
        (tab === 'history' ? history() : tab === 'infinity' ? infinity() : plain(tab)).forEach((s) => content.appendChild(s));
        page.appendChild(content);
        page.scrollTop = top;
        refresh();
    }

    /** Lê tudo de novo, sem perder o que foi mexido e ainda não salvo. */
    async function load() {
        const mine = dirty() ? draft : null;
        loading = true;
        render();
        try {
            info = await ui.api('packs');
            const fresh = { levels: info.draft.levels, waves: info.draft.waves };
            saved = JSON.stringify(fresh);
            draft = mine || fresh;
            problem = '';
        } catch (e) {
            problem = e.message;
        }
        loading = false;
        render();
    }

    window.addEventListener('beforeunload', (e) => { if (dirty()) e.preventDefault(); });

    return {
        open(target, helpers) {
            view = target;
            ui = helpers;
            load();
        },
    };
})();
