"""Simulador do Muscle Dome: roda cada curso inteiro muitas vezes e mede a chance de fechar o curso por nível.

Porta as fórmulas de Source/JRPGFramework/Private/Battle/BattleFormulas.cpp (golpe, bloqueio, iniciativa, fila de golpes do
inimigo) e lê os dados dos CSVs de Docs/Data (crescimento dos heróis, Arts, golpes, inimigos e as ações deles). O lutador
joga sozinho, sem equipamento, como o auto-battle "agressivo" do jogo, só que com as Miracles também: a especial de mais AP
que o AP e o gauge pagam, o resto do gauge com Arts regulares (a mais longa primeiro) e o botão mais barato.

O resolvedor do jogo anda quadro a quadro; aqui é por turno. O juggle e a janela do bloqueio são aproximados: um golpe que
conecta deixa o alvo reagindo (o próximo conecta e soma juggle), um bloqueio segura o golpe seguinte e depois volta a sortear.

Uso:
    python Extras/muscle_dome_sim.py                       # todos os cursos, os três lutadores, níveis 5..60
    python Extras/muscle_dome_sim.py --course boss --hero Vahn --levels 20-70 --runs 600
    python Extras/muscle_dome_sim.py --course beginner --detail --hero Noa --levels 25   # round a round
    python Extras/muscle_dome_sim.py --score --runs 300     # a pontuação própria, jogador esperto x casual
    python Extras/muscle_dome_sim.py --par --runs 300       # refaz as tabelas de par de turnos
    python Extras/muscle_dome_sim.py --infinity --runs 100  # o Infinity: até que round cada lutador chega
    python Extras/muscle_dome_sim.py --infinity-pool        # mede de novo todos os inimigos e regrava o md_infinity.json (~2 min)
"""
import argparse
import csv
import json
import multiprocessing
import random
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent

BONUS = 0   # % a mais no HP, ATK, UDF, LDF e SPD do lutador (o reforço do Master / Boss); o AGL (o gauge) fica
STAT_CAP = {"HP": 9999, "ATK": 999, "UDF": 999, "LDF": 999, "SPD": 999, "MP": 999, "INT": 999}   # UCoreSubsystem::StatCaps
CAPS_RAISED = {"HP": 99999, "ATK": 9999, "UDF": 9999, "LDF": 9999, "SPD": 9999, "MP": 9999, "INT": 9999}
DATA = ROOT / "Docs" / "Data"
WAVES = ROOT / "Content" / "Data" / "Waves"

MAX_LEVEL = 99
PLAYER = "smart"   # "smart" = o planejador abaixo; "casual" = escolhas ao acaso, sem guardar AP e sem Spirit
KIND_RANK = {None: 0, "Hyper": 1, "Super": 2, "Miracle": 3}
COURSES = ["beginner", "expert", "master", "boss"]
HEROES = ["Vahn", "Noa", "Gala"]

# BattleFormulas.h
POWER_SCALARS = [12, 18, 20, 22, 28]
BLOCK_SCALARS = [6, 4, 4, 4, 2]
REACHES_ALL = 0x16
DAMAGE_CAP = 9999
SPIRIT_GAUGE_CAP = 288
SPIRIT_AP_GAIN = 32
MAX_ENEMY_ACTIONS = 15
MAX_ENEMY_PICK_MISSES = 16
MAX_CHAIN = 16
MAX_AP = 100
GROWTH_SUM = 0x24C0
AGL_GROWTH_DIV = 0x18C0

ELEMENTS = {"Earth": 0, "Water": 1, "Fire": 2, "Wind": 3, "Thunder": 4, "Light": 5, "Dark": 6}
ELEMENT_MATRIX = [
    [96, 100, 100, 104, 100, 100, 100, 100],
    [100, 96, 104, 100, 100, 100, 100, 100],
    [100, 104, 96, 100, 100, 100, 100, 100],
    [104, 100, 100, 96, 100, 100, 100, 100],
    [102, 102, 102, 102, 96, 100, 98, 100],
    [100, 100, 100, 100, 100, 96, 104, 100],
    [100, 100, 100, 100, 100, 104, 96, 100],
    [100, 100, 100, 100, 100, 100, 100, 100],
]


# ---------------------------------------------------------------------------------------------------------------- dados

