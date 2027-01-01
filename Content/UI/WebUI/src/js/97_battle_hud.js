// 97_battle_hud.js — HUD DA LUTA (camada por cima da luta, v2)
//
// Só DESENHA o que o C++ manda, já pronto: nada de regra aqui. Vale em qualquer estado da UI (não passa pelo UIState).
// A única fala com a ponte é a da tela de resultados (o fim da contagem e o "pular"), pelo bridge.onbattleinput do menu da luta.
//
// C++ -> JS (UWebUISubsystem::CallBattleHUD)
//   JRPGBattleHUD.intro({ groups: [{ name: 'Killer Bee * 3', x: 0.42, el, lv, boss }], line: 'Ambushed!' })
//       os nomes da abertura: uma placa por grupo, centrada em x (fração da largura da tela, onde o grupo está), e a linha de
//       formação ('' = nenhuma). As placas que se encostam são afastadas igualmente, como o original faz. Com boss, a abertura é
//       a de cinema (as tarjas e o nome enorme).
//   JRPGBattleHUD.introBars()    só as tarjas, no começo da varredura da câmera contra um boss (o intro põe o nome depois)
//   JRPGBattleHUD.introHide()
//   JRPGBattleHUD.hp({ slot, name, hp, maxhp, from, mp, maxmp, ap, maxap, gained })
//       o card do herói que apanha, no canto direito; from = o HP de antes do golpe. gained = o AP ganho apanhando nesta ação.
//   JRPGBattleHUD.foe({ slot, name, lv, hp, maxhp, el, capture, boss })
//       o inimigo que apanha: a placa no canto; com boss, a barra grande no topo (sem número).
//   JRPGBattleHUD.numbers([{ id, value, x, y, h }])
//       todos os números de golpe no ar, a cada quadro (o que não vem na lista some, cortado ao meio): x = o meio e y = o topo, em
//       frações da tela (h, a altura do original, não é usada: o tamanho é o da fonte). Cada id novo também soma no contador fixo HIT / TOTAL.
//   JRPGBattleHUD.summary({ hits, damage })
//       o fim da ação: o contador fica com estes valores até o combatHide.
//   JRPGBattleHUD.art({ name } | { banner: 'new'|'hyper'|'super'|'miracle' } | null)
//       a legenda do clip de quem age: o nome da Art, ou o banner "... ARTS!!" do dash especial; null tira
//   JRPGBattleHUD.combatHide()   o card, a placa, a barra do boss e o contador somem (os números são do numbers)
//   JRPGBattleHUD.results({ split: true, gold: 120, exp, sounds: { tick, levelUp }, cards: [{ name, lvBefore, lvAfter, expBefore, expFrom,
//                           gained, thresholds: [..], hp, maxHpBefore, maxHpAfter, mp, maxMpBefore, maxMpAfter }] })
//       a tela de resultados da vitória (UJRPGBattleSceneSubsystem::StartVictoryResults): um card por coluna, da esquerda para a
//       direita (com split, as colunas casam com as vistas da tela dividida). Um herói por vez: depois de START_DELAY_MS, o EXP
//       ganho desce enquanto o "Next" desce e o total sobe, com o "tic" do contador (sounds.tick, o caminho do asset); passando do
//       próximo level, "Level up! +N" (sounds.levelUp) e o Next recomeça.
//       thresholds = o EXP total de cada level a partir do de agora + 1 (vazio no teto); expFrom = o do level de agora (sem ele a
//       barra começa vazia). exp = o EXP da luta (sem ele, a soma dos cards). O Gold conta junto com o primeiro card.
//   JRPGBattleHUD.resultsHide()
//   JRPGBattleHUD.reset()       tudo some (troca de mapa, reload)
//
// JS -> C++ (bridge.onbattleinput, com a UI em 'battle_open' sem a seção do menu: UWebUISubsystem::OpenBattleUI(false))
//   'results_done'   a contagem do último card acabou (o C++ espera um pouco e sai da luta)
//   'results_skip'   o "pular" (confirmar, cancelar ou o clique): tudo vai para o final e a luta sai já
// Confirmar / cancelar chegam por JRPGBattle.handleInput, que repassa a resultsInput enquanto a tela está de pé.

