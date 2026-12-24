// server.js — a aba Servidor: o ranking online do Muscle Dome (quem joga, PCs, corridas, mensagens)
//
// Rotas do studio.py (só existem com a chave "server" no studio.config.json):
//   GET  /api/server                  -> {data, error, health}: tudo de uma vez, uma ida ao servidor
//   GET  /api/server/run/<id>         -> {rounds}
//   GET  /api/server/message/<id>     -> a mensagem com o log
//   POST /api/server/<ação>/<id>      -> approve, hide, ban, unban, done, rename {name}
//
// Nomes e mensagens são escritos por qualquer jogador: tudo entra na página como texto (textContent), nunca como HTML.

window.StudioServer = (function () {
    'use strict';

    let ui, view, info = null, tab = 'summary', query = '', loading = false;

    const KINDS = { bug: 'Bug', idea: 'Ideia', balance: 'Balanceamento', other: 'Outro' };
    const QUALITY = { '-1': 'Personalizado', 0: 'Baixo', 1: 'Médio', 2: 'Alto', 3: 'Épico', 4: 'Cinemático' };
    const STATUS = { ok: ['ok', 'Publicada'], review: ['warn', 'Esperando aprovação'], hidden: ['no', 'Escondida'] };
    const TABS = [['summary', 'Resumo'], ['runs', 'Corridas'], ['boards', 'Ranking'], ['players', 'Jogadores'], ['installs', 'PCs'],
        ['messages', 'Mensagens'], ['rejected', 'Recusadas']];

    // --- formatos ---

    const num = (n) => Number(n).toLocaleString('pt-BR');
    const title = (s) => (s ? s[0].toUpperCase() + s.slice(1) : '—');
    const when = (t) => (t ? new Date(t.replace(' ', 'T') + 'Z').toLocaleString('pt-BR', { day: '2-digit', month: '2-digit', year: '2-digit', hour: '2-digit', minute: '2-digit' }) : '—');
    const clock = (ms) => { const s = Math.floor(ms / 1000); return Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0'); };

    function named(type, code) {
        try { return new Intl.DisplayNames(['pt-BR'], { type: type }).of(code) || code; } catch (e) { return code; }
    }
    const LABELS = {
        country: ['Países', (v) => (v === 'XX' ? 'Desconhecido' : named('region', v))],
        gpu: ['Placas de vídeo'], cpu: ['Processadores'], ram: ['Memória', (v) => v + ' GB'], os: ['Sistemas'], res: ['Resoluções'],
        quality: ['Qualidade gráfica', (v) => QUALITY[v] || v], lang: ['Idiomas', (v) => named('language', v)], version: ['Versões do jogo'],
    };

    // --- peças ---

    function button(label, onClick, cls) {
        const b = ui.el('button', 'btn sm' + (cls ? ' ' + cls : ''), label);
        b.addEventListener('click', onClick);
        return b;
    }

    function state(kind, label) {
        const s = ui.el('span', 'srv-state');
        s.appendChild(ui.el('span', 'dot ' + kind));
        s.appendChild(ui.el('span', null, label));
        return s;
    }

    /** columns: [título, linha => texto ou elemento, classe]. Só entram as linhas que têm o texto da busca. */
    function table(rows, columns, empty) {
        const box = ui.el('div', 'srv-scroll');
        const t = ui.el('table', 'srv-table');
        const head = t.createTHead().insertRow();
        columns.forEach((c) => head.appendChild(ui.el('th', c[2], c[0])));
        const body = t.createTBody();
        rows.forEach((r) => {
            const tr = body.insertRow();
            columns.forEach((c) => {
                const td = ui.el('td', c[2]);
                const v = c[1](r, tr);
                if (v instanceof Node) td.appendChild(v); else td.textContent = v === null || v === undefined || v === '' ? '—' : String(v);
                tr.appendChild(td);
            });
            if (query && !tr.textContent.toLowerCase().includes(query)) tr.remove();
        });
        if (!body.rows.length) return ui.el('p', 'muted', query && rows.length ? 'Nada com esse texto.' : empty);
        box.appendChild(t);
        return box;
    }

    function actions(...buttons) {
        const box = ui.el('div', 'srv-actions');
        buttons.filter(Boolean).forEach((b) => box.appendChild(b));
        return box;
    }

    /** Abre ou fecha uma linha embaixo da clicada, com o que o servidor responder. */
    async function toggle(tr, path, render) {
        if (tr.nextSibling && tr.nextSibling.className === 'srv-detail') return tr.nextSibling.remove();
        const row = ui.el('tr', 'srv-detail');
        const cell = ui.el('td', null, 'Carregando…');
        cell.colSpan = tr.cells.length;
        row.appendChild(cell);
        tr.after(row);
        try {
            const content = render(await ui.api('server/' + path));
            cell.textContent = '';
            cell.appendChild(content);
        } catch (e) {
            cell.textContent = 'Não veio: ' + e.message;
        }
    }

    // --- ações ---

    async function act(name, id, ask, body) {
        if (ask && !(await ui.confirmDialog(ask[0], ask[1], ask[2], ask[3]))) return;
        try {
            const res = await ui.post('server/' + name + '/' + id, body);
            ui.toast(res.done);
        } catch (e) {
            return ui.toast(e.message, true);
        }
        await load();
    }

    const approve = (r) => button('Aprovar', () => act('approve', r.id, r.status === 'review' ? null
        : ['Publicar de novo?', 'A corrida ' + r.id + ' de ' + r.name + ' volta para o ranking.', 'Publicar', false]), r.status === 'review' ? 'primary' : '');
    const hide = (r) => button('Esconder', () => act('hide', r.id,
        ['Tirar do ranking?', 'A corrida ' + r.id + ' de ' + r.name + ' (' + num(r.points) + ' pontos) some do ranking público em até 30 segundos.\n\nDá para aprovar de novo depois.', 'Esconder']));
    const ban = (name, run, banned) => (banned
        ? button('Desbanir', () => act('unban', run, ['Desbanir ' + name + '?', 'As corridas publicadas voltam para o ranking.', 'Desbanir', false]))
        : button('Banir', () => act('ban', run, ['Banir ' + name + '?', 'O jogador sai do ranking, e as próximas corridas dele ficam esperando aprovação.\n\nDá para desfazer.', 'Banir']), 'danger'));

    function rename(name, run) {
        return button('Renomear', () => {
            const typed = prompt('Novo nome para "' + name + '" (3 a 12 letras).\nO jogador não consegue trocar de volta.', name);
            if (typed && typed.trim() && typed.trim() !== name) act('rename', run, null, { name: typed.trim() });
        });
    }

    // --- abas ---

    function summary(d) {
        const box = ui.el('div');
        const t = d.totals;
        const tiles = ui.el('div', 'srv-tiles');
        [['Corridas abertas', d.playing.length, 'Começaram nas últimas 3 horas e ainda não terminaram. Conta também quem fechou o jogo no meio.'], ['PCs hoje', t.today], ['PCs em 7 dias', t.week], ['PCs em 30 dias', t.month],
            ['PCs no total', t.installs], ['Jogadores no ranking', t.players], ['Corridas publicadas', t.published],
            ['Para aprovar', t.review, null, 'runs'], ['Mensagens novas', t.messages, null, 'messages']].forEach(([label, value, note, to]) => {
            const c = ui.el(to ? 'button' : 'div', 'srv-tile' + (to && value ? ' hot' : ''));
            c.appendChild(ui.el('span', 'srv-tile-label', label));
            c.appendChild(ui.el('span', 'srv-tile-value', num(value)));
            if (note) c.title = note;
            if (to) c.addEventListener('click', () => show(to));
            tiles.appendChild(c);
        });
        box.appendChild(tiles);

        box.appendChild(section('PCs por dia, últimos 30 dias', days(d)));
        if (d.playing.length) {
            box.appendChild(section('Corridas abertas (últimas 3 horas)', table(d.playing, [['Começou', (r) => when(r.started_at)], ['Jogador', (r) => r.name || 'ainda sem nome'],
                ['Curso', (r) => title(r.course)], ['Lutador', (r) => title(r.fighter)], ['Versão', (r) => r.game_version]])));
        }

        const grid = ui.el('div', 'grid');
        Object.keys(LABELS).forEach((key) => {
            const [name, format] = LABELS[key];
            const card = ui.el('div', 'card');
            card.appendChild(ui.el('h2', null, name));
            const rows = d.groups[key];
            const max = Math.max(1, ...rows.map((r) => r.n));
            rows.forEach((r) => {
                const line = ui.el('div', 'srv-share');
                line.appendChild(ui.el('span', 'srv-share-name', format ? format(r.value) : r.value || '—'));
                line.appendChild(ui.el('span', 'srv-share-n', num(r.n)));
                const bar = ui.el('span', 'srv-share-bar');
                bar.style.width = (r.n / max * 100) + '%';
                line.appendChild(bar);
                card.appendChild(line);
            });
            if (!rows.length) card.appendChild(ui.el('p', 'muted', 'Ninguém ainda.'));
            grid.appendChild(card);
        });
        box.appendChild(section('O que o pessoal usa', grid));
        return box;
    }

    function section(name, content) {
        const s = ui.el('section');
        s.appendChild(ui.el('h2', null, name));
        s.appendChild(content);
        return s;
    }

    function days(d) {
        const counts = {};
        d.visits.forEach((v) => { counts[v.day] = v.n; });
        const today = new Date(d.now.slice(0, 10) + 'T00:00:00Z').getTime();
        const list = Array.from({ length: 30 }, (_, i) => new Date(today - (29 - i) * 864e5).toISOString().slice(0, 10));
        const max = Math.max(1, ...list.map((k) => counts[k] || 0));
        const card = ui.el('div', 'card');
        const plot = ui.el('div', 'srv-days');
        const tip = ui.el('div', 'srv-tip', 'Passe o mouse para ver cada dia. Maior dia: ' + num(max) + (max === 1 ? ' PC' : ' PCs') + '.');
        const hint = tip.textContent;
        const label = (k) => k.slice(8, 10) + '/' + k.slice(5, 7);
        list.forEach((k) => {
            const n = counts[k] || 0;
            const col = ui.el('div', 'srv-day');
            const bar = ui.el('span');
            bar.style.height = (n / max * 100) + '%';
            col.appendChild(bar);
            col.addEventListener('mouseenter', () => { tip.textContent = label(k) + ': ' + num(n) + (n === 1 ? ' PC' : ' PCs'); });
            plot.appendChild(col);
        });
        plot.addEventListener('mouseleave', () => { tip.textContent = hint; });
        const axis = ui.el('div', 'srv-axis');
        [0, 15, 29].forEach((i) => axis.appendChild(ui.el('span', null, i === 29 ? 'hoje' : label(list[i]))));
        [plot, axis, tip].forEach((n) => card.appendChild(n));
        return card;
    }

    const runColumns = () => [['Quando', (r) => when(r.created_at)], ['Jogador', (r) => r.name + (r.banned ? ' (banido)' : '')], ['Curso', (r) => title(r.course)],
        ['Lutador', (r) => title(r.fighter)], ['Pontos', (r) => num(r.points), 'num'], ['Rounds', (r) => r.rounds || '—', 'num'], ['Tempo', (r) => clock(r.time_ms), 'num'],
        ['Hit máx', (r) => r.max_hit, 'num']];

    function details(r, tr) {
        return button('Detalhes', () => toggle(tr, 'run/' + r.id, (d) => table2(d.rounds)));
    }

    function table2(rounds) {
        const keep = query;
        query = '';   // a busca é da lista, não do detalhe
        const t = table(rounds.map((r, i) => Object.assign({ n: i + 1 }, r)), [['Round', (r) => r.n, 'num'], ['Turnos', (r) => r.turns, 'num'],
            ['Vida no fim', (r) => num(r.hp) + ' / ' + num(r.hpMax), 'num'], ['Final', (r) => (r.style === 'none' ? '—' : r.style)], ['Combo', (r) => r.combo, 'num'],
            ['Tempo', (r) => clock(r.timeMs), 'num']], 'Sem rounds.');
        query = keep;
        return t;
    }

    function runs(d) {
        const rows = d.runs.slice().sort((a, b) => (b.status === 'review') - (a.status === 'review') || b.id - a.id);
        return table(rows, [['Nº', (r) => r.id, 'num'], ...runColumns(), ['Situação', (r) => {
            const s = state(...(STATUS[r.status] || ['no', r.status]));
            if (r.status === 'review' && r.review_reason) { s.classList.add('wrap'); s.appendChild(ui.el('span', 'srv-why', r.review_reason)); }
            return s;
        }], ['', (r, tr) => actions(details(r, tr), r.status !== 'ok' && approve(r), r.status !== 'hidden' && hide(r), ban(r.name, r.id, r.banned))]], 'Nenhuma corrida ainda.');
    }

    function boards(d) {
        const names = [...new Set(d.boards.map((r) => r.board))].sort((a, b) => (b === 'all') - (a === 'all') || a.localeCompare(b));
        if (!names.length) return ui.el('p', 'muted', 'O ranking está vazio.');
        const box = ui.el('div');
        names.forEach((b) => box.appendChild(section(b === 'all' ? 'Geral' : title(b), table(d.boards.filter((r) => r.board === b),
            [['Lugar', (r) => r.place, 'num'], ...runColumns(), ['', (r, tr) => actions(details(r, tr), hide(r))]], ''))));
        return box;
    }

    const players = (d) => table(d.players, [['Nome', (r) => r.name], ['Entrou', (r) => when(r.created_at)], ['Última corrida', (r) => when(r.last_run)],
        ['Corridas', (r) => num(r.runs), 'num'], ['Melhor', (r) => (r.best === null ? '—' : num(r.best)), 'num'],
        ['Situação', (r) => (r.banned ? state('no', 'Banido') : state('ok', r.name_locked ? 'Nome trocado por você' : 'Normal'))],
        ['', (r) => (r.run === null ? '—' : actions(rename(r.name, r.run), ban(r.name, r.run, r.banned)))]], 'Ninguém enviou pontuação ainda.');

    function installs(d) {
        const box = ui.el('div');
        box.appendChild(ui.el('p', 'muted srv-note', 'Só aparece quem aceitou o online no jogo. O código separa um PC do outro, mas não dá para saber de qual jogador ele é: '
            + 'o servidor guarda assim de propósito.'));
        box.appendChild(table(d.installs, [['PC', (r) => r.code], ['Última vez', (r) => when(r.last_seen)], ['Primeira vez', (r) => when(r.first_seen)],
            ['País', (r) => LABELS.country[1](r.country)], ['Idioma', (r) => LABELS.lang[1](r.lang)], ['Placa de vídeo', (r) => r.gpu], ['Processador', (r) => r.cpu + ' (' + r.cores + ' núcleos)'],
            ['Memória', (r) => r.ram + ' GB', 'num'], ['Sistema', (r) => r.os], ['Tela', (r) => r.res], ['Qualidade', (r) => QUALITY[r.quality] || r.quality], ['Versão', (r) => r.version]],
        'Nenhum PC ainda.'));
        return box;
    }

    const messages = (d) => table(d.messages, [['Nº', (r) => r.id, 'num'], ['Quando', (r) => when(r.created_at)], ['Tipo', (r) => KINDS[r.kind] || r.kind],
        ['Mensagem', (r) => r.text, 'srv-text'], ['Versão', (r) => r.game_version], ['Situação', (r) => (r.done ? state('no', 'Resolvida') : state('ok', 'Nova'))],
        ['', (r, tr) => actions(r.has_log && button('Ver log', () => toggle(tr, 'message/' + r.id, (m) => ui.el('pre', 'srv-log', m.log || 'Sem log.'))),
            !r.done && button('Resolvida', () => act('done', r.id), 'primary'))]], 'Nenhuma mensagem.');

    const rejected = (d) => table(d.rejected, [['Quando', (r) => when(r.used_at)], ['Jogador', (r) => r.name || 'sem nome'], ['Curso', (r) => title(r.course)],
        ['Lutador', (r) => title(r.fighter)], ['Versão', (r) => r.game_version], ['Motivo', (r) => r.reject_reason, 'srv-text']],
    'Nenhuma corrida recusada. Aqui aparece quem mandou números impossíveis.');

    const RENDER = { summary, runs, boards, players, installs, messages, rejected };

    // --- a página ---

    function health(h) {
        const box = ui.el('div', 'srv-health');
        h.services.forEach((s) => {
            const good = s.state === 'running' && s.health !== 'unhealthy';
            const item = state(good ? 'ok' : 'warn', s.name.replace(/^md-/, '') + (good ? '' : ': ' + s.status));
            item.title = s.status;
            box.appendChild(item);
        });
        if (h.diskFreeKb !== null) box.appendChild(ui.el('span', null, 'Disco: ' + num(Math.round(h.diskFreeKb / 1048576)) + ' GB livres'));
        const age = h.backupAt === null ? null : (Date.now() / 1000 - h.backupAt) / 3600;
        // O backup é diário: passou de 26 h, algo parou
        box.appendChild(state(age !== null && age < 26 ? 'ok' : 'warn', age === null ? 'Sem backup' : 'Último backup há ' + (age < 1 ? 'menos de 1 h' : Math.floor(age) + ' h')));
        return box;
    }

    function badge() {
        const n = info && info.data ? info.data.totals.review + info.data.totals.messages : 0;
        const b = document.getElementById('nav-server-badge');
        b.textContent = n || '';
        b.className = 'nav-badge' + (n ? ' has' : '');
    }

    function show(id) {
        tab = id;
        query = '';
        render();
    }

    function render() {
        view.innerHTML = '';
        const page = ui.el('div', 'page');
        const head = ui.el('div', 'form-head');
        const left = ui.el('div');
        left.appendChild(ui.el('div', 'form-title', 'Servidor do Muscle Dome'));
        left.appendChild(ui.el('div', 'form-key', loading ? 'Consultando o servidor…' : info && info.data ? 'Atualizado em ' + when(info.data.now) : ''));
        if (info && info.health) left.appendChild(health(info.health));
        head.appendChild(left);
        const refresh = ui.el('button', 'btn primary', 'Atualizar');
        refresh.disabled = loading;
        refresh.addEventListener('click', load);
        head.appendChild(refresh);
        page.appendChild(head);

        if (info && info.error) page.appendChild(ui.el('div', 'srv-error', info.error));
        const d = info && info.data;
        if (d) {
            const bar = ui.el('div', 'srv-bar');
            const chips = ui.el('div', 'chips');
            TABS.forEach(([id, name]) => {
                const n = id === 'runs' ? d.totals.review : id === 'messages' ? d.totals.messages : 0;
                const c = ui.el('button', 'chip' + (tab === id ? ' on' : ''), name + (n ? ' (' + n + ')' : ''));
                c.addEventListener('click', () => show(id));
                chips.appendChild(c);
            });
            bar.appendChild(chips);
            const content = ui.el('div', 'srv-content');
            if (tab !== 'summary') {
                const search = ui.el('input');
                search.type = 'search';
                search.placeholder = 'Buscar…';
                search.value = query;
                search.addEventListener('input', () => {
                    query = search.value.trim().toLowerCase();
                    content.textContent = '';
                    content.appendChild(RENDER[tab](d));
                });
                bar.appendChild(search);
            }
            page.appendChild(bar);
            content.appendChild(RENDER[tab](d));
            page.appendChild(content);
        }
        view.appendChild(page);
    }

    async function load() {
        if (loading) return;
        loading = true;
        const top = view.firstChild ? view.firstChild.scrollTop : 0;
        render();
        try {
            info = await ui.api('server');
        } catch (e) {
            info = { data: info && info.data, health: null, error: e.message };   // fica o último que veio, com o erro em cima
        }
        loading = false;
        badge();
        render();
        view.firstChild.scrollTop = top;
    }

    return {
        open(target, helpers) {
            view = target;
            ui = helpers;
            load();
        },
    };
})();