def rows(name):
    with open(DATA / f"{name}.csv", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def tup(text):
    """'(a,b,"c")' -> ['a','b','c']."""
    text = (text or "").strip()
    if text.startswith("(") and text.endswith(")"):
        text = text[1:-1]
    return [p.strip().strip('"') for p in text.split(",") if p.strip().strip('"')]


def ints(text):
    return [int(v) for v in tup(text)]


class Data:
    def __init__(self):
        self.chars = {r["Key"]: r for r in rows("DT_Characters")}
        self.growth = {r["---"]: r for r in rows("DT_StatGrowth")}
        self.curve = {int(r["Level"]): (int(r["Row0"]), int(r["Row1"]), int(r["Row2"])) for r in rows("DT_GrowthCurve")}
        self.swings = {}
        for r in rows("DT_HeroSwings"):
            if r["Item"] == "default":
                self.swings[(r["Character"], r["Button"])] = (ints(r["PowerBytes"]), int(r["Cost"]))
        self.arts = {}
        for r in rows("DT_Arts"):
            self.arts[r["Key"]] = {
                "key": r["Key"], "hero": r["Character"], "kind": r["Kind"], "cmd": tup(r["Command"]),
                "gain": int(r["APGain"] or 0), "cost": int(r["APCost"] or 0),
                "power": ints(r["HitPower"]), "target": tup(r["HitTarget"]), "seq": tup(r["Sequence"]),
            }
        self.tiers = {r["Character"]: ints(r["TierATK"]) for r in rows("DT_RaSeruTiers")}
        self.enemies = {r["Key"]: r for r in rows("DT_Enemies")}
        self.actions = {}
        for r in rows("DT_EnemyActions"):
            self.actions.setdefault(r["Enemy"], []).append(r)


# --------------------------------------------------------------------------------------------------------- fórmulas

def rand15(rng):
    return rng.getrandbits(15)


def rnd(value, rng):
    return value + rand15(rng) % ((value >> 3) + 1)


def power_base(b):
    return (b - 0x0C) & 0xFF


def power_scalar(b):
    return POWER_SCALARS[power_base(b) % 5]


def block_scalar(b):
    return BLOCK_SCALARS[power_base(b) % 5]


def targets_upper(b):
    return power_base(b) % 10 < 5


def limb_misses(hero_attacker, b, target_class):
    if not hero_attacker or b >= REACHES_ALL:
        return False
    if target_class == 2:
        return b >= 0x11
    if target_class == 3:
        return b < 0x11
    return False


def art_power_byte(power, target):
    idx = min(range(5), key=lambda i: abs(POWER_SCALARS[i] - power))
    return {"Lower": 0x1B, "UpperMissesShort": 0x0C, "LowerMissesFloating": 0x11}.get(target, 0x16) + idx


def element_percent(att, dfn):
    return ELEMENT_MATRIX[ELEMENTS.get(att, 7)][ELEMENTS.get(dfn, 7)]


def roll_block(att, dfn, b, art, rng):
    a = max(att["SPD"] + att["ATK"] * 4 // 5, 0)
    d = max(dfn["SPD"] + dfn["ATK"] * 4 // 5, 0)
    a = max(a, d)
    if a == 0 or d == 0:
        return False
    a += ((rand15(rng) % a) * block_scalar(b)) >> 1
    d += rand15(rng) % d
    if dfn["guard"]:
        d = d * 3 // 2
    if art:
        a = a * 3 // 2
    return a < d


def resolve_melee(offense_base, attacker_hp, defense, b, juggle, art, elem, guarding, rng):
    atk = max(offense_base, 0)
    power = power_scalar(b)
    off = (rnd(atk, rng) * power) >> 4
    off += max(attacker_hp, 0) >> 8
    off += (juggle * atk) >> 6
    if art:
        off = off * 13 // 10
        off = off * elem // 100
    off = off * elem // 100
    dfv = rnd(max(defense, 0), rng)
    if guarding:
        dfv *= 3
    if not off > dfv + ((off * power) >> 6) + ((off * juggle) >> 6) + juggle:
        prev = off
        extra = rand15(rng) % ((prev >> 2) + 1)
        off = dfv + (((((prev * 3) >> 2) + extra) * power) >> 6) + ((juggle * prev) >> 6) + juggle
        if art:
            off = off * 11 // 10
            off = off * elem // 100
        off = off * elem // 100
        if not art:
            if off <= dfv + juggle + 3:
                off = dfv + rand15(rng) % 3 + 3 + juggle
        elif off <= dfv + juggle + 5:
            off = dfv + rand15(rng) % 4 + 5 + juggle
    off = min(off, dfv + DAMAGE_CAP)
    return max(off - dfv, 0)


def initiative(c, hero, rng):
    spd = max(c["SPD"], 0)
    key = spd + rand15(rng) % (spd // 2 + 1) + 1
    missing = max(c["MaxHP"] - c["HP"], 0)
    if hero:
        if c["HP"] < c["MaxHP"] >> 2:
            key += missing >> 4
        elif c["HP"] < c["MaxHP"] >> 1:
            key += missing >> 5
        else:
            key += missing >> 6
    else:
        key += missing >> 10
    return key


# ------------------------------------------------------------------------------------------------------- lutadores

def hero_stats(data, hero, level, rng, mean=False):
    """Os atributos do nível 1 (DT_Characters) mais os ganhos de cada nível (CoreSubsystem::RollStatGain)."""
    base = data.chars[hero]
    st = {s: int(base["Base" + s]) for s in ("HP", "MP", "AGL", "ATK", "UDF", "LDF", "SPD", "INT")}
    for lv in range(1, level):
        cv = data.curve[min(lv, 98)]
        for s in st:
            g = data.growth.get(f"{hero}_{s}")
            if not g or g["MinDifficulty"] not in ("Normal", "Easy", ""):
                continue
            span = max(0, int(g["MaxValue"]) - int(g["GrowthStart"]))
            core = span * cv[int(g["CurveRow"])] // (AGL_GROWTH_DIV if s == "AGL" else GROWTH_SUM)
            jit = int(g["Jitter"])
            roll = 0 if (mean or jit == 0) else rng.randint(-jit, jit)
            # o teto é o do jogo (UCoreSubsystem::StatCaps), não o MaxValue: acima do 99 o crescimento continua
            st[s] = min(st[s] + max(1, core + roll), STAT_CAP.get(s, 280 if s == "AGL" else 999))
    return st




def make_hero(data, hero, level, rng, raseru_tier, mean=False):
    st = hero_stats(data, hero, level, rng, mean)
    if BONUS:
        for s in STAT_CAP:
            st[s] = min(st[s] * (100 + BONUS) // 100, STAT_CAP[s])
    tiers = data.tiers.get(hero, [])
    raseru_atk = tiers[raseru_tier - 1] if 0 < raseru_tier <= len(tiers) else 0
    row = data.chars[hero]
    return {
        "name": hero, "hero": True, "HP": st["HP"], "MaxHP": st["HP"], "ATK": st["ATK"], "UDF": st["UDF"], "LDF": st["LDF"],
        "SPD": st["SPD"], "AGL": st["AGL"], "element": row["RaSeruElement"] if raseru_tier > 0 else "None",
        "raseru_atk": raseru_atk, "AP": 0, "guard": False, "spirit_last": False, "block": True, "target_class": 0,
    }


BOSS_PROFILE = "B"   # a luta com chefe: "B" = roteirizada (o que o remake faz hoje), "A" = encontro comum


def make_enemy(data, key):
    r = data.enemies[key]
    st = {s: int(r["Base" + s]) for s in ("HP", "MP", "AGL", "ATK", "UDF", "LDF", "SPD", "INT")}
    # UJRPGBattleRules::InstallEnemyStats, versão USA (o Normal); a luta com chefe é a roteirizada (perfil B)
    if r["bIsBoss"] == "True" and BOSS_PROFILE == "B":
        st["ATK"] += st["ATK"] >> 2
        st["UDF"] *= 2
        st["LDF"] *= 2
    else:
        st["UDF"] += (st["UDF"] >> 1) + (st["UDF"] >> 2)
        st["LDF"] += (st["LDF"] >> 1) + (st["LDF"] >> 2)
    swings, block = [], False
    for a in sorted(data.actions.get(key, []), key=lambda a: int(a["ActionIndex"])):
        tag, cost = int(a["Tag"]), int(a["AGLCost"] or 0)
        if tag == 0x0B:
            block = True
        if 0x0C <= tag <= 0x1F and cost != 0xFF:
            power = ints(a["Power"])
            hits = max(len(ints(a["HitFrames"])), 1)
            first = power[0] if power and power[0] else tag
            swings.append((cost, [power[i] if i < len(power) and power[i] else first for i in range(hits)]))
    if not swings:
        swings = [(0, [0x0D])]
    return {
        "name": key, "hero": False, "HP": st["HP"], "MaxHP": st["HP"], "ATK": st["ATK"], "UDF": st["UDF"], "LDF": st["LDF"],
        "SPD": st["SPD"], "AGL": st["AGL"], "element": r["Element"], "guard": False, "block": block,
        "target_class": int(r["TargetClass"] or 0), "swings": swings, "boss": r["bIsBoss"] == "True",
    }


# ---------------------------------------------------------------------------------------------------- herói: a cadeia

class HeroKit:
    """As Arts e os golpes de um herói, prontos para montar a cadeia de um turno."""

    def __init__(self, data, hero):
        self.data, self.hero = data, hero
        mine = [a for a in data.arts.values() if a["hero"] == hero and a["cmd"]]
        self.regular = sorted([a for a in mine if a["kind"] == "Regular"], key=lambda a: -len(a["cmd"]))
        self.special = sorted([a for a in mine if a["kind"] in ("Hyper", "Super", "Miracle")], key=lambda a: -a["cost"])
        self.cost = {b: data.swings[(hero, b)][1] for b in ("Arms", "RaSeru", "High", "Low")}
        self.cheapest = min(self.cost, key=lambda b: (self.cost[b], b != "Arms"))

    def chain_cost(self, cmd):
        return sum(self.cost[b] for b in cmd)

    def swing_hits(self, button):
        src = {"Arms": "Arms", "RaSeru": "RaSeru"}.get(button, "Shoes")
        return [(b, src) for b in self.data.swings[(self.hero, button)][0]]

    def art_hits(self, art):
        return [(art_power_byte(p, art["target"][i] if i < len(art["target"]) else "Upper"), "Art")
                for i, p in enumerate(art["power"])]

    def expand(self, art, depth=0):
        """Os golpes de uma Hyper / Super / Miracle pela Sequence (o espelho de ExpandSequenceStep)."""
        if not art["seq"]:
            return self.art_hits(art)
        hits = []
        for step in art["seq"]:
            if step == art["key"]:
                hits += self.art_hits(art)
            elif step in self.data.arts:
                other = self.data.arts[step]
                hits += self.expand(other, depth + 1) if (other["seq"] and depth < 4 and other["kind"] != "Regular") else self.art_hits(other)
            elif step.startswith("Swing"):
                hits += self.swing_hits({"SwingU": "High", "SwingD": "Low", "SwingL": "Arms", "SwingR": "RaSeru"}[step])
        return hits

    def value(self, hits, target_class):
        """O peso de uma lista de golpes contra o alvo: o poder de cada um que alcança (x1,3 nas Arts); o que erra vale 0."""
        return sum(power_scalar(b) * (1.3 if src == "Art" else 1.0)
                   for b, src in hits if not limb_misses(True, b, target_class))

    def special_hits(self, art):
        hits = []
        if art["kind"] == "Super":
            # os botões antes da primeira Art de dentro são os golpes dela (o anchor da Super)
            first = next((self.data.arts[s] for s in art["seq"] if s in self.data.arts and s != art["key"]), None)
            if first:
                for btn in first["cmd"][:-1]:
                    hits += self.swing_hits(btn)
        return hits + self.expand(art)

    def regular_hits(self, art):
        hits = []
        for btn in art["cmd"][:-1]:
            hits += self.swing_hits(btn)
        return hits + self.art_hits(art)

    def plan_casual(self, gauge, ap, target_class, rng):
        """O jogador casual: uma especial qualquer que dê para pagar (metade das vezes), Arts regulares ao acaso e botões
        ao acaso (só os que alcançam o alvo). Devolve (golpes, AP, a especial usada)."""
        hits, used, n, kind = [], 0, 0, None
        able = [a for a in self.special if a["cost"] <= ap and self.chain_cost(a["cmd"]) <= gauge and len(a["cmd"]) <= MAX_CHAIN]
        if able and rng.random() < 0.5:
            art = rng.choice(able)
            hits += self.special_hits(art)
            ap -= art["cost"]
            used, n, kind = self.chain_cost(art["cmd"]), len(art["cmd"]), art["kind"]
        reach = [b for b in self.cost if self.value(self.swing_hits(b), target_class) > 0] or list(self.cost)
        while n < MAX_CHAIN:
            regs = [a for a in self.regular if n + len(a["cmd"]) <= MAX_CHAIN and used + self.chain_cost(a["cmd"]) <= gauge]
            if regs and rng.random() < 0.35:
                art = rng.choice(regs)
                hits += self.regular_hits(art)
                ap = min(ap + art["gain"], MAX_AP)
                used += self.chain_cost(art["cmd"])
                n += len(art["cmd"])
                continue
            btns = [b for b in reach if gauge - used >= self.cost[b]]
            if not btns:
                break
            b = rng.choice(btns)
            hits += self.swing_hits(b)
            used += self.cost[b]
            n += 1
        if not hits:
            hits = self.swing_hits(reach[0])
        return hits, ap, kind

    def plan(self, gauge, ap, target_class=0):
        """A cadeia do turno: (golpes, AP no fim). O jogador olha o alvo: a especial que mais rende e que o AP e o gauge
        pagam, depois as Arts regulares que mais rendem por gauge, e o resto no botão que mais rende (nada que erre o alvo
        pela altura). Abaixo do custo da Miracle, guarda o AP para ela quando já passou da metade."""
        hits, used, n = [], 0, 0
        miracle = max((a["cost"] for a in self.special if a["kind"] == "Miracle"), default=999)
        saving = miracle // 2 <= ap < miracle
        best, best_v = None, 0
        for art in self.special:
            c = self.chain_cost(art["cmd"])
            if art["cost"] > ap or c > gauge or len(art["cmd"]) > MAX_CHAIN:
                continue
            if saving and art["kind"] != "Miracle":
                continue
            v = self.value(self.special_hits(art), target_class)
            if v > best_v:
                best, best_v = art, v
        self.last_kind = best["kind"] if best else None
        if best:
            hits += self.special_hits(best)
            ap -= best["cost"]
            used, n = self.chain_cost(best["cmd"]), len(best["cmd"])
        # o botão de enchimento: o que mais rende por gauge
        filler = max(self.cost, key=lambda btn: self.value(self.swing_hits(btn), target_class) / self.cost[btn])
        fill_rate = self.value(self.swing_hits(filler), target_class) / self.cost[filler]
        while True:
            pick, pick_rate = None, fill_rate
            for art in self.regular:
                c = self.chain_cost(art["cmd"])
                if n + len(art["cmd"]) > MAX_CHAIN or used + c > gauge:
                    continue
                rate = self.value(self.regular_hits(art), target_class) / c
                if rate > pick_rate:
                    pick, pick_rate = art, rate
            if not pick:
                break
            hits += self.regular_hits(pick)
            ap = min(ap + pick["gain"], MAX_AP)
            used += self.chain_cost(pick["cmd"])
            n += len(pick["cmd"])
        while n < MAX_CHAIN and gauge - used >= self.cost[filler]:
            hits += self.swing_hits(filler)
            used += self.cost[filler]
            n += 1
        if not hits:
            hits = self.swing_hits(filler)
        return hits, ap


# ------------------------------------------------------------------------------------------------------------ a luta

def apply_hits(att, dfn, hits, rng):
    """Um turno de golpes no mesmo alvo. Devolve o dano total; att["combo"] = quantos golpes acertaram (o HIT da combo)."""
    state, juggle, total = None, 1, 0
    att["combo"] = 0
    elem = element_percent(att["element"], dfn["element"])
    for b, src in hits:
        if limb_misses(att["hero"], b, dfn["target_class"]):
            continue
        if dfn["HP"] <= 0:
            att["combo"] += 1   # a cadeia segue no alvo caído e o HIT conta (o ComboTotal do jogo)
            continue
        art = src == "Art"
        if dfn["block"]:
            if state == "block":
                blocked, state = True, None
            elif state == "react":
                blocked = False
            else:
                blocked = roll_block(att, dfn, b, art, rng)
                if blocked:
                    state = "block"
            if blocked:
                juggle = 1
                continue
        juggle = juggle + 1 if state == "react" else 1
        state = "react"
        if att["hero"]:
            fold = {"Arms": 0, "Shoes": 0, "RaSeru": att["raseru_atk"] >> 1, "Art": att["raseru_atk"] >> 1}[src]
        else:
            fold = 0
        defense = dfn["UDF"] if targets_upper(b) else dfn["LDF"]
        dmg = resolve_melee(att["ATK"] + fold, att["HP"], defense, b, juggle, art, elem, dfn["guard"], rng)
        dfn["HP"] = max(dfn["HP"] - dmg, 0)
        total += dmg
        att["combo"] += 1
        if dfn["hero"] and dmg > 0:
            dfn["AP"] = min(dfn["AP"] + max(1, dmg * 100 // dfn["MaxHP"]), MAX_AP)
    return total


def enemy_hits(enemy, rng):
    costs = [c for c, _ in enemy["swings"]]
    left, misses, picks = enemy["AGL"], 0, []
    while len(picks) < MAX_ENEMY_ACTIONS and misses < MAX_ENEMY_PICK_MISSES:
        i = rand15(rng) % len(costs)
        if costs[i] != 0xFF and left >= costs[i]:
            picks.append(i)
            left -= costs[i]
        else:
            misses += 1
    if not picks:
        picks = [min(range(len(costs)), key=lambda i: costs[i])]
    hits = []
    for i in picks:
        hits += [(b, "Monster") for b in enemy["swings"][i][1]]
    return hits


def fight(hero, kit, enemy, rng, spirit, max_turns=60, stats=None):
    """Uma luta até alguém cair. Devolve (venceu, turnos). stats (um dict) recebe o dano levado e a maior especial usada."""
    if stats is not None:
        stats.update(taken=0, kind=None, combo=0)
    for turn in range(1, max_turns + 1):
        hero["guard"] = False
        gauge = min(hero["AGL"] * 7 // 5 + 8, max(SPIRIT_GAUGE_CAP, hero["AGL"])) if hero["spirit_last"] else hero["AGL"]
        hero["spirit_last"] = False
        order = sorted([(initiative(hero, True, rng), 1), (initiative(enemy, False, rng), 0)], reverse=True)
        # Spirit: quando falta pouco AP para a especial mais cara e o gauge ainda não está no teto
        use_spirit = spirit and spirit(hero, kit, gauge)
        for _, who in order:
            if who == 1:
                if use_spirit:
                    hero["guard"] = True
                    hero["spirit_last"] = True
                    hero["AP"] = min(hero["AP"] + SPIRIT_AP_GAIN, MAX_AP)
                else:
                    if PLAYER == "casual":
                        hits, hero["AP"], kind = kit.plan_casual(gauge, hero["AP"], enemy["target_class"], rng)
                    else:
                        hits, hero["AP"] = kit.plan(gauge, hero["AP"], enemy["target_class"])
                        kind = kit.last_kind
                    apply_hits(hero, enemy, hits, rng)
                    if stats is not None:
                        stats["combo"] = max(stats["combo"], hero["combo"])
                    if stats is not None and KIND_RANK[kind] > KIND_RANK[stats["kind"]]:
                        stats["kind"] = kind
            else:
                taken = apply_hits(enemy, hero, enemy_hits(enemy, rng), rng)
                if stats is not None:
                    stats["taken"] += taken
            if enemy["HP"] <= 0:
                return True, turn
            if hero["HP"] <= 0:
                return False, turn
    return False, max_turns


def spirit_policy(hero, kit, gauge):
    """Faz Spirit quando os +32 de AP fecham a Miracle no turno seguinte (o jogador esperto)."""
    miracle = max((a["cost"] for a in kit.special if a["kind"] == "Miracle"), default=999)
    return hero["AP"] < miracle <= hero["AP"] + SPIRIT_AP_GAIN


HEAL = None   # None = a recuperação original; um número = % do HP máximo devolvido depois de cada round vencido


def run_course(data, kit, course, hero_key, level, rng, raseru_tier, spirit, detail=False, log=None):
    """Rounds vencidos. log (uma lista) recebe um dict por round lutado: turns, hp (depois da luta), max, taken, kind, won.
    level: um número (fixo) ou uma lista, um por round (o último vale dali em diante)."""
    levels = level if isinstance(level, (list, tuple)) else [level]
    hero = make_hero(data, hero_key, levels[0], rng, raseru_tier)
    lineup = [w["enemies"][0]["key"] for w in json.load(open(WAVES / f"md_{course}.json", encoding="utf-8"))["waves"]]
    for rnd_i, key in enumerate(lineup, 1):
        enemy = make_enemy(data, key)
        hp0 = hero["HP"]
        st = {}
        won, turns = fight(hero, kit, enemy, rng, spirit, stats=st)
        if log is not None:
            log.append(dict(round=rnd_i, key=key, turns=turns, hp=hero["HP"], max=hero["MaxHP"], won=won, **st))
        if detail:
            print(f"  R{rnd_i:2} {key:16} {'won ' if won else 'LOST'} turns {turns:2}  HP {hp0:5} -> {hero['HP']:5} / {hero['MaxHP']}")
        if not won:
            return rnd_i - 1
        # O level do próximo round entra antes da recuperação: a % de HP fica, e a cura é sobre o máximo novo
        now, then = (levels[min(i, len(levels) - 1)] for i in (rnd_i - 1, rnd_i))
        if then != now and rnd_i < len(lineup):
            old, hero = hero, make_hero(data, hero_key, then, rng, raseru_tier)
            hero["AP"], hero["spirit_last"] = old["AP"], old["spirit_last"]
            hero["HP"] = max(1, old["HP"] * hero["MaxHP"] // old["MaxHP"])
        mx = hero["MaxHP"]
        if HEAL is None:
            hero["HP"] = min(mx, hero["HP"] + rnd_i * 2 * mx // 100 + min(turns, 8) * mx // 100 + 8 * mx // 100)
        else:
            hero["HP"] = min(mx, hero["HP"] + HEAL * mx // 100)
    return len(lineup)


# ------------------------------------------------------------------------------------------------------- pontuação

# Os cursos como o AJRPGMuscleDome os monta (o construtor dele): nível de cada round e bônus por herói, tetos levantados
COURSE_SETUP = {
    "beginner": ({"Vahn": [2, 3, 5, 17, 22, 30, 31, 45], "Noa": [1, 3, 5, 19, 22, 31, 30, 42],
                  "Gala": [3, 4, 3, 18, 22, 30, 31, 43]}, {}, False),
    "expert": ({"Vahn": [2, 27, 44, 44, 45, 24, 33, 45], "Noa": [1, 19, 47, 47, 47, 23, 31, 48],
                "Gala": [3, 24, 42, 42, 42, 22, 32, 43]}, {}, False),
    "master": ({"Vahn": [45, 27, 50, 20, 54, 57, 66, 74, 77, 82, 90, 132, 146],
                "Noa": [45, 25, 51, 19, 55, 59, 72, 88, 91, 97, 106, 152, 187],
                "Gala": [44, 27, 49, 20, 53, 56, 64, 75, 78, 81, 87, 124, 136]}, {}, True),
    "boss": ({"Vahn": [10, 14, 28, 34, 42, 50, 56, 60, 61, 62, 64, 90, 130, 185, 278],
              "Noa": [10, 13, 26, 31, 40, 48, 54, 58, 59, 60, 62, 86, 135, 195, 287],
              "Gala": [10, 16, 28, 34, 44, 52, 57, 61, 62, 63, 65, 92, 135, 190, 283]},
             {"Vahn": 80, "Noa": 95, "Gala": 65}, True),
}

# A pontuação própria (o espelho de AJRPGMuscleDome::ScoreRound; mudou aqui, muda lá)
SCORE_MULT = {"beginner": 1, "expert": 2, "master": 4, "boss": 8, "infinity": 4}
ROUND_BASE = 100       # a base do round r = ROUND_BASE * r * SCORE_MULT
SPEED_BONUS = 200      # % com 0 turnos (100% no par, 0 no dobro do par)
HEALTH_BONUS = 100     # % com o HP cheio depois da luta
PERFECT_BONUS = 50     # % sem levar dano
STYLE_BONUS = {None: 0, "Hyper": 10, "Super": 20, "Miracle": 40}   # a maior especial do round
HIT_BONUS = 100        # % com a maior combo do round (o HIT do ComboTotal) no teto do lutador; proporcional abaixo
HIT_CAP = {"Vahn": 14, "Noa": 18, "Gala": 14}   # a maior combo de cada um (a Noa encadeia mais golpes por turno)
CLEAR_BONUS = 1000     # * SCORE_MULT * % do HP no fim do curso / 100

# O par de turnos de cada round, por herói: a mediana do jogador esperto nos níveis acima (--par refaz)
PAR = {
    "beginner": {"Vahn": [2, 2, 2, 5, 3, 7, 2, 7],
                "Noa": [2, 2, 2, 3, 2, 5, 2, 6],
                "Gala": [3, 4, 6, 3, 3, 7, 2, 7]},
    "expert": {"Vahn": [2, 2, 4, 3, 2, 2, 2, 7],
              "Noa": [2, 2, 3, 2, 2, 2, 2, 5],
              "Gala": [4, 2, 3, 3, 2, 2, 2, 7]},
    "master": {"Vahn": [2, 3, 3, 3, 2, 2, 4, 6, 3, 5, 4, 6, 7],
              "Noa": [2, 3, 2, 3, 2, 2, 4, 6, 3, 4, 4, 6, 7],
              "Gala": [2, 3, 3, 3, 2, 2, 4, 5, 3, 4, 3, 6, 7]},
    "boss": {"Vahn": [4, 3, 4, 3, 3, 3, 3, 4, 2, 2, 2, 3, 3, 4, 5],
            "Noa": [3, 2, 4, 2, 3, 3, 3, 4, 2, 2, 2, 4, 4, 3, 5],
            "Gala": [4, 3, 4, 3, 3, 3, 4, 4, 2, 2, 2, 3, 3, 4, 5]},
}


def score_round(course, hero, r, par=None):
    """Os pontos de um round vencido (r = uma linha do log do run_course). par: o do inimigo sorteado, no Infinity."""
    par = par or PAR[course][hero][r["round"] - 1]
    base = ROUND_BASE * r["round"] * SCORE_MULT[course]
    speed = max(0, min(SPEED_BONUS, SPEED_BONUS * (2 * par - r["turns"]) // (2 * par)))
    health = HEALTH_BONUS * r["hp"] // r["max"]
    perfect = PERFECT_BONUS if r["taken"] == 0 else 0
    hits = HIT_BONUS * min(r["combo"], HIT_CAP[hero]) // HIT_CAP[hero]
    return base * (100 + speed + health + perfect + STYLE_BONUS[r["kind"]] + hits) // 100


def score_course(course, hero, log):
    """O total de um curso completo (None se não fechou)."""
    if not log or not all(r["won"] for r in log) or len(log) != len(PAR[course][hero]):
        return None
    last = log[-1]
    return sum(score_round(course, hero, r) for r in log) + CLEAR_BONUS * SCORE_MULT[course] * last["hp"] // last["max"]


def score_max(course):
    """O teto teórico de um curso (o que o ranking aceita no load)."""
    rounds = len(PAR[course]["Vahn"])
    top = 100 + SPEED_BONUS + HEALTH_BONUS + PERFECT_BONUS + STYLE_BONUS["Miracle"] + HIT_BONUS
    return sum(ROUND_BASE * r * SCORE_MULT[course] * top // 100 for r in range(1, rounds + 1)) + CLEAR_BONUS * SCORE_MULT[course]


def play_setup(data, kits, course, hero, player, rng):
    """Uma corrida no nível / bônus / tetos do curso. Devolve o log dos rounds."""
    levels, bonus, caps = COURSE_SETUP[course]
    global BONUS, PLAYER
    STAT_CAP.update(CAPS_RAISED if caps else {"HP": 9999, "ATK": 999, "UDF": 999, "LDF": 999, "SPD": 999, "MP": 999, "INT": 999})
    BONUS, PLAYER = bonus.get(hero, 0), player
    log = []
    run_course(data, kits[hero], course, hero, levels[hero], rng, 1, spirit_policy if player == "smart" else None, log=log)
    BONUS, PLAYER = 0, "smart"
    return log


def score_report(data, kits, courses, heroes, runs, rng, make_par):
    """A pontuação dos cursos completos, jogador esperto x casual (ou, com make_par, as tabelas de par novas)."""
    def pct(v, q):
        v = sorted(v)
        return v[min(len(v) - 1, int(q * len(v)))]
    for c in courses:
        if not make_par:
            print(f"\n== {c}: pontos de quem fecha (teto {score_max(c)})")
        for h in heroes:
            if make_par:
                turns = {}
                for _ in range(runs):
                    for r in play_setup(data, kits, c, h, "smart", rng):
                        if r["won"]:
                            turns.setdefault(r["round"], []).append(r["turns"])
                rounds = len(PAR[c][h])
                print(f'  "{c}" "{h}": {[max(1, round(sorted(turns[i])[len(turns[i]) // 2])) if i in turns else 1 for i in range(1, rounds + 1)]}')
                continue
            line = f"  {h:5}"
            for player in ("smart", "casual"):
                sc = [score_course(c, h, play_setup(data, kits, c, h, player, rng)) for _ in range(runs)]
                sc = [v for v in sc if v is not None]
                line += (f"  {player}: fecha {len(sc) * 100 // runs:3}%  p10 {pct(sc, .1):7}  mediana {pct(sc, .5):7}  p90 {pct(sc, .9):7}"
                         if sc else f"  {player}: nunca fecha")
            print(line, flush=True)


def clear_rate(data, kit, course, hero, level, rng, runs, raseru_tier, spirit):
    rounds = len(json.load(open(WAVES / f"md_{course}.json", encoding="utf-8"))["waves"])
    res = [run_course(data, kit, course, hero, level, rng, raseru_tier, spirit) for _ in range(runs)]
    return sum(1 for r in res if r == rounds) / runs, sum(res) / runs


def find_level(data, kit, course, hero, target, rng, runs, raseru_tier, spirit, lo=1, hi=99):
    hi = MAX_LEVEL if MAX_LEVEL > hi else hi
    """O menor nível que fecha o curso com pelo menos target (busca binária; a taxa cresce com o nível)."""
    while lo < hi:
        mid = (lo + hi) // 2
        if clear_rate(data, kit, course, hero, mid, rng, runs, raseru_tier, spirit)[0] >= target:
            hi = mid
        else:
            lo = mid + 1
    return lo


def find_bonus(data, kit, course, hero, level, target, rng, runs, raseru_tier, spirit, lo=0, hi=400):
    """O menor bônus (% de 5 em 5) que fecha o curso com pelo menos target naquele nível."""
    global BONUS
    lo, hi = lo // 5, hi // 5
    while lo < hi:
        mid = (lo + hi) // 2
        BONUS = mid * 5
        if clear_rate(data, kit, course, hero, level, rng, runs, raseru_tier, spirit)[0] >= target:
            hi = mid
        else:
            lo = mid + 1
    BONUS = 0
    return lo * 5


# -------------------------------------------------------------------------------------------------------- Infinity

INFINITY = WAVES / "md_infinity.json"
# As lutas do treino (não são de verdade); o Koru e o Rogue (vivem de um script que a luta ainda não tem: o Rogue levaria 17 turnos);
# o Juggernaut (fora do modo, como no Boss); a Lapis (nem no level 400 há um nível justo)
INFINITY_OUT = {"tetsu_training", "tetsu_rematch", "koru", "rogue", "cort_juggernaut", "lapis"}
# Níveis justos postos à mão, depois do teste no jogo: o Caruban é o primeiro chefe e vinha fácil no medido (16, 17, 15)
INFINITY_HAND = {"caruban": {"vahn": [14, 29, 7], "noa": [13, 24, 5], "gala": [13, 24, 6]}}


def fair_levels(args):
    """(inimigo, herói) -> [nível justo, nível máximo, par]. Justo = vence 95% e a mediana sai com 70% do HP; máximo = o último
    que ainda não resolve em 1 turno; par = a mediana de turnos no justo. O MAX_LEVEL e os tetos são os do Infinity."""
    global MAX_LEVEL
    key, hero = args
    MAX_LEVEL = 500
    STAT_CAP.update(CAPS_RAISED)
    data = Data()
    kit = HeroKit(data, hero)
    seen = {}

    def at(level, n=20):
        if level not in seen:
            rng = random.Random(5)
            turns, lost, wins = [], [], 0
            for q in range(n):
                h = make_hero(data, hero, level, rng, 1)
                h["AP"] = q * 13 % 81
                won, t = fight(h, kit, make_enemy(data, key), rng, spirit_policy)
                wins += won
                turns.append(t)
                lost.append(100 - 100 * h["HP"] // h["MaxHP"] if won else 100)
            turns.sort()
            lost.sort()
            seen[level] = (wins / n, lost[n // 2], sum(t == 1 for t in turns) / n, turns[n // 2])
        return seen[level]

    def first(ok):
        lo, hi = 1, 400
        while lo < hi:
            mid = (lo + hi) // 2
            lo, hi = (lo, mid) if ok(at(mid)) else (mid + 1, hi)
        return lo

    fair = first(lambda v: v[0] >= 0.95 and v[1] <= 30)
    top = first(lambda v: v[2] > 0.1) - 1
    return key, hero, [fair, top, max(at(fair)[3], 1)]


def write_infinity_pool():
    """Regrava as listas do md_infinity.json; as regras (rules) que já estão no arquivo ficam."""
    data = Data()
    keys = [k for k in data.enemies if k not in INFINITY_OUT]
    with multiprocessing.Pool(max(1, multiprocessing.cpu_count() - 1)) as pool:
        found = pool.map(fair_levels, [(k, h) for h in HEROES for k in keys], chunksize=4)
    save_infinity_pool(data, found, json.load(open(INFINITY, encoding="utf-8"))["rules"])


def save_infinity_pool(data, found, rules):
    table = {}
    for key, hero, v in found:
        table.setdefault(key, {})[hero.lower()] = v
    table.update({k: v for k, v in INFINITY_HAND.items() if k in table})
    mean = {k: sum(v[0] for v in t.values()) / len(t) for k, t in table.items()}
    boss = [k for k in table if data.enemies[k]["bIsBoss"] == "True"]
    # Fraco demais para durar 2 turnos no nível justo dele: fica fora
    common = [k for k in table if k not in boss and all(v[0] <= v[1] for v in table[k].values())]
    order = lambda ks: sorted(ks, key=lambda k: (mean[k], k))
    rows = lambda ks: ",\n".join("    " + json.dumps({"key": k, **table[k]}) for k in order(ks))
    INFINITY.write_text('{\n  "name": "Muscle Dome - Infinity",\n  "rules": ' + json.dumps(rules) + ',\n  "enemies": [\n' + rows(common)
                        + '\n  ],\n  "bosses": [\n' + rows(boss) + "\n  ]\n}\n", encoding="utf-8", newline="\n")
    print(f"{INFINITY.name}: {len(common)} inimigos e {len(boss)} chefes")


def infinity_pick(pool, hero, r, last, rng):
    """O inimigo do round r (o espelho de AJRPGMuscleDome::AddInfinityRound; mudou aqui, muda lá)."""
    rules, h = pool["rules"], hero.lower()
    if r % rules["bossEvery"] == 0:
        i = r // rules["bossEvery"] - 1
        bosses = pool["bosses"]
        return bosses[i] if i < len(bosses) else rng.choice(bosses[len(bosses) // 2:])
    want = min(rules["ladderTop"], 1 + r * (rules["ladderTop"] - 1) / rules["ladderRounds"])
    free = [e for e in pool["enemies"] if e["key"] not in last]
    near = [e for e in free if abs(e[h][0] - want) <= rules["window"]]
    return rng.choice(near) if near else min(free, key=lambda e: abs(e[h][0] - want))


def infinity_level(pool, hero, enemy, r):
    rules = pool["rules"]
    fair, top, _ = enemy[hero.lower()]
    slack = max(rules["minSlack"], rules["slack"][hero.lower()] - rules["slackDrop"] * r)
    return max(1, min(top, int(fair * slack / 100 + 0.5)))


def run_infinity(data, kit, pool, hero_key, rng, spirit, limit=300):
    """Uma corrida sem fim: (round em que caiu, turnos, pontos, lutas de 1 turno, caiu num chefe)."""
    rules = pool["rules"]
    share, ap, turns_all, points, quick, last, r = 1.0, 0, 0, 0, 0, [], 0
    while r < limit:
        r += 1
        enemy = infinity_pick(pool, hero_key, r, last, rng)
        last = (last + [enemy["key"]])[-rules["noRepeat"]:]
        hero = make_hero(data, hero_key, infinity_level(pool, hero_key, enemy, r), rng, 1)
        hero["HP"], hero["AP"] = max(1, int(hero["MaxHP"] * share)), ap
        st = {}
        won, turns = fight(hero, kit, make_enemy(data, enemy["key"]), rng, spirit, stats=st)
        turns_all += turns
        quick += turns == 1
        boss = r % rules["bossEvery"] == 0
        if not won:
            return r, turns_all, points, quick, boss
        row = dict(round=r, turns=turns, hp=hero["HP"], max=hero["MaxHP"], **st)
        points += score_round("infinity", hero_key, row, enemy[hero_key.lower()][2])
        share = min(1.0, hero["HP"] / hero["MaxHP"] + (rules["bossHeal"] if boss else rules["heal"]) / 100)
        ap = hero["AP"]
    return r, turns_all, points, quick, False


def infinity_job(args):
    global MAX_LEVEL, PLAYER
    hero, player, runs, seed = args
    MAX_LEVEL, PLAYER = 500, player
    STAT_CAP.update(CAPS_RAISED)
    data, pool, rng = Data(), json.load(open(INFINITY, encoding="utf-8")), random.Random(seed)
    kit = HeroKit(data, hero)
    return [run_infinity(data, kit, pool, hero, rng, spirit_policy if player == "smart" else None) for _ in range(runs)]


def infinity_report(heroes, runs, seed):
    jobs = [(h, p, max(1, runs // 4), seed + i) for h in heroes for p in ("smart", "casual") for i in range(4)]
    with multiprocessing.Pool(max(1, multiprocessing.cpu_count() - 1)) as pool:
        out = pool.map(infinity_job, jobs, chunksize=1)
    print("Infinity: round em que cai (10% / mediana / 90% / melhor), turnos, pontos, lutas de 1 turno, quedas em chefe")
    for h in heroes:
        for p in ("smart", "casual"):
            res = [x for job, part in zip(jobs, out) if job[:2] == (h, p) for x in part]
            q = lambda i, f: sorted(x[i] for x in res)[int(f * (len(res) - 1))]
            print(f"  {h:5} {p:6} {q(0, .1):3} {q(0, .5):3} {q(0, .9):3} {q(0, 1):3}   {q(1, .5):4} turnos  {q(2, .5):7} (melhor {q(2, 1):7})"
                  f"  1 turno {100 * sum(x[3] for x in res) / sum(x[0] for x in res):3.0f}%  chefe {100 * sum(x[4] for x in res) // len(res):3}%")


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--course", choices=COURSES + ["all"], default="all")
    ap.add_argument("--hero", choices=HEROES + ["all"], default="all")
    ap.add_argument("--levels", default="5-60", help="a-b, passo 5, ou um nível só")
    ap.add_argument("--step", type=int, default=5)
    ap.add_argument("--runs", type=int, default=300)
    ap.add_argument("--raseru", type=int, default=1, help="tier do Ra-Seru (o ATK dele entra nas Arts)")
    ap.add_argument("--no-spirit", action="store_true", help="nunca faz Spirit (o auto-battle agressivo puro)")
    ap.add_argument("--detail", action="store_true", help="uma corrida, round a round")
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--max-level", type=int, default=99, help="o teto de nível da busca (o jogo vai até 500)")
    ap.add_argument("--raise-caps", action="store_true", help="tetos levantados como no New Game+ (HP 99999, o resto 9999; AGL 280)")
    ap.add_argument("--bonus", type=int, default=0, help="%% a mais no HP, ATK, UDF, LDF e SPD do lutador")
    ap.add_argument("--find", choices=["level", "bonus"], help="acha o nível (ou o bônus no nível de --levels) que fecha com --target")
    ap.add_argument("--target", type=float, default=0.5, help="a chance de fechar o curso procurada (0..1)")
    ap.add_argument("--heal", type=int, help="%% do HP máximo devolvido por round vencido (no lugar da fórmula original)")
    ap.add_argument("--boss-profile", choices=["A", "B"], default="B", help="B = chefe como luta roteirizada (o remake hoje)")
    ap.add_argument("--json", help="grava os resultados neste arquivo")
    ap.add_argument("--score", action="store_true", help="a pontuação própria nos níveis do jogo (COURSE_SETUP): esperto x casual")
    ap.add_argument("--par", action="store_true", help="refaz as tabelas de par de turnos (PAR) nos níveis do jogo")
    ap.add_argument("--infinity", action="store_true", help="simula o Infinity com o md_infinity.json")
    ap.add_argument("--infinity-pool", action="store_true", help="mede de novo os inimigos do Infinity e regrava o md_infinity.json")
    args = ap.parse_args()

    if args.infinity_pool:
        write_infinity_pool()
        return
    if args.infinity:
        infinity_report(HEROES if args.hero == "all" else [args.hero], args.runs, args.seed)
        return

    global BOSS_PROFILE, HEAL, BONUS
    BOSS_PROFILE = args.boss_profile
    HEAL = args.heal
    BONUS = args.bonus
    global MAX_LEVEL
    MAX_LEVEL = args.max_level
    if args.raise_caps:
        STAT_CAP.update(CAPS_RAISED)
    data = Data()
    rng = random.Random(args.seed)
    courses = COURSES if args.course == "all" else [args.course]
    heroes = HEROES if args.hero == "all" else [args.hero]
    if "-" in args.levels:
        a, b = (int(v) for v in args.levels.split("-"))
        levels = list(range(a, b + 1, args.step))
    else:
        levels = [int(args.levels)]
    spirit = None if args.no_spirit else spirit_policy
    kits = {h: HeroKit(data, h) for h in heroes}

    if args.score or args.par:
        score_report(data, kits, courses, heroes, args.runs, rng, args.par)
        return

    if args.find:
        for c in courses:
            for h in heroes:
                if args.find == "level":
                    lv = find_level(data, kits[h], c, h, args.target, rng, args.runs, args.raseru, spirit)
                    rate, avg = clear_rate(data, kits[h], c, h, lv, rng, args.runs * 2, args.raseru, spirit)
                    print(f"{c:9} {h:5} nível {lv:3}: {rate * 100:4.0f}% ({avg:4.1f} rounds)", flush=True)
                else:
                    b = find_bonus(data, kits[h], c, h, levels[0], args.target, rng, args.runs, args.raseru, spirit)
                    BONUS = b
                    rate, avg = clear_rate(data, kits[h], c, h, levels[0], rng, args.runs * 2, args.raseru, spirit)
                    BONUS = 0
                    print(f"{c:9} {h:5} nível {levels[0]} +{b:3}%: {rate * 100:4.0f}% ({avg:4.1f} rounds)", flush=True)
        return

    if args.detail:
        for c in courses:
            for h in heroes:
                for lv in levels:
                    print(f"{c} {h} lv{lv}:")
                    run_course(data, kits[h], c, h, lv, rng, args.raseru, spirit, detail=True)
        return

    out = {}
    for c in courses:
        rounds = len(json.load(open(WAVES / f"md_{c}.json", encoding="utf-8"))["waves"])
        print(f"\n== {c} ({rounds} rounds): % de fechar o curso (média de rounds vencidos)")
        print("  nível " + "".join(f"{h:>16}" for h in heroes))
        for lv in levels:
            line = f"  {lv:5} "
            for h in heroes:
                res = [run_course(data, kits[h], c, h, lv, rng, args.raseru, spirit) for _ in range(args.runs)]
                win = sum(1 for r in res if r == rounds) / len(res)
                avg = sum(res) / len(res)
                out.setdefault(c, {}).setdefault(h, {})[lv] = {"win": win, "avg_rounds": avg}
                line += f"{win * 100:9.0f}% ({avg:4.1f})"
            print(line)
    if args.json:
        Path(args.json).write_text(json.dumps(out, indent=1), encoding="utf-8")


if __name__ == "__main__":
    main()