window.JRPGBattleHUD = (function () {

    const K = BattleKit, el = K.el, esc = K.esc;

    // O original: separa dois rótulos que ficam a menos de 20 px (de 320) e prende cada um a 6 px da borda; aqui, no canvas de 1920
    const MIN_GAP = 40;
    const EDGE = 36;
    const STAGE_W = 1920;
    const STAGE_H = 1080;

    // A tela de resultados: quanto dura a contagem de um card (ms, pelo EXP ganho), a pausa do level up e entre os cards
    const COUNT_MIN_MS = 700;
    const COUNT_MAX_MS = 1600;
    const LEVELUP_PAUSE_MS = 1100;
    const BETWEEN_CARDS_MS = 350;
    const GOLD_MS = 800;
    /** A espera depois de a tela dividir (a câmera trocar), antes do primeiro card começar a contar. */
    const START_DELAY_MS = 1100;
    /** O "tic" do contador: no máximo um a cada tanto, enquanto um número anda. */
    const TICK_EVERY_MS = 55;

    /** A altura do dígito no CSS (.bh-digit) */
    /** Um número de golpe: a batida da entrada, o atraso por dígito, o corte da saída e quanto ele fica no ar (os 37 quadros do C++). */
    const SLAM_MS = 190, DIGIT_STEP_MS = 28, CUT_MS = 210, NUMBER_LIFE_MS = 617;
    /** Os lugares para onde os números voam (px do canvas): o primeiro livre. Uma rajada não empilha. */
    const PLACES = [[0, 0], [215, 14], [-215, 14], [0, 112], [215, 126], [-215, 126]];
    /** Sem golpe novo e sem o summary (o dano de veneno não tem), o contador some sozinho. Passa do clip de Art mais longo. */
    const COUNT_IDLE_MS = 12000;

    /** O som do banner das Arts: um asset do projeto do jogo (a batida cai no HIT do 95_battle_banner.js). */
    const BANNER_SOUND = '/Game/Legaia/Battle/Party/Sounds/UI_Art_Banner.UI_Art_Banner';

    /** Uma fração da tela para o canvas 1920x1080 (o canvas é centrado e escalado por --scale-factor). */
    function toStage(fraction, windowSize, stageSize) {
        // O updateUIScaleFactor (00_core.js) põe o valor inline no <html>
        const scale = parseFloat(document.documentElement.style.getPropertyValue('--scale-factor')) || 1;
        const size = windowSize || stageSize;
        const stageStart = (size - stageSize * scale) / 2;
        return (fraction * size - stageStart) / scale;
    }

    function screenFractionToStage(fraction) {
        return toStage(fraction, window.innerWidth, STAGE_W);
    }

    function clamp(v, lo, hi) {
        return Math.min(Math.max(v, lo), hi);
    }

    /** O passo de relaxamento do original: separa os pares que se encostam até uma passada não mexer em nada. */
    function relax(items) {
        for (let pass = 0; pass < 32; pass++) {
            let moved = false;
            items.sort((a, b) => a.left - b.left);
            for (let i = 0; i + 1 < items.length; i++) {
                const a = items[i], b = items[i + 1];
                const gap = b.left - (a.left + a.width);
                if (gap < MIN_GAP) {
                    const push = (MIN_GAP - gap) / 2;
                    a.left -= push;
                    b.left += push;
                    moved = true;
                }
            }
            for (const it of items) {
                const clamped = Math.min(Math.max(it.left, EDGE), STAGE_W - EDGE - it.width);
                if (clamped !== it.left) {
                    it.left = clamped;
                    moved = true;
                }
            }
            if (!moved) break;
        }
    }

    function repaint() {
        if (typeof kickUIRepaint === 'function') kickUIRepaint();
    }

    // ------------------------------------------------------------------
    // A luta em curso: quem apanha, o contador HIT / TOTAL e os números de golpe
    // ------------------------------------------------------------------

    /** Quem está no canto: { key, hp }, e o boss na barra do topo. null = ninguém. */
    let corner = null, boss = null;
    let count = { hits: 0, total: 0, closed: false };
    let countTimer = null, banner = null;
    /** Os números de golpe na tela: id -> o elemento. */
    let numberNodes = {};

    /** Põe o HP novo na barra (o rastro do CSS desce depois) e treme a caixa. */
    function strike(box, hp, maxhp) {
        const s = box.querySelector('.stat.hp'), n = s.querySelector('.n b');
        s.className = 'stat hp' + K.low(hp, maxhp);
        s.style.setProperty('--v', K.ratio(hp, maxhp));
        if (n) n.textContent = hp;                             // o boss não mostra número: a vida dele é só estimativa
        box.animate([[-13, 5], [10, -4], [-7, 2], [4, 0], [0, 0]].map(([x, y]) => ({ transform: `translate(${x}px, ${y}px)` })), { duration: 230 });
    }

    function drawCount() {
        const box = el('bh-count');
        box.classList.toggle('alone', !corner);
        box.classList.remove('off');
        K.set(box, count.hits ? `<div><i>HIT</i><span>${K.digits(count.hits)}</span></div><div class="total"><i>TOTAL</i><span>${K.digits(count.total)}</span></div>` : '');
    }

    /** Um número de golpe novo no ar. */
    function hit(value) {
        if (count.closed) return;                              // depois do resumo, o que aparece não é golpe da ação
        count.hits++;
        count.total += value | 0;
        drawCount();
        el('bh-count').querySelectorAll('div > span').forEach(n => n.animate([{ transform: 'scale(1.25)' }, { transform: 'none' }], { duration: 170, easing: 'ease-out' }));
        clearTimeout(countTimer);
        countTimer = setTimeout(clearCount, COUNT_IDLE_MS);
    }

    function showNumber(box, value) {
        const node = document.createElement('div'), run = document.createElement('div');
        node.className = 'bh-number';
        run.className = 'run';
        run.innerHTML = K.digits(value);
        node.appendChild(run);
        box.appendChild(node);
        node.half = run.offsetWidth / 2;
        node.born = performance.now();
        const live = Object.values(numberNodes).sort((a, b) => a.born - b.born);
        const place = PLACES.findIndex((_, i) => !live.some(n => n.place === i));
        node.place = place < 0 ? live[0].place : place;        // tudo ocupado: o lugar do mais antigo, que some primeiro
        [...run.children].forEach((d, i) => d.animate(
            [{ transform: 'translate(0, -34px) scale(1.6)', opacity: .4 }, { transform: 'translate(0, 5px) scale(.88)', opacity: 1, offset: .55 }, { transform: 'none', opacity: 1 }],
            { duration: SLAM_MS, delay: i * DIGIT_STEP_MS, easing: 'ease-out', fill: 'backwards' }));
        return node;
    }

    /** A saída: uma lâmina passa e as duas metades escorregam. */
    function cutNumber(node) {
        const go = (sel, x, y) => node.querySelectorAll(sel).forEach(n => n.animate([{ transform: 'none', opacity: 1 }, { transform: `translate(${x}px, ${y}px)`, opacity: 0 }], { duration: CUT_MS, easing: 'ease-in', fill: 'forwards' }));
        go('.dg-b', 34, -16);
        go('.dg-c', -34, 16);
        node.querySelectorAll('.dg-a').forEach(n => { n.style.opacity = 0; });
        setTimeout(() => { node.remove(); repaint(); }, CUT_MS);
    }

    function clearCount() {
        clearTimeout(countTimer);
        count = { hits: 0, total: 0, closed: false };
        el('bh-count').classList.add('off');                   // sai apagando; o próximo golpe o redesenha
        repaint();
    }

    // ------------------------------------------------------------------
    // A tela de resultados da vitória
    // ------------------------------------------------------------------

    /** O estado da tela de pé (null fechada). */
    let rs = null;

    function setText(card, sel, value) {
        const n = card.el.querySelector(sel);
        if (n) n.textContent = String(value);
    }

    /** Um som da tela (o caminho do asset que o C++ mandou; vazio = mudo). */
    function play(path) {
        if (path && typeof playSound === 'function') playSound(path);
    }

    /** Um "tic" do contador, no máximo um a cada TICK_EVERY_MS. */
    function tick(ts) {
        if (!rs || ts - rs.lastTick < TICK_EVERY_MS) return;
        rs.lastTick = ts;
        play(rs.sounds.tick);
    }

    /** O card com shown pontos do EXP ganho já passados para o total. */
    function drawCard(card, shown) {
        const c = card.data, exp = c.expBefore + shown, th = c.thresholds || [], to = th[card.step];
        const from = card.step > 0 ? th[card.step - 1] : c.expFrom === undefined ? c.expBefore : c.expFrom;
        setText(card, '.xp .n b', '+' + Math.max(c.gained - shown, 0));
        setText(card, '.sum', exp);
        setText(card, '.next', to === undefined ? '—' : Math.max(to - exp, 0));
        setText(card, '.lv b', card.lv);
        card.el.querySelector('.xp .fill').style.width = `calc((100% - 4px) * ${to === undefined ? 1 : K.ratio(exp - from, to - from)})`;
    }

    /** O HP / MP máximos de depois (o C++ só manda o de antes e o final). */
    function drawMax(card) {
        const c = card.data;
        [['hp', c.hp, c.maxHpAfter], ['mp', c.mp, c.maxMpAfter]].forEach(([k, cur, max]) => {
            const s = card.el.querySelector('.stat.' + k);
            s.style.setProperty('--v', K.ratio(cur, max));
            s.querySelector('s').textContent = `/ ${max}`;
        });
    }

    function levelUp(card) {
        card.lv += 1;
        card.step += 1;
        if (card.lv >= card.data.lvAfter) drawMax(card);
        card.el.classList.add('up');
        setText(card, '.lvup b', '+' + (card.lv - card.data.lvBefore));
        // o ouro enche o card de baixo para cima, o texto sobe junto; depois o ouro apaga e o card fica em bronze
        card.el.querySelector('.flood').animate([{ height: '0%', opacity: 1 }, { height: '100%', opacity: 1, offset: .4 }, { height: '100%', opacity: 1, offset: .62 }, { height: '100%', opacity: 0 }], { duration: 1150, easing: 'ease-out' });
        card.el.querySelector('.lvup').animate([{ transform: 'translateY(190px) scale(.8)', opacity: 0 }, { transform: 'translateY(60px) scale(1)', opacity: 1, offset: .35 }, { transform: 'translateY(-12px) scale(1.08)', opacity: 1, offset: .7 }, { transform: 'none', opacity: 1 }], { duration: 700, easing: 'ease-out' });
        play(rs.sounds.levelUp);
    }

    function runGold() {
        if (!rs) return;
        const target = rs.gold;
        let t0 = null;
        const frame = (ts) => {
            if (!rs || rs.skipped) return;
            if (t0 === null) t0 = ts;
            const p = Math.min((ts - t0) / GOLD_MS, 1);
            const node = rs.root.querySelector('.gold b');
            if (node) node.textContent = '+' + Math.floor(target * p);
            if (p < 1) {
                if (target > 0) tick(ts);
                requestAnimationFrame(frame);
            }
        };
        requestAnimationFrame(frame);
    }

    function runCard(index) {
        if (!rs || rs.skipped) return;
        if (index >= rs.cards.length) {
            finishCount();
            return;
        }
        const card = rs.cards[index];
        const c = card.data;
        const th = c.thresholds || [];
        card.el.classList.add('now');
        const duration = c.gained > 0 ? Math.min(Math.max(COUNT_MIN_MS + c.gained * 2, COUNT_MIN_MS), COUNT_MAX_MS) : 300;
        let t0 = null;
        const frame = (ts) => {
            if (!rs || rs.skipped) return;
            if (t0 === null) t0 = ts;
            const p = Math.min((ts - t0) / duration, 1);
            const shown = Math.floor(c.gained * p);
            // Passou do próximo level: para no número dele, Level up! e segue depois da pausa
            if (card.lv < c.lvAfter && card.step < th.length && c.expBefore + shown >= th[card.step]) {
                levelUp(card);
                // O número do level que acabou de passar; o Next já mede até o seguinte
                drawCard(card, Math.min(th[card.step - 1] - c.expBefore, c.gained));
                rs.timer = setTimeout(() => {
                    t0 += LEVELUP_PAUSE_MS;
                    requestAnimationFrame(frame);
                }, LEVELUP_PAUSE_MS);
                return;
            }
            drawCard(card, shown);
            if (p < 1) {
                if (c.gained > 0) tick(ts);
                requestAnimationFrame(frame);
                return;
            }
            card.el.classList.remove('now');
            rs.timer = setTimeout(() => runCard(index + 1), BETWEEN_CARDS_MS);
        };
        requestAnimationFrame(frame);
    }

    function finishCount() {
        if (!rs || rs.finished) return;
        rs.finished = true;
        K.send('results_done');
        repaint();
    }

    /** Tudo no final de uma vez (o "pular"). */
    function jumpToEnd() {
        rs.cards.forEach((card) => {
            const c = card.data;
            card.step += c.lvAfter - card.lv;
            card.lv = c.lvAfter;
            if (c.lvAfter > c.lvBefore) {
                card.el.classList.add('up');
                setText(card, '.lvup b', '+' + (c.lvAfter - c.lvBefore));
            }
            drawMax(card);
            drawCard(card, c.gained);
            card.el.classList.remove('now');
        });
        rs.root.querySelector('.gold b').textContent = '+' + rs.gold;
    }

    function skip() {
        if (!rs || rs.skipped) return;
        rs.skipped = true;
        if (rs.timer) clearTimeout(rs.timer);
        jumpToEnd();
        K.send('results_skip');
        repaint();
    }

    const cardHtml = (c, i) => `<div class="shade"></div><div class="foot-zoom"><div class="plate rs" style="animation-delay:${.3 + i * .09}s">` +
        `<img class="bg" src="${K.IMG}plate.png"><img class="bg bronze" src="${K.IMG}plate_bronze.png"><div class="flood"><img src="${K.IMG}plate_gold.png"></div>` +
        `<div class="body"><div class="who"><span class="name">${esc(c.name)}</span>${K.lv(c.lvBefore)}</div>` +
        K.stat('hp', c.hp, c.maxHpBefore, K.low(c.hp, c.maxHpBefore)) + K.stat('mp', c.mp, c.maxMpBefore) + '</div>' +
        '<div class="xp"><div class="n"><i>EXP</i><b></b></div><div class="track"><div class="fill"></div></div>' +
        '<div class="sub"><span>Next<b class="next"></b></span><span>Total<b class="sum"></b></span></div></div>' +
        '<div class="lvup">Level up! <b></b></div></div></div>';

    // ------------------------------------------------------------------
    // API pública
    // ------------------------------------------------------------------

    let introTimer = null;

    const api = {
        numbers(list) {
            const box = el('bh-numbers');
            if (!box) return;
            const kept = {};
            let changed = false;
            const left = toStage(0, window.innerWidth, STAGE_W);
            const right = toStage(1, window.innerWidth, STAGE_W);
            list.forEach((n) => {
                let node = numberNodes[n.id];
                if (!node) {
                    node = showNumber(box, n.value);
                    numberNodes[n.id] = node;                  // já ocupa o lugar para os outros desta mesma lista
                    hit(n.value);
                    changed = true;
                }
                kept[n.id] = node;
                const top = toStage(n.y, window.innerHeight, STAGE_H);
                const [dx, dy] = PLACES[node.place], out = 1 - Math.pow(1 - Math.min((performance.now() - node.born) / NUMBER_LIFE_MS, 1), 3);
                const x = clamp(toStage(n.x, window.innerWidth, STAGE_W) + dx * out, left + node.half + EDGE, right - node.half - EDGE);
                node.style.transform = `translate(${(x - node.half).toFixed(1)}px, ${(top + dy * out).toFixed(1)}px) rotate(${((dx ? Math.sign(dx) * 5 : -4) * out).toFixed(2)}deg)`;
            });
            Object.keys(numberNodes).forEach((id) => {
                if (!kept[id]) {
                    cutNumber(numberNodes[id]);
                    changed = true;
                }
            });
            numberNodes = kept;
            if (changed) repaint();
        },

        summary(data) {
            clearTimeout(countTimer);
            count = { hits: data.hits | 0, total: data.damage | 0, closed: true };
            drawCount();
            repaint();
        },

        hp(data) {
            const box = el('bh-party'), key = 'hero' + data.slot;
            if (!corner || corner.key !== key) {
                corner = { key, hp: data.from | 0 };
                K.set(box, K.heroPlate(Object.assign({ lv: JRPGBattle.levelOf(data.name) }, data, { hp: data.from }), { x: K.cornerX(), above: '<div class="gained"></div>' }));
                drawCount();
                void box.offsetWidth;                          // a barra desce a partir do HP de antes
            }
            if (data.hp < corner.hp) strike(box, data.hp, data.maxhp);
            corner.hp = data.hp;
            const ap = box.querySelector('.stat.ap');
            if (ap && data.ap !== undefined) {
                ap.className = 'stat ap' + (data.ap >= data.maxap ? ' full' : '');
                ap.style.setProperty('--v', K.ratio(data.ap, data.maxap));
                ap.querySelector('b').textContent = data.ap;
            }
            if (data.gained) {
                const up = box.querySelector('.gained');
                up.textContent = `+${data.gained} AP`;
                up.animate([{ transform: 'scale(1.5)' }, { transform: 'none' }], { duration: 220, easing: 'ease-out' });
            }
            repaint();
        },

        foe(data) {
            if (data.boss) {
                const box = el('bh-boss');
                if (!boss || boss.key !== data.slot) {
                    boss = { key: data.slot, hp: data.hp };
                    // refeita a cada ação; o atraso negativo põe a lava onde ela já estava, sem pulo
                    K.set(box, `<div class="stat hp${K.low(data.hp, data.maxhp)}" style="--v:${K.ratio(data.hp, data.maxhp)}"><div class="track"><div class="trail"></div><div class="fill" style="animation-delay:${-performance.now() / 1000}s"><u></u></div></div>` +
                        `<img class="frame" src="${K.IMG}boss_frame.png">${data.el ? `<img class="crest" src="${K.IMG}el_${data.el}.png">` : ''}<div class="who"><span class="name">${esc(data.name)}</span>${K.foeLv(data)}</div></div>`);
                    box.classList.add('on');
                }
                if (data.hp < boss.hp) strike(box, data.hp, data.maxhp);
                boss.hp = data.hp;
            } else {
                const box = el('bh-party'), key = 'foe' + data.slot;
                if (!corner || corner.key !== key) {
                    corner = { key, hp: data.hp };
                    K.set(box, K.foePlate(data, 1364));
                    drawCount();
                }
                if (data.hp < corner.hp) strike(box, data.hp, data.maxhp);
                corner.hp = data.hp;
            }
            repaint();
        },

        art(data) {
            const box = el('bh-art');
            if (!box) return;
            const old = box.querySelector('.bh-art-name');
            if (old) old.remove();
            if (banner) banner.stop();                         // ele sai sozinho, por cima do nome que entra
            banner = null;
            if (data && data.name) {
                box.insertAdjacentHTML('beforeend', `<div class="bh-art-name" style="color:${JRPGBattle.colorOf(data.name)}">${esc(data.name)}</div>`);
            } else if (data && data.banner) {
                banner = ArtBanner.play(box, data.banner);
                play(BANNER_SOUND);
            }
            repaint();
        },

        combatHide() {
            corner = boss = null;
            K.set(el('bh-party'), '');
            K.set(el('bh-boss'), '');
            el('bh-boss').classList.remove('on');
            clearCount();
        },

        introBars() {
            const box = el('bh-intro');
            K.preload();
            if (introTimer) { clearTimeout(introTimer); introTimer = null; box.innerHTML = ''; }   // as de antes ainda saíam
            if (box.querySelector('.lid')) return;
            // até onde as tarjas saem: a altura delas mais a sobra da janela acima do palco (janela alta)
            box.style.setProperty('--far', 110 + Math.max(0, -toStage(0, window.innerHeight, STAGE_H)) + 'px');
            box.innerHTML = '<div class="lid top"></div><div class="lid"></div>';
            repaint();
        },

        intro(data) {
            const box = el('bh-intro');
            if (!box || !data) return;
            K.preload();
            const groups = (data.groups || []).map(g => {
                const m = /^(.*) \* (\d+)$/.exec(g.name);      // o C++ junta a quantidade no nome, como o original
                return Object.assign({}, g, m ? { name: m[1], n: +m[2] } : { n: 1 });
            });
            const big = groups.find(g => g.boss);
            const line = data.line ? `<div class="line${data.line === 'Ambushed!' ? ' bad' : ''}"><span>${esc(data.line)}</span></div>` : '';
            if (big) {                                         // as tarjas já entraram com a câmera (introBars): só falta o nome
                box.querySelectorAll('.band, .title, .line').forEach(n => n.remove());
                api.introBars();
                box.insertAdjacentHTML('beforeend', line + `<div class="band"></div><div class="title">${big.el ? `<img src="${K.IMG}el_${big.el}.png">` : ''}<div class="big">${esc(big.name)}</div>${K.foeLv(big)}</div>`);
                repaint();
                return;
            }
            clearTimeout(introTimer);
            introTimer = null;
            box.innerHTML = line + groups.map((g, i) =>
                    `<div class="group" style="animation-delay:${.1 + i * .14}s">${K.icon(g)}<span class="name">${esc(g.name)}</span>${K.foeLv(g)}${g.n > 1 ? `<span class="n">x${g.n}</span>` : ''}</div>`).join('');
            // A largura só existe depois de entrar no documento; o left é o meio da placa (o CSS a puxa meia largura)
            const items = Array.from(box.querySelectorAll('.group')).map((node, i) => {
                const width = node.offsetWidth || 0;
                return { node, width, left: screenFractionToStage(Number(groups[i].x) || 0.5) - width / 2 };
            });
            relax(items);
            items.forEach((it) => { it.node.style.left = Math.round(it.left + it.width / 2) + 'px'; });
            repaint();
        },

        introHide() {
            const box = el('bh-intro'), lids = box.querySelectorAll('.lid');
            clearTimeout(introTimer);
            if (lids.length) {                                 // o boss: as tarjas voltam por onde vieram
                const out = { duration: 1000, easing: 'cubic-bezier(.6, 0, .3, 1)', fill: 'forwards' };
                lids.forEach(l => l.animate([{ transform: 'translateY(0)' }, { transform: `translateY(${l.classList.contains('top') ? '-' : ''}${box.style.getPropertyValue('--far')})` }], out));
                box.querySelectorAll('.title, .band, .line').forEach(n => n.animate([{ opacity: 1 }, { opacity: 0 }], Object.assign({}, out, { duration: 450 })));
                introTimer = setTimeout(() => { introTimer = null; box.innerHTML = ''; repaint(); }, 1000);
            } else {
                box.innerHTML = '';
            }
            repaint();
        },

        results(data) {
            const root = el('bh-results');
            if (!root || !data) return;
            api.resultsHide();
            K.preload();
            const list = data.cards || [], n = Math.max(1, list.length);
            const exp = data.exp === undefined ? list.reduce((sum, c) => sum + (c.gained | 0), 0) : data.exp;
            root.classList.toggle('split', !!data.split);
            root.innerHTML = list.map((c, i) => `<div class="col" style="left:${100 * i / n}%;width:${100 / n}%">${cardHtml(c, i)}</div>`).join('') +
                list.slice(1).map((c, i) => `<div class="rule" style="left:${100 * (i + 1) / n}%"></div>`).join('') +
                `<div class="foot-zoom"><div class="gold"><span><i>EXP</i><em>+${exp}</em></span><span><i>Gold</i><b>+0</b></span></div></div><div class="foot-zoom corner"><div class="skip"><kbd>Enter</kbd>Skip</div></div>`;
            const cols = root.querySelectorAll('.col');
            const cards = list.map((c, i) => ({ data: c, el: cols[i], lv: c.lvBefore | 0, step: 0 }));
            const skipBtn = root.querySelector('.skip');
            skipBtn.onmouseenter = () => { if (window.InputMode) InputMode.useMouse(); };
            skipBtn.onclick = () => skip();
            root.classList.add('active');
            rs = { root, cards, gold: data.gold | 0, sounds: data.sounds || {}, skipped: false, finished: false, timer: null, lastTick: -1e9 };
            cards.forEach(card => drawCard(card, 0));
            // A câmera acabou de trocar para as colunas: os cards entram parados e a contagem espera um pouco
            const state = rs;
            rs.timer = setTimeout(() => {
                if (rs !== state || rs.skipped) return;
                runGold();
                runCard(0);
            }, START_DELAY_MS);
            repaint();
        },

        resultsHide() {
            if (rs && rs.timer) clearTimeout(rs.timer);
            rs = null;
            const root = el('bh-results');
            if (root) {
                root.innerHTML = '';
                root.classList.remove('active', 'split');
            }
            repaint();
        },

        /** A tela de resultados está de pé (o JRPGBattle.handleInput repassa o confirmar / cancelar). */
        resultsActive() {
            return !!rs;
        },

        /** As outras teclas não fazem nada com a tela de pé. */
        resultsInput(action) {
            if (action === 'confirm' || action === 'cancel') skip();
        },

        reset() {
            clearTimeout(introTimer);
            introTimer = null;
            el('bh-intro').innerHTML = '';
            api.resultsHide();
            api.combatHide();
            K.set(el('bh-count'), '');
            api.numbers([]);
            api.art(null);
        },

        /**
         * Só para ver no Chrome: JRPGBattleHUD.previewCombat(), o Vahn leva 5 golpes, o resumo entra e depois sai; com 'foe' ou
         * 'boss', quem apanha é o inimigo. Os números seguem a conta do C++ com uma câmera parada (0,55 linha de 240 por unidade
         * do mundo, a do original num golpe de perto).
         */
        previewCombat(who) {
            const show = (now, from) => who
                ? api.foe({ slot: 3, name: who === 'boss' ? 'Caruban' : 'Gimard', lv: 2, hp: now, maxhp: 397, el: 'fire', capture: who !== 'boss', boss: who === 'boss' })
                : api.hp({ slot: 0, name: 'Vahn', hp: now, maxhp: 397, from });
            show(397, 397);
            const flying = [];
            const t0 = Date.now();
            const tickFrame = () => {
                const now = Date.now();
                api.numbers(flying.map((n) => ({ n, age: Math.floor((now - n.t) * 0.06) })).filter((f) => f.age < 37).map((f) => {
                    const cell = Math.min(2.2 * (f.age + 1), 24);
                    return { id: f.n.id, value: 72, x: 0.6, y: Math.max(150 - 13.2 * f.age - cell / 2, 32) / 240, h: cell / 240 };
                }));
                if (now - t0 < 4000) setTimeout(tickFrame, 16);
            };
            tickFrame();
            for (let i = 1; i <= 5; i++) {
                setTimeout(() => {
                    flying.push({ id: i, t: Date.now() });
                    show(397 - i * 72, 397 - (i - 1) * 72);
                }, i * 500);
            }
            setTimeout(() => api.summary({ hits: 5, damage: 360 }), 3000);
            setTimeout(() => api.combatHide(), 5000);
        },

        /** Só para ver no Chrome: JRPGBattleHUD.preview(), preview('boss') ou preview('ambush') (o boss pelas costas) */
        preview(boss) {
            api.intro(boss ? { groups: [{ name: 'Caruban', x: 0.5, el: 'fire', lv: 2, boss: true }], line: boss === 'ambush' ? 'Ambushed!' : '' }
                : { groups: [{ name: 'Killer Bee * 3', x: 0.38 }, { name: 'Queen Bee', x: 0.46 }], line: 'Ambushed!' });
        },

        /** Só para ver no Chrome: JRPGBattleHUD.previewResults() */
        previewResults() {
            api.results({ split: true, gold: 245, cards: [
                { name: 'Noa', lvBefore: 7, lvAfter: 8, expBefore: 2210, gained: 180, thresholds: [2300, 2900],
                  hp: 40, maxHpBefore: 384, maxHpAfter: 410, mp: 47, maxMpBefore: 47, maxMpAfter: 50 },
                { name: 'Vahn', lvBefore: 5, lvAfter: 7, expBefore: 980, gained: 650, thresholds: [1100, 1500, 2000],
                  hp: 300, maxHpBefore: 340, maxHpAfter: 397, mp: 52, maxMpBefore: 52, maxMpAfter: 60 },
                { name: 'Gala', lvBefore: 6, lvAfter: 6, expBefore: 1520, gained: 180, thresholds: [1900],
                  hp: 90, maxHpBefore: 445, maxHpAfter: 445, mp: 80, maxMpBefore: 80, maxMpAfter: 80 }
            ] });
        }
    };

    return api;
})();
