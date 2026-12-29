// 98_md_names.js - o filtro do nome no ranking do Muscle Dome
//
// O espelho do Names.php do servidor do ranking, que é quem decide: aqui é só para o jogador saber na hora. Mudou lá, muda
// aqui (o teste test_game_filter_matches_server do servidor compara os dois).
//   JRPGMuscleDomeNames.check(nome) → '' (pode) | 'short' (3 a 12 caracteres) | 'bad'
//   JRPGMuscleDomeNames.allowed(c)  → a letra existe no teclado do ranking

window.JRPGMuscleDomeNames = (function () {
    const MIN = 3, MAX = 12;
    const ANYWHERE = [
        'caralho', 'buceta', 'boceta', 'porra', 'foder', 'fodase', 'fodido', 'punheta', 'arrombad', 'viado', 'viadinho', 'sapatao', 'traveco',
        'putaria', 'filhodaputa', 'fdp', 'cuzao', 'cuzinho', 'piroca', 'xereca', 'xoxota', 'vagabund', 'vadia', 'estupr', 'macaconojento', 'crioulo',
        'retardad', 'mongoloide', 'pedofil', 'mierda', 'pendejo', 'maricon', 'cabron', 'putamadre',
        'fuck', 'shit', 'bitch', 'cunt', 'nigger', 'nigga', 'faggot', 'retard', 'whore', 'slut', 'pussy', 'dildo', 'porn', 'rapist', 'pedoph', 'molest',
        'hitler', 'heilh', 'siegheil', 'whitepower', 'nazista', 'nazism', 'holocaust', 'terroris',
        'lixstudio',
    ];
    const STAFF = ['admin', 'moderador', 'moderator', 'suporte', 'support', 'oficial', 'official'];
    const WORDS = ['cu', 'puta', 'puto', 'pau', 'pinto', 'rola', 'bosta', 'merda', 'foda', 'bicha', 'anal', 'sex', 'sexo', 'xxx', 'dick', 'cock', 'ass',
        'fag', 'rape', 'cum', 'tit', 'tits', 'ss', 'isis', 'mod', 'dev', 'lix', 'nazi', 'culo', 'cono'];
    const FOLD = {
        á: 'a', à: 'a', â: 'a', ã: 'a', ä: 'a', å: 'a', é: 'e', è: 'e', ê: 'e', ë: 'e', í: 'i', ì: 'i', î: 'i', ï: 'i', ó: 'o', ò: 'o', ô: 'o', õ: 'o', ö: 'o', ø: 'o',
        ú: 'u', ù: 'u', û: 'u', ü: 'u', ç: 'c', ñ: 'n', ý: 'y', ÿ: 'y', æ: 'ae', ß: 'ss',
        0: 'o', 1: 'i', 3: 'e', 4: 'a', 5: 's', 7: 't', 8: 'b', 9: 'g',
    };
    const LETTERS = 'A-Za-z0-9\u00C0-\u00D6\u00D8-\u00F6\u00F8-\u00FF _-';
    const ONE = new RegExp('^[' + LETTERS + ']$'), WHOLE = new RegExp('^[' + LETTERS + ']+$');

    const fold = (text) => text.toLowerCase().split('').map((c) => (FOLD[c] === undefined ? c : FOLD[c])).join('');
    const squeeze = (text) => text.replace(/(.)\1+/g, '$1');

    function check(raw) {
        const name = String(raw).replace(/^ +| +$/g, '');
        if (name.length < MIN || name.length > MAX) return 'short';
        if (!WHOLE.test(name) || name.indexOf('  ') >= 0) return 'bad';
        const plain = fold(name).replace(/[^0-9a-z]/g, '');
        if (plain.length < 2) return 'short';
        // As letras repetidas só somem quando há três seguidas ("fuuuck"): senão "Temporal" viraria palavrão
        const squeezed = /(.)\1\1/.test(plain) ? squeeze(plain) : null;
        if (ANYWHERE.some((bad) => plain.indexOf(bad) >= 0 || (squeezed !== null && squeezed.indexOf(squeeze(bad)) >= 0))) return 'bad';
        if (STAFF.some((bad) => plain.indexOf(bad) === 0 || plain.slice(-bad.length) === bad)) return 'bad';
        if (name.split(/[ _-]+/).some((word) => word && WORDS.indexOf(fold(word)) >= 0)) return 'bad';
        return WORDS.indexOf(plain) >= 0 ? 'bad' : '';   // separado letra a letra
    }

    return { check, allowed: (c) => ONE.test(c), MAX };
})();
