// 98_muscledome.js - Muscle Dome (as lutas em sequência do Muscle Dome)
//
// A seção não tem fundo: no jogo ela é desenhada num widget na parede do mapa, e uma câmera filma a parede.
// Fluxo: open() → "Welcome to the Muscle Dome!" crava na parede → título + placas dos cursos → o jogador escolhe →
// o C++ recebe o curso e, antes de cada luta, chama roundCard(n) (ROUND n + FIGHT!).
//
// C++ → JS
//   JRPGMuscleDome.open({courses: [{name, rounds, stars, kind}], intro})   kind: '' | 'boss' | 'custom'
//                         intro: false = direto na escolha de curso (a volta de uma luta ou do game over), sem o Welcome
//                         (custom: a customização completa ainda não existe; a placa aparece apagada e não é escolhível)
//   JRPGMuscleDome.roundCard(n)   ·   JRPGMuscleDome.close()   ·   JRPGMuscleDome.preview() (teste no navegador)
// JS → C++   bridge.onmuscledome(action, a, b)
//   'course', índice, rounds    o curso escolhido
//   'cancel'                    o jogador saiu na escolha de curso (a tela fecha e o input volta ao jogo)
//   'round_done', n             o cartão do round n acabou: a luta pode começar
//
// Entrada: só pelas ações semânticas do handleUIInput (o C++ traduz teclado e controle, com os remaps), nunca por
// tecla direta. Sons: os de interface (Next / Select / Cancel) e os do Muscle Dome em Content/UI/SFX.

