// 95_battle_arts.js — A PRÉVIA das Arts na barra de ação: quais já saem com o que foi digitado e quais ainda dão para completar.
//
// Só desenho: quem decide o que a rodada toca é o C++ (UJRPGArtsRules::BuildChain), que não lê nada daqui.
// shortcut: é uma cópia enxuta daquela regra, porque a view ainda não traz o resultado dela. Se a regra mudar no C++, a prévia
// mente até mudar aqui. O caminho certo é o C++ mandar as Arts da sequência em view.art, e este arquivo sair.
//
// Uma Art = { name, kind: 'Regular'|'Hyper'|'Super'|'Miracle', cmd: ['left', ...], ap (negativo = custa), known }, na ordem da
// view.artlist. Um botão é a direção dele. known = false: ainda não aprendida (só as Regular; saem com o nome ???).

window.BattleArts = (function () {

    function tokenize(cat, buttons, excluded) {
        const q = buttons.map((b, i) => ({ b, i })), out = [];
        for (let start = buttons.length - 1; start >= 0; start--) {
            for (const art of cat) {
                const cmd = art.cmd;
                for (let pos = start, m = 0; pos < q.length; pos++) {
                    if (q[pos].b !== cmd[m]) { pos -= m; m = 0; continue; }
                    if (++m < cmd.length) continue;
                    const at = pos - cmd.length + 1, first = q[at].i, last = q[pos].i;
                    if (excluded.has(art.name + '@' + last)) { pos = at; m = 0; continue; }
                    out.push({ art, first, last });
                    if (art.kind === 'Hyper') for (let j = at; j < pos; j++) q[j] = {};
                    q[pos] = {};                               // o starter e a Art no lugar do último botão
                    q.splice(pos + 1, 0, {});
                    pos = start - 1; m = 0;
                }
            }
        }
        return out.sort((a, b) => a.last - b.last);
    }

    /**
     * { entries: [{art, first, last, ap}], poor: [{art, first, last}], end }: o que sai, com o AP depois de cada uma; as que o AP
     * não paga; e o AP no fim.
     */
    function build(arts, buttons, ap, maxap) {
        const usable = arts.filter(a => a.cmd.length && (a.known || a.kind === 'Regular'));
        const small = usable.filter(a => a.kind === 'Regular' || a.kind === 'Hyper');
        const large = usable.filter(a => a.kind === 'Super' || a.kind === 'Miracle');
        const excluded = new Set(), poorHyper = [], hits = (a, b) => !(a.last < b.first || a.first > b.last);
        const anchor = t => t.art.kind === 'Hyper' ? t.first : t.last;
        for (;;) {                                             // cada volta tira uma Hyper que o AP não pagou
            const tokens = tokenize(small, buttons, excluded), spans = [];
            large.forEach(art => {
                for (let i = 0; i + art.cmd.length <= buttons.length; i++) {
                    if (!art.cmd.every((b, k) => buttons[i + k] === b)) continue;
                    const s = { art, first: i, last: i + art.cmd.length - 1 };
                    s.inside = tokens.filter(t => t.first >= s.first && t.last <= s.last);
                    s.at = art.kind === 'Super' && s.inside.length ? Math.min(...s.inside.map(anchor)) : i;
                    spans.push(s);
                }
            });
            spans.sort((a, b) => a.first - b.first || b.last - a.last);

            let run = ap, redo = false;
            const entries = [], poor = [], fired = [];
            const doSpan = s => {
                if (fired.some(f => hits(f, s))) return;
                if (run < -s.art.ap) { poor.push(s); return; }
                run += s.art.ap;
                fired.push(s);
                entries.push({ art: s.art, first: s.first, last: s.last, ap: run });
            };
            const doToken = t => {
                if (fired.some(s => s.inside.includes(t))) return;
                if (run < -t.art.ap) { poorHyper.push(t); excluded.add(t.art.name + '@' + t.last); redo = true; return; }
                run = Math.min(maxap, run + t.art.ap);
                entries.push({ art: t.art, first: t.first, last: t.last, ap: run });
            };
            for (let p = 0; p < buttons.length && !redo; p++) {
                const t = tokens.find(k => anchor(k) === p), here = spans.filter(s => s.at === p);
                const before = t && !here.some(s => s.inside.includes(t));   // começa antes da faixa: toca antes do especial
                if (before) doToken(t);
                if (redo) break;
                here.forEach(doSpan);
                if (t && !before) doToken(t);
            }
            if (!redo) return { entries, poor: [...poorHyper, ...poor], end: run };
        }
    }

    /**
     * [{art, done}]: as Arts que ainda dá para completar com o gauge e os botões que sobram. done = quantos botões do começo dela
     * já são o fim do que foi digitado. Nada digitado = todas as que cabem. A ordem é a da view, com as mais adiantadas em cima.
     */
    function reachable(arts, buttons, left, slotsLeft, costOf) {
        const out = [];
        for (const art of arts) {
            if (!art.known) continue;
            let done = Math.min(art.cmd.length - 1, buttons.length);
            while (done > 0 && !art.cmd.slice(0, done).every((b, i) => b === buttons[buttons.length - done + i])) done--;
            if (buttons.length && !done) continue;
            const rest = art.cmd.slice(done);
            if (rest.length <= slotsLeft && rest.reduce((n, b) => n + costOf(b), 0) <= left) out.push({ art, done });
        }
        return out.map((r, i) => [r, i]).sort((a, b) => b[0].done - a[0].done || a[1] - b[1]).map(p => p[0]);
    }

    return { build, reachable };
})();
