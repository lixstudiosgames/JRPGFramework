// 90_devmenu.js — DEV MENU
//
// Tela de teste. Todo botão monta uma linha de comando e manda pelo MESMO caminho da ponte (bridge.ondevcommand). O C++
// responde com três chamadas:
//
//     JRPGDev.catalog({ enemies, items, gear, shops })   uma vez, ao abrir: o que existe nas tabelas
//     JRPGDev.state({ gold, diff, ..., heroes, inv })    ao abrir e depois de cada comando: como o jogo está
//     JRPGDev.result(texto)                              a resposta escrita do comando
//
// Botão novo = só mais um data-cmd / data-tpl no HTML (a lista dos atributos está no 90_devmenu.html).
// A ponte é resolvida SEMPRE lazy via getBridge() — capturar numa const fica stale entre sessões PIE.

window.JRPGDev = (function () {

    const $ = id => document.getElementById('dev-' + id);
    const section = () => document.getElementById('screen-dev');
    const all = sel => section().querySelectorAll(sel);
    const esc = s => String(s === undefined || s === null ? '' : s).replace(/[&<>"]/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c]));

    const HEROES = ['Vahn', 'Noa', 'Gala', 'Terra'];
    // As categorias como o C++ as manda (ItemCategoryToJS)
    const CATS = { consumable: 'Consumível', permanent: 'Atributo permanente', artbook: 'Livro de Art', key: 'Item-chave', lure: 'Isca', weapon: 'Arma', armor: 'Armadura', accessory: 'Acessório' };
    const STATS = ['HP', 'MP', 'ATK', 'UDF', 'LDF', 'SPD', 'INT', 'AGL'];
    // Na ordem do EJRPGEquipSlot; os três de acessório aceitam qualquer acessório. O Ra-Seru não é slot, é um level
    const SLOTS = ['Arma', 'Corpo', 'Cabeça', 'Pés', 'Acessório 1', 'Acessório 2', 'Acessório 3', 'Ra-Seru'];
    const RASERU = 7, MAX_ENEMIES = 5;
    const IMG = 'images/battle/v2/', SHARDS = { Vahn: 'ember', Noa: 'gale', Gala: 'storm' };   // a Terra não tem o rosto recortado

    let cat = { enemies: [], items: [], gear: [], shops: [] };
    let st = { heroes: [], inv: {} };
    let page = 'hero', hero = 'Vahn', slot = 0;
    let lineup = ['gimard'];
    let wired = false;
    const history = [];
    let historyPos = -1;

    const heroState = id => st.heroes.find(h => h.id === id) || { id, in: false, equip: [], stats: {} };
    const gearById = id => cat.gear.find(g => g.id === id);
    // Os Serus mais fortes têm o mesmo nome na tabela (vera, vera_lv2): o level vem da key
    const enemyName = key => (cat.enemies.find(e => e[0] === key) || [key, key])[1] + (/_lv(\d)$/.test(key) ? ' Lv' + RegExp.$1 : '');
    const segValue = id => $(id).querySelector('.on').dataset.val;

    // ------------------------------------------------------------------ console

    function write(text, cls) {
        const el = $('out');
        const line = document.createElement('span');
        if (cls) line.className = cls;
        line.textContent = text + '\n';
        el.appendChild(line);
        el.scrollTop = el.scrollHeight;
    }

    function showConsole(on) {
        $('console').classList.toggle('open', on);
        $('out').scrollTop = $('out').scrollHeight;
    }

    function send(cmd) {
        if (!cmd) return;
        write('> ' + cmd, 'echo');
        history.push(cmd);
        historyPos = history.length;

        const bridge = getBridge();
        if (bridge && typeof bridge.ondevcommand === 'function') bridge.ondevcommand(cmd);
        else api.result('Sem ligação com o jogo: o comando não rodou.');
    }

    // "prog.stat {hero} {stat} {level}": {hero} é o personagem marcado, o resto é o campo #dev-<nome>
    function fill(tpl) {
        return tpl.replace(/\{(\w+)\}/g, (whole, key) => {
            const el = $(key);
            const value = key === 'hero' ? hero : el ? el.value : whole;
            return String(value).trim().replace(/\s+/g, '_');   // o C++ separa por espaço
        });
    }

    // ------------------------------------------------------------------ desenho

    function list(id, html, empty) {
        const el = $(id), top = el.scrollTop;
        el.innerHTML = html || `<p>${empty}</p>`;
        el.scrollTop = top;
    }

    const search = id => $(id).value.trim().toLowerCase();
    const matches = (q, ...texts) => !q || texts.some(t => String(t).toLowerCase().includes(q));

    function drawHeroes() {
        $('heroes').innerHTML = HEROES.map(id => {
            const h = heroState(id), shard = SHARDS[id];
            const face = shard ? `<img class="shard" src="${IMG}shard_${shard}.png" alt=""><img class="face" src="${IMG}${id.toLowerCase()}.png" alt="">`
                : `<img class="portrait" src="images/${id.toLowerCase()}.png" alt="">`;
            const where = !h.avail ? 'Saiu da história' : !h.active ? 'No banco' : '';
            return `<button data-hero-id="${id}" class="${page === 'hero' && id === hero ? 'on' : ''}${h.in ? '' : ' out'}">${face}<span class="name">${id}</span>${
                h.in ? `<span class="lv">Lv<b>${h.lv}</b></span><span class="hp">${where ? `<em>${where}</em>` : ''}<b>${h.hp}</b><s>/ ${h.maxhp}</s></span>
                <span class="track"><u style="width:${h.maxhp ? Math.min(100, h.hp / h.maxhp * 100) : 0}%"></u></span>` : '<span class="hp"><em>Fora do grupo</em></span>'}</button>`;
        }).join('');
        all('[data-name]').forEach(el => { el.textContent = hero; });
    }

    function drawEnemies() {
        const q = search('enemyq');
        list('enemies', cat.enemies.filter(e => matches(q, e[0], e[1])).map(e =>
            `<button data-enemy="${esc(e[0])}"><b>${esc(enemyName(e[0]))}</b>${e[2] ? '<em>chefe</em>' : ''}<small>${esc(e[0])}</small></button>`).join(''),
            'Nenhum inimigo com esse nome.');
        $('lineup').innerHTML = lineup.map((k, i) => `<button data-drop="${i}" title="Tirar">${esc(enemyName(k))}<i>&times;</i></button>`).join('')
            + (lineup.length ? '' : '<p>Escolha na lista ao lado. Clicar de novo põe mais um.</p>');
        section().querySelector('[data-act="fight"]').disabled = !lineup.length;
    }

    const plus = n => (n > 0 ? '+' : '') + n;

    function gearText(g) {
        const nums = STATS.filter(s => g.stats[s]).map(s => `${s} ${plus(g.stats[s])}`).join('  ');
        return nums || g.desc || '';
    }

    function drawEquip() {
        const h = heroState(hero);
        $('slots').innerHTML = SLOTS.map((name, i) => {
            const id = i === RASERU ? h.rs : h.equip[i], g = i === RASERU ? null : gearById(id);
            const text = i === RASERU ? (h.rs ? 'Level ' + h.rs : '') : g ? g.name : id;
            const off = i === RASERU ? `party.raseru ${hero} 0` : `equip.off ${hero} ${i}`;
            return `<div class="${i === slot ? 'on' : ''}"><button data-slot="${i}"><small>${name}</small><b class="${text ? '' : 'none'}">${esc(text || 'vazio')}</b></button>${
                text ? `<button data-cmd="${off}" title="Tirar">&times;</button>` : ''}</div>`;
        }).join('');

        $('gearq').style.display = slot === RASERU ? 'none' : '';
        $('geartitle').textContent = SLOTS[slot];
        if (slot === RASERU) {
            list('gear', Array.from({ length: 11 }, (_, n) => `<button data-cmd="party.raseru ${hero} ${n}" class="${n === h.rs ? 'on' : ''}">
                <b>${n ? 'Level ' + n : 'Sem o Ra-Seru'}</b>${n === h.rs ? '<em>agora</em>' : ''}</button>`).join(''));
        } else {
            const kind = Math.min(slot, 4), q = search('gearq');
            const fits = cat.gear.filter(g => g.slot === kind && (!g.who || g.who.includes(hero)));
            list('gear', fits.filter(g => matches(q, g.id, g.name, g.desc)).map(g => {
                const on = h.equip[slot] === g.id;
                return `<button data-cmd="equip.set ${hero} ${esc(g.id)} ${slot}" class="${on ? 'on' : ''}"><b>${esc(g.name)}</b>${
                    on ? '<em>equipado</em>' : ''}${g.nomesh && g.nomesh.includes(hero) ? '<em class="warn">sem modelo na luta</em>' : ''}<small>${esc(gearText(g))}</small></button>`;
            }).join(''), fits.length ? 'Nenhum equipamento com esse nome.' : `${hero} não tem equipamento para este lugar.`);
        }

        $('tryout').innerHTML = h.active
            ? '<button class="dv-blade" data-cmd="battle.start gimard 1 1 none">Ver na luta</button><p>Contra um Gimard level 1</p>'
            : `<button class="dv-blade" data-cmd="party.active ${hero} 1">Pôr na luta</button><p>${hero} está no banco</p>`;
        drawStats(h);
    }

    function drawStats(h) {
        const grid = $('base');
        if (!grid.children.length) {
            grid.innerHTML = STATS.concat('AP').map(s => `<label><i>${s}</i><input type="number" min="0" data-stat="${s}"><b></b></label>`).join('');
        }
        grid.querySelectorAll('input').forEach(el => {
            const [base, now] = el.dataset.stat === 'AP' ? [h.ap || 0, h.ap || 0] : h.stats[el.dataset.stat] || [0, 0];
            if (el !== document.activeElement) el.value = base;
            el.nextSibling.textContent = now === base ? '' : now;
            el.nextSibling.className = now < base ? 'less' : '';
        });
    }

    function drawRoster() {
        const pair = (on, yes, no, a, b) => `<div class="dv-seg"><button data-cmd="${a}" class="${on ? 'on' : ''}">${yes}</button><button data-cmd="${b}" class="${on ? '' : 'on'}">${no}</button></div>`;
        $('roster').innerHTML = HEROES.map(id => {
            const h = heroState(id);
            if (!h.in) return `<div><b>${id}</b><button class="dv-btn" data-cmd="party.recruit ${id}">Colocar no grupo</button></div>`;
            return `<div><b>${id}</b>${pair(h.active, 'Na luta', 'No banco', `party.active ${id} 1`, `party.active ${id} 0`)
                }${pair(h.avail, 'Na história', 'Saiu', `party.available ${id} 1`, `party.available ${id} 0`)
                }<button class="dv-btn" data-cmd="party.lead ${id}">Controlar no mapa</button><button class="dv-btn bad" data-cmd="party.unrecruit ${id}">Apagar do grupo</button></div>`;
        }).join('');
    }

    function drawItems() {
        const q = search('itemq'), n = segValue('qty');
        $('gold').textContent = String(st.gold || 0).replace(/\B(?=(\d{3})+$)/g, '.');
        list('items', cat.items.filter(i => matches(q, i[0], i[1], CATS[i[2]])).map(i => {
            const have = st.inv[i[0]] || 0;
            return `<div><b>${esc(i[1])}</b><small>${esc(CATS[i[2]])}</small><span>${have ? 'tem ' + have : ''}</span>
                <button class="dv-btn" data-cmd="item.remove ${esc(i[0])} ${Math.min(n, have)}" ${have ? '' : 'disabled'}>&minus;${n}</button><button class="dv-btn" data-cmd="item.add ${esc(i[0])} ${n}">+${n}</button></div>`;
        }).join(''), 'Nenhum item com esse nome.');
    }

    const DRAW = { hero: drawEquip, party: drawRoster, battle: drawEnemies, items: drawItems };

    function draw() {
        drawHeroes();
        all('#dev-nav button').forEach(b => b.classList.toggle('on', b.dataset.go === page));
        all('.dv-page').forEach(p => p.classList.toggle('on', p.dataset.page === page));
        all('[data-is]').forEach(b => {
            const [key, value] = b.dataset.is.split(':');
            b.classList.toggle('on', String(st[key]) === value);
        });
        // Fora do grupo, só há uma coisa a fazer com ele
        const absent = page === 'hero' && !heroState(hero).in;
        $('sheet').classList.toggle('absent', absent);
        $('absent').innerHTML = absent ? `<h3>${hero} não está no grupo</h3><button class="dv-blade" data-cmd="party.recruit ${hero}">Colocar no grupo</button>` : '';
        if (!absent && DRAW[page]) DRAW[page]();
    }

    // ------------------------------------------------------------------ cliques (uma vez só: o documento sobrevive entre PIEs)

    const ACTS = {
        close: () => api.close(),
        clear: () => { $('out').textContent = ''; },
        console: () => showConsole(!$('console').classList.contains('open')),
        fight: () => send(`battle.start ${lineup.join(',')} 1 ${Math.max(1, parseInt($('elevel').value, 10) || 1)} ${segValue('adv')} ${$('etrans').value}`)
    };

    function click(e) {
        const b = e.target.closest('button');
        if (!b || b.disabled) return;
        const d = b.dataset;
        if (d.act) return ACTS[d.act]();
        if (d.show !== undefined) showConsole(true);
        if (d.cmd) return send(d.cmd);
        if (d.tpl) return send(fill(d.tpl));

        if (d.go) { page = d.go; showConsole(false); }
        else if (d.heroId) { page = 'hero'; hero = d.heroId; showConsole(false); }
        else if (d.slot) { slot = +d.slot; $('gearq').value = ''; $('gear').scrollTop = 0; }
        else if (d.enemy) { if (lineup.length < MAX_ENEMIES) lineup.push(d.enemy); }
        else if (d.drop) lineup.splice(+d.drop, 1);
        else if (d.val) b.parentNode.querySelectorAll('button').forEach(x => x.classList.toggle('on', x === b));
        else return;
        draw();
    }

    function wire() {
        if (wired) return;
        wired = true;
        section().addEventListener('click', click);
        ['enemyq', 'gearq', 'itemq'].forEach(id => { $(id).oninput = () => { draw(); }; });
        $('base').addEventListener('change', e => send(`party.stat ${hero} ${e.target.dataset.stat} ${parseInt(e.target.value, 10) || 0}`));

        const cmd = $('cmd');
        cmd.onkeydown = e => {
            if (e.key === 'Enter') {
                send(cmd.value.trim());
                cmd.value = '';
            } else if (e.key === 'ArrowUp' || e.key === 'ArrowDown') {
                historyPos = Math.max(0, Math.min(history.length, historyPos + (e.key === 'ArrowUp' ? -1 : 1)));
                cmd.value = history[historyPos] || '';
            }
            // Esc cai no dispatcher global (99_boot) e fecha a tela
        };
    }

    // ------------------------------------------------------------------ API pública (C++ e dispatcher de input)

    const api = {
        open() {
            if (!UIState.canOpen('dev')) {
                log(`JRPGDev.open ignorado: estado atual '${UIState.get()}' não permite.`);
                return;
            }
            if (typeof updateUIScaleFactor === 'function') updateUIScaleFactor();
            wire();
            section().classList.add('active');
            UIState.set('dev_open');
            showConsole(false);
            draw();

            // O dev menu é ferramenta de mouse: garante o ponteiro visível.
            if (window.InputMode) InputMode.useMouse();
            // Abrir de uma página quase-vazia pode perder o frame no Ultralight.
            if (typeof kickUIRepaint === 'function') kickUIRepaint();
        },

        catalog(c) {
            cat = Object.assign(cat, c);
            cat.enemies.sort((a, b) => a[1] < b[1] ? -1 : a[1] > b[1] ? 1 : a[0] < b[0] ? -1 : 1);
            $('shop').innerHTML = cat.shops.map(s => `<option value="${esc(s[0])}">${esc(s[1])}</option>`).join('');
            draw();
        },

        state(s) {
            st = Object.assign(st, s);
            draw();
        },

        /** O C++ devolveu a saída de um comando. */
        result(text) {
            const t = String(text === undefined ? '' : text).trim();
            write(t);
            $('last').textContent = t.split('\n')[0];
        },

        close() {
            section().classList.remove('active');
            UIState.set('hud_only');

            const bridge = getBridge();
            if (bridge && typeof bridge.closemenu === 'function') bridge.closemenu();
            if (typeof kickUIRepaint === 'function') kickUIRepaint();
        },

        /** Esconde sem falar com o C++ — usado quando outra tela assume. */
        forceCloseIfVisible() {
            if (section()) section().classList.remove('active');
        },

        handleInput(action) {
            if (action === 'cancel') { api.close(); return; }
            // Esquerda / direita trocam de aba, menos com um campo em uso (ali a seta é do campo)
            const at = document.activeElement;
            if ((action !== 'left' && action !== 'right') || (at && /INPUT|SELECT/.test(at.tagName))) return;
            const tabs = HEROES.concat(Array.from(all('#dev-nav button'), b => b.dataset.go));
            const next = tabs[(tabs.indexOf(page === 'hero' ? hero : page) + (action === 'left' ? -1 : 1) + tabs.length) % tabs.length];
            if (HEROES.includes(next)) { page = 'hero'; hero = next; } else page = next;
            draw();
        },

        reset() {
            if (!section()) return;
            section().classList.remove('active');
            $('out').textContent = '';
            $('last').textContent = '';
            history.length = 0;
            historyPos = -1;
        }
    };

    return api;
})();


// ============================================================
// JRPGDemo — TESTE NO NAVEGADOR (sem o Unreal)
//
// O dev menu acima nao funciona fora do jogo: os botoes dele so montam uma
// linha de comando e mandam para bridge.ondevcommand, que e do C++. Fora do
// jogo nao ha ponte, entao nada acontece.
//
// Estes atalhos montam o payload e chamam a tela direto. No console:
//
//     JRPGDemo.party()      // tela de Party com 4 personagens
//     JRPGDemo.party(1)     // so o Vahn
//     JRPGDemo.menu(3)      // menu de pausa com 3 cards de status
//     JRPGDemo.dev()        // abre o dev menu (visual; os botoes ficam mudos)
// ============================================================

window.JRPGDemo = (function () {

    // Fichas de exemplo, na ordem do roster.
    const FICHAS = [
        { id:'Vahn',  name:'Vahn',  portrait:'vahn',  lv:24, hp:1180, maxhp:1402,
          mp:180, maxmp:232, ap:48, maxap:100,
          atk:122, udf:106, ldf:104, spd:120, int:112, agl:143,
          active:true,  available:true,  dead:false },
        { id:'Noa',   name:'Noa',   portrait:'noa',   lv:22, hp:0,    maxhp:1180,
          mp:90,  maxmp:170, ap:12, maxap:100,
          atk:104, udf:92,  ldf:99,  spd:148, int:88,  agl:158,
          active:true,  available:true,  dead:true },
        { id:'Gala',  name:'Gala',  portrait:'gala',  lv:20, hp:1290, maxhp:1290,
          mp:210, maxmp:240, ap:0,  maxap:100,
          atk:130, udf:130, ldf:110, spd:96,  int:120, agl:118,
          active:false, available:true,  dead:false },
        { id:'Terra', name:'Terra', portrait:'terra', lv:18, hp:900,  maxhp:900,
          mp:230, maxmp:230, ap:0,  maxap:100,
          atk:96,  udf:70,  ldf:64,  spd:130, int:80,  agl:214,
          active:false, available:false, dead:false }
    ];

    function fatiar(quantos) {
        const n = Math.max(1, Math.min(FICHAS.length, quantos || FICHAS.length));
        // copia, para mexer no console nao sujar as fichas de origem
        return JSON.parse(JSON.stringify(FICHAS.slice(0, n)));
    }

    return {
        /** Abre a tela de Party com N personagens (default: todos). */
        party(quantos, max) {
            UIState.set('menu_open');       // a Party so abre a partir do menu
            JRPGParty.open({ max: max || 3, members: fatiar(quantos) });
            return 'JRPGParty.open() chamado';
        },

        /** Abre o menu de pausa com N cards de status. */
        menu(quantos) {
            UIState.set('hud_only');
            JRPGSetParty(fatiar(quantos).map(m => ({
                id: m.id, name: m.name, portrait: m.portrait, lv: m.lv,
                hp: m.hp, maxhp: m.maxhp, mp: m.mp, maxmp: m.maxmp,
                ap: m.ap, maxap: m.maxap
            })));
            JRPGUI.openMenu();
            updateGoldTime(4820, 8047);
            return 'JRPGUI.openMenu() chamado';
        },

        /** Abre a tela de Itens com um inventario de exemplo. */
        items(gold) {
            UIState.set('menu_open');       // a tela so abre a partir do menu
            JRPGItems.open({
                gold: (gold === undefined) ? 4820 : gold,
                items: [
                    { id:'healing_leaf', name:'Healing Leaf', cat:'consumable', qty:12, ord:9,
                      price:20, desc:'Uma folha comum que fecha ferimentos leves.',
                      healhp:100, healmp:0, healap:false, cure:false, revive:false, all:false,
                      atk:0, udf:0, ldf:0, effect:'', effectvalue:0, status:'', element:'',
                      art:'', summon:'', key:false, candiscard:true },
                    { id:'magic_leaf', name:'Magic Leaf', cat:'consumable', qty:5, ord:14,
                      price:60, desc:'Restaura a energia magica.',
                      healhp:0, healmp:50, healap:false, cure:false, revive:false, all:false,
                      atk:0, udf:0, ldf:0, effect:'', effectvalue:0, status:'', element:'',
                      art:'', summon:'', key:false, candiscard:true },
                    { id:'revival_ring', name:'Revival Ring', cat:'accessory', qty:1, ord:22,
                      price:9000, desc:'Traz o portador de volta uma unica vez.',
                      healhp:0, healmp:0, healap:false, cure:false, revive:false, all:false,
                      atk:0, udf:0, ldf:0, effect:'revive_once', effectvalue:0, status:'',
                      element:'', art:'', summon:'', key:false, candiscard:true },
                    { id:'power_ring', name:'Power Ring', cat:'accessory', qty:1, ord:7,
                      price:6000, desc:'O poder corre pelo braco de quem usa.',
                      healhp:0, healmp:0, healap:false, cure:false, revive:false, all:false,
                      atk:0, udf:0, ldf:0, effect:'attack_pct', effectvalue:20, status:'',
                      element:'', art:'', summon:'', key:false, candiscard:true },
                    { id:'silent_bell', name:'Silent Bell', cat:'accessory', qty:1, ord:3,
                      price:4000, desc:'Os monstros parecem nao notar voce.',
                      healhp:0, healmp:0, healap:false, cure:false, revive:false, all:false,
                      atk:0, udf:0, ldf:0, effect:'encounter_pct', effectvalue:50, status:'',
                      element:'', art:'', summon:'', key:false, candiscard:true },
                    { id:'battle_axe', name:'Battle Axe', cat:'weapon', qty:1, ord:18,
                      price:3200, desc:'Pesado, lento, e resolve.',
                      healhp:0, healmp:0, healap:false, cure:false, revive:false, all:false,
                      atk:98, udf:0, ldf:0, effect:'', effectvalue:0, status:'', element:'',
                      art:'', summon:'', key:false, candiscard:true },
                    { id:'iron_armor', name:'Iron Armor', cat:'armor', qty:1, ord:11,
                      price:2400, desc:'Protecao honesta, sem firulas.',
                      healhp:0, healmp:0, healap:false, cure:false, revive:false, all:false,
                      atk:0, udf:34, ldf:28, effect:'', effectvalue:0, status:'', element:'',
                      art:'', summon:'', key:false, candiscard:true },
                    { id:'tornado_flame', name:'Tornado Flame', cat:'artbook', qty:1, ord:20,
                      price:1500, desc:'Ensina uma Art de fogo.',
                      healhp:0, healmp:0, healap:false, cure:false, revive:false, all:false,
                      atk:0, udf:0, ldf:0, effect:'', effectvalue:0, status:'', element:'',
                      art:'Tornado Flame', summon:'', key:false, candiscard:false },
                    { id:'platinum_card', name:'Platinum Card', cat:'key', qty:1, ord:25,
                      price:0, desc:'Abre a prateleira de tras das lojas.',
                      healhp:0, healmp:0, healap:false, cure:false, revive:false, all:false,
                      atk:0, udf:0, ldf:0, effect:'', effectvalue:0, status:'', element:'',
                      art:'', summon:'', key:true, candiscard:false }
                ]
            });
            return 'JRPGItems.open() chamado';
        },

        /** Abre o dev menu (o layout funciona; os comandos precisam do C++). */
        dev() {
            UIState.set('hud_only');
            JRPGDev.open();
            JRPGDev.result('Sem ligação com o jogo: os botões não executam nada aqui.');
            return 'JRPGDev.open() chamado';
        },

        /** As fichas de exemplo, se voce quiser editar antes de abrir. */
        fichas: FICHAS
    };
})();