window.JRPGMuscleDome = (function () {

    const STR = {
        welcome: 'Welcome to the Muscle Dome!',
        title: 'Muscle Dome!',
        rounds: '{n} Rounds',
        round: 'Round',
        fight: 'Fight!',
        choose: 'Choose',
    };
    // As falas do narrador vão até VO_MD_Round_16; dali em diante o cartão aparece sem voz
    const MAX_ROUNDS = 16;
    // Durações das falas (segundos * 1000): o som toca pela ponte e o JS não sabe quando ele acaba
    const VO_MS = { welcome: 3650, round: 2450, fight: 1950 };
    const PREVIEW_COURSES = [
        { name: 'Beginner', rounds: 8, stars: 1, kind: '' },
        { name: 'Expert', rounds: 8, stars: 2, kind: '' },
        { name: 'Master', rounds: 13, stars: 3, kind: '' },
        { name: 'Boss', rounds: 5, stars: 0, kind: 'boss' },
        { name: 'Custom', rounds: 8, stars: 0, kind: 'custom' },
    ];

    const section = document.getElementById('screen-muscledome');
    const stage = document.getElementById('md-stage');
    const shaker = document.getElementById('md-shake');
    const screens = {
        intro: document.getElementById('md-intro'),
        course: document.getElementById('md-course'),
        round: document.getElementById('md-round'),
    };
    const el = (id) => document.getElementById(id);

    let courses = [];
    let plates = [];
    let sel = 0;
    let phase = 'closed';     // 'closed' | 'busy' (animação, sem input) | 'pick' (escolhendo o curso)
    let run = 0;              // cada open/close/reset invalida as sequências assíncronas em andamento
    let previewMode = false;

    const wait = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
    const rand = (a, b) => a + Math.random() * (b - a);
    const fmt = (s, vars) => s.replace(/\{(\w+)\}/g, (_, k) => vars[k]);

    function send(action, a, b) {
        if (previewMode) return previewReply(action, a);
        const bridge = getBridge();
        if (bridge && typeof bridge.onmuscledome === 'function') bridge.onmuscledome(action, a === undefined ? -1 : a, b === undefined ? -1 : b);
        else log(`MuscleDome (ponte offline): ${action} ${a === undefined ? '' : a} ${b === undefined ? '' : b}`);
    }

    // Palco: 480 de altura e largura pela proporção do widget, de 16:9 a 21:9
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

    // Troca de tela num fade do palco inteiro (na parede, uma cortina preta viraria um retângulo preto)
    async function cut(name, ms) {
        stage.style.transitionDuration = ms + 'ms';
        stage.style.opacity = '0';
        await wait(ms);
        show(name);
        stage.style.opacity = '1';
        await wait(ms);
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
        screen.querySelectorAll('.md-slam').forEach((n) => n.classList.remove('md-hit', 'md-gone'));
    }

    async function slam(wrap, cracks) {
        // Cada idioma tem largura diferente: encolhe até caber no palco com folga
        const span = wrap.firstElementChild;
        span.style.fontSize = '';
        for (let size = parseFloat(getComputedStyle(span).fontSize); span.offsetWidth > stage.offsetWidth - 40 && size > 16; size -= 2) {
            span.style.fontSize = size + 'px';
        }
        restart(wrap, 'md-hit');
        await wait(190);
        playSound('SFX_MD_Hit');
        restart(shaker, 'md-shaking');
        crack(wrap, cracks);
    }

    // ---------- Placas ----------
    const icon = (id, cls) => `<svg${cls ? ` class="${cls}"` : ''}><use href="#${id}"/></svg>`;

    function markHtml(c) {
        if (c.kind === 'boss') return icon('md-i-skull');
        if (c.kind === 'custom') return icon('md-i-gear');
        return icon('md-i-star').repeat(Math.max(1, c.stars || 1));
    }

    function countHtml(c) {
        return c.kind === 'custom' ? '' : fmt(STR.rounds, { n: c.rounds });
    }

    function buildPlates() {
        const box = el('md-plates');
        box.innerHTML = courses.map((c) =>
            `<div class="md-plate${c.kind ? ' md-' + c.kind : ''}${isOff(c) ? ' md-off' : ''}"><div class="md-brush"></div>` +
            `<div class="md-name"></div><div class="md-mark${c.kind ? ' md-big' : ''}">${markHtml(c)}</div>` +
            `<div class="md-count">${countHtml(c)}</div></div>`).join('');
        plates = Array.from(box.children);
        plates.forEach((p, i) => (p.querySelector('.md-name').textContent = courses[i].name));
    }

    // Custom: placeholder da customização completa (nível, inimigos...); até lá a placa não é escolhível
    const isOff = (c) => c.kind === 'custom';

    // Anda pelas placas pulando as desligadas
    function step(dir) {
        for (let i = 1; i <= plates.length; i++) {
            const next = (sel + dir * i + plates.length * i) % plates.length;
            if (!isOff(courses[next])) return next;
        }
        return sel;
    }

    // Nomes longos encolhem até caber na placa (só mede com a tela de cursos visível)
    function fitNames() {
        plates.forEach((p) => {
            const n = p.querySelector('.md-name');
            n.style.fontSize = '';
            for (let size = parseFloat(getComputedStyle(n).fontSize); n.scrollWidth > n.clientWidth && size > 14; size -= 2) {
                n.style.fontSize = size + 'px';
            }
        });
    }

    function renderSel() {
        plates.forEach((p, i) => p.classList.toggle('md-sel', i === sel));
    }

    function buildHint() {
        el('md-hint').innerHTML = icon('md-i-tri', 'md-l') + ' ' + icon('md-i-tri') + ' ' + STR.choose;
    }

    // ---------- Sequências ----------
    async function intro(myRun) {
        clearScreen(screens.intro);
        el('md-welcome').firstElementChild.textContent = STR.welcome;
        section.classList.add('md-dark');
        await cut('intro', 300);
        await wait(400);
        if (myRun !== run) return false;
        playSound('VO_MD_Welcome');
        await slam(el('md-welcome'), 8);
        await wait(VO_MS.welcome - 190 + 300);
        return myRun === run;
    }

    async function chooseCourse(myRun) {
        clearScreen(screens.course);
        el('md-tag').firstElementChild.textContent = STR.title;
        buildHint();
        buildPlates();
        stage.style.transitionDuration = '300ms';
        stage.style.opacity = '0';
        await wait(300);
        section.classList.remove('md-dark');   // o preto some junto com o Welcome e o mapa aparece (0.6 s, no CSS)
        await wait(600);
        if (myRun !== run) return;
        await cut('course', 0);
        if (myRun !== run) return;
        fitNames();
        await slam(el('md-tag'), 9);
        await wait(500);
        for (const p of plates) {
            if (myRun !== run) return;
            restart(p, 'md-in');
            await wait(200);
            playSound('Next');
            await wait(120);
        }
        if (myRun !== run) return;
        sel = isOff(courses[0]) ? step(1) : 0;
        renderSel();
        phase = 'pick';
    }

    async function confirmCourse() {
        const myRun = run;
        phase = 'busy';
        playSound('Select');
        restart(plates[sel], 'md-chosen');
        plates.forEach((p, i) => i !== sel && p.classList.add('md-fall'));
        await wait(300);
        restart(shaker, 'md-shaking');
        await wait(900);
        if (myRun !== run) return;
        send('course', sel, courses[sel].rounds);
    }

    // ---------- Teste no navegador: faz o papel do C++ ----------
    function previewReply(action, a) {
        log(`MuscleDome preview: ${action} ${a === undefined ? '' : a}`);
        if (action === 'course') { previewMode = { rounds: courses[a].rounds }; api.roundCard(1); }
        else if (action === 'round_done') {
            if (a < previewMode.rounds) setTimeout(() => api.roundCard(a + 1), 800);
            else api.close();
        }
    }

    const api = {
        open(payload) {
            if (!UIState.canOpen('muscledome')) {
                log(`JRPGMuscleDome.open ignorado: estado atual '${UIState.get()}' não permite abrir.`);
                return;
            }
            const myRun = ++run;
            courses = ((payload && payload.courses) || PREVIEW_COURSES).map((c) => Object.assign({}, c));
            UIState.set('muscledome_open');
            phase = 'busy';
            show(null);
            stage.style.opacity = '0';
            section.classList.add('active');
            fitStage();
            if (typeof kickUIRepaint === 'function') kickUIRepaint();
            const withIntro = !(payload && payload.intro === false);
            (async () => {
                if (!withIntro || await intro(myRun)) await chooseCourse(myRun);
            })();
        },

        async roundCard(n) {
            if (phase === 'closed') return;
            const myRun = ++run;
            phase = 'busy';
            clearScreen(screens.round);
            el('md-round-word').firstElementChild.textContent = STR.round;
            el('md-round-num').firstElementChild.textContent = String(n);
            el('md-fight').firstElementChild.textContent = STR.fight;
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
            // A UI fica por cima do fade da luta: o cartão já saiu quando o C++ começa a transição
            show(null);
            send('round_done', n);
        },

        // Fecha devolvendo o input ao jogo (padrão timed-close do shell)
        close() {
            if (phase === 'closed') return;
            run++;
            phase = 'closed';
            stage.style.transitionDuration = '300ms';
            stage.style.opacity = '0';
            setTimeout(() => {
                if (phase !== 'closed') return;  // reaberta durante o fade
                section.classList.remove('active', 'md-dark');
                show(null);
                UIState.set('hud_only');
                previewMode = false;
                if (typeof kickUIRepaint === 'function') kickUIRepaint();
                const bridge = getBridge();
                if (bridge && typeof bridge.closemenu === 'function') bridge.closemenu();
            }, 320);
        },

        handleInput(action) {
            if (phase !== 'pick') return;
            if (action === 'left' || action === 'right') {
                const next = step(action === 'left' ? -1 : 1);
                if (next === sel) return;
                sel = next;
                renderSel();
                playSound('Next');
            } else if (action === 'confirm') {
                confirmCourse();
            } else if (action === 'cancel') {
                playSound('Cancel');
                send('cancel');
                api.close();
            }
        },

        // Teste no navegador (ponte offline): abre com os cursos de exemplo e faz o papel do C++
        preview() {
            previewMode = { rounds: 0 };
            api.open(null);
        },

        forceCloseIfVisible() {
            if (section.classList.contains('active') && UIState.get() !== 'muscledome_open') api.reset();
        },

        // Limpa estado herdado (resetUIShell entre sessões PIE)
        reset() {
            run++;
            phase = 'closed';
            previewMode = false;
            section.classList.remove('active', 'md-dark');
            show(null);
            Object.keys(screens).forEach((k) => clearScreen(screens[k]));
            stage.style.opacity = '0';
        }
    };

    // --- Teclado local (mesmas ações semânticas do controle, que o C++ traduz; Escape chega pelo 99_boot.js) ---
    const KEYS = {
        ArrowUp: 'up', w: 'up', W: 'up', ArrowDown: 'down', s: 'down', S: 'down',
        ArrowLeft: 'left', a: 'left', A: 'left', ArrowRight: 'right', d: 'right', D: 'right',
        Enter: 'confirm', ' ': 'confirm', Backspace: 'cancel',
    };
    window.addEventListener('keydown', (event) => {
        if (UIState.get() !== 'muscledome_open' || !KEYS[event.key]) return;
        handleUIInput(KEYS[event.key]);
        event.preventDefault();
    });

    return api;
})();
