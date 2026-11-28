"""B02-S1 card ecology audit (A10/A11). Read-only.

Combines
  * L1 facts computed from SourceData/Demo/content.json (rarity, host constraints, vocab supply, hosts without a native
    direct hit) and the code column of docs/demo/CONTENT_AND_BALANCE.md;
  * DESIGN tables (human judgement, labelled as such) classifying every build card and the archetype map.
Writes card_ecology.json next to this file and prints a summary.

Run: python -B docs/research/gameplay/reconstruction/batch-02/A10-A11/card_ecology.py
"""
from __future__ import annotations

import json
import pathlib
import re
import sys
from collections import Counter, defaultdict

HERE = pathlib.Path(__file__).resolve().parent
ROOT = next(p for p in HERE.parents if (p / "SourceData" / "Demo" / "content.json").exists())
sys.path.insert(0, str(ROOT / "Scripts"))
from DemoContent import ability_vocab  # noqa: E402  (spec §6.3 compiler rule, reused rather than re-derived)

CONTENT = json.loads((ROOT / "SourceData" / "Demo" / "content.json").read_text(encoding="utf-8"))
BALANCE = (ROOT / "docs" / "demo" / "CONTENT_AND_BALANCE.md").read_text(encoding="utf-8")
NAMES = {row["id"]: row["name_text"] for row in CONTENT["display"]}
ABILITIES = {a["id"]: a for a in CONTENT["abilities"]}
CARD_CODE = {cid: code for code, cid in re.findall(r"^\| ([AKDYU]\d\d) \| `(card_[a-z_]+)` \|", BALANCE, flags=re.M)}
SKILL_ID = {}
for _code, _aid in re.findall(r"^\| ([SN]\d\d?) \| `(active_[a-z_]+)` ", BALANCE, flags=re.M):
    SKILL_ID.setdefault(_code, _aid)

# ---------------------------------------------------------------- DESIGN: card classification
# axis:  Q = 质变（改变操作、战斗形态、连招或站位） C = 条件/节奏（改变决策或时机，不改变操作） N = 数值/挂件
# dims (Q only): op 操作 · form 形态/威胁类型 · combo 连招 · pos 站位
# flags: TRAP 可装但常空转 · NARROW 触发源窄 · AUTO 无决策常驻 · UNB 无上限成长/放大 · OUTLIER 已知离群组合 ·
#        R11 不排除追加打击（LDCombatCards.cpp A01/A02 段无 bExtraStrike 判断）
# owner: S1 本会话；S3 属性/关键石/急速；S4 元素/勋章；S5 劲/强化（交叉写两个，第一个为主）
DESIGN = {
    "A01": ("N", "", "R11", "S5", "第 3 段回劲；A06/A07/A09 复制品各回一次"),
    "A02": ("C", "", "R11", "S1", "普攻穿插技能的节奏件；每个复制品各减一次"),
    "A03": ("C", "", "", "S1", "桥：第 3 段=每个已学技能各一次技能命中；配 K01×N 成为普攻驱动的冷却引擎"),
    "A04": ("Q", "pos", "", "S1", "第 3 段推人，配 Y08 撞墙/撞人"),
    "A05": ("Q", "form,op,pos", "", "S1", "普攻 T1 锁定 → 可躲飞行物（T3）：风筝"),
    "A06": ("N", "", "", "S1", "第 3 段多一次命中，放大命中触发"),
    "A07": ("Q", "form,pos", "", "S1", "第 3 段单体 → 160° 横扫，混战站位"),
    "A08": ("Q", "combo", "", "S1", "第 3 段自动放 Q（45%）：Q 的选择决定普攻形态"),
    "A09": ("N", "", "UNB,OUTLIER", "S1", "攻速转多打一下，可超过 100%（T01-05）"),
    "A10": ("N", "", "", "S1", "低攻速加伤；与 U03 构成慢重拳身份"),
    "A11": ("N", "", "", "S3", "法强进普攻（混合底盘）"),
    "A12": ("C", "", "UNB", "S1", "盯一个人打；攻速无上限（T01-05）"),
    "A13": ("N", "", "AUTO,UNB", "S1", "整局成长"),
    "A14": ("N", "", "AUTO", "S1", "普攻破防"),
    "K01": ("C", "", "TRAP", "S1", "技能循环引擎（冷却缩减，不是急速属性）"),
    "K02": ("N", "", "TRAP", "S5", "宿主命中回劲"),
    "K03": ("C", "", "TRAP", "S1", "收割时机；FFA 第三方"),
    "K04": ("Q", "combo", "TRAP", "S1", "强制 A→B 出招顺序"),
    "K05": ("Q", "combo", "", "S1", "控制 → 爆发；限控制宿主"),
    "K06": ("Q", "form", "", "S1", "技能变两拍（0.6 s 后自动重放 60%）"),
    "K07": ("Q", "form", "", "S1", "判定 ×1.6：T2/T3 被压回 T1（威胁合同警报）"),
    "K08": ("N", "", "", "S5", "冷却换劲耗；强化开关下技能不耗劲 → 代价消失"),
    "K09": ("C", "", "TRAP", "S1", "少放、放重"),
    "K10": ("Q", "pos", "", "S1", "站远打；限指向/飞行物宿主"),
    "K11": ("N", "", "", "S1", "控制时长 +40%（控制链 C-10）；限控制宿主"),
    "K12": ("N", "", "", "S5", "生命付劲；强化开关下技能不耗劲 → 失去意义"),
    "K13": ("N", "", "TRAP", "S1", "技能吃攻击力"),
    "K14": ("Q", "combo", "TRAP", "S1", "先起盾再打：护盾 → 伤害"),
    "K15": ("N", "", "TRAP", "S1", "宿主吸血"),
    "K16": ("C", "", "UNB,OUTLIER,TRAP", "S1", "就绪后憋着不放；无上限乘区"),
    "K17": ("N", "", "UNB,OUTLIER,TRAP", "S1", "按命中次数成长：多段宿主成长倍速"),
    "K18": ("C", "", "TRAP", "S1", "把宿主放在循环最后"),
    "K25": ("C", "", "", "S4", "反应 → 宿主冷却"),
    "D01": ("Q", "op,pos", "", "S1", "撞参赛者刷新冲刺：冲刺成为进攻键（构筑层，M-07 允许）"),
    "D02": ("C", "", "", "S1", "冲刺开团减全技能冷却"),
    "D03": ("C", "", "", "S1", "冲刺 → 下一拳；D04 删除后唯一的冲刺后奖励"),
    "D05": ("Q", "op", "", "S1", "两段冲刺，可中途改向"),
    "D06": ("Q", "pos,form", "", "S1", "穿人：冲刺从逃生变为穿阵"),
    "D07": ("Q", "form", "", "S1", "冲刺变武器（撞开）"),
    "D08": ("Q", "op", "", "S5", "冲刺耗劲换 ×0.4 冷却"),
    "D10": ("Q", "pos", "", "S1/S4", "冲刺画冰带（地形绘制）"),
    "D11": ("Q", "pos,combo", "", "S1", "把自己的地面/区域/陷阱拖到脚下"),
    "Y01": ("N", "", "AUTO", "S1", "反伤；多段攻击的硬反制"),
    "Y02": ("C", "", "", "S1/S5", "击杀/助攻 → 全技能刷新（+劲回满）"),
    "Y03": ("C", "", "AUTO", "S1", "斩杀线 2 s 锁 1 点伤害"),
    "Y04": ("N", "", "", "S5/S4", "反应回劲"),
    "Y05": ("C", "", "", "S4", "反应后挂新元素"),
    "Y06": ("C", "", "AUTO", "S1", "护盾被打破 → 爆炸"),
    "Y07": ("N", "", "AUTO", "S1", "受击护盾"),
    "Y08": ("Q", "pos,combo", "", "S1", "击退撞墙眩晕/撞人互伤：台球"),
    "Y09": ("N", "", "", "S1", "技能暴击"),
    "Y10": ("N", "", "", "S1", "技能吸血"),
    "Y12": ("Q", "pos", "", "S1", "每种放置物多一份：交叉火力/砌墙"),
    "Y13": ("N", "", "AUTO", "S3", "护甲 → 生命"),
    "Y14": ("N", "", "AUTO", "S1", "溢出治疗 → 护盾"),
    "Y15": ("C", "", "", "S1", "残血攻速"),
    "Y16": ("N", "", "", "S5/S3", "急速 → 技能回劲"),
    "Y17": ("N", "", "AUTO", "S1", "普攻吸血"),
    "Y18": ("N", "", "AUTO", "S3", "移速 → 伤害，无维持要求（伪移动流）"),
    "Y19": ("N", "", "AUTO,UNB", "S1", "治疗 → 永久生命"),
    "Y20": ("N", "", "UNB", "S1", "击杀永久双攻"),
    "Y21": ("N", "", "AUTO,UNB", "S1", "被控永久双抗（唯一 controlled 消费者）"),
    "Y22": ("C", "", "UNB,OUTLIER", "S1", "不出伤害蓄力，首击放大"),
    "Y23": ("Q", "pos", "NARROW", "S1", "站在自己的地面状态上成长"),
    "Y24": ("N", "", "AUTO", "S1", "记账"),
    "Y25": ("C", "", "", "S4", "元素光环"),
    "Y26": ("N", "", "", "S4", "元素时长"),
    "Y27": ("N", "", "", "S4", "反应伤害"),
    "Y28": ("N", "", "", "S4", "灼烧上限"),
    "Y29": ("N", "", "", "S4", "灼烧 → 护盾"),
    "U01": ("N", "", "", "S3", "法强 → 攻速、急速 → 普攻伤害"),
    "U02": ("Q", "form,combo", "", "S1/S4", "技能后两拳变 280 cm 剑气（带宿主元素）"),
    "U03": ("Q", "form", "", "S1", "锁 0.75 攻速，溢出转伤害与击退：慢重拳"),
    "U04": ("Q", "pos", "NARROW", "S1", "弹道越远越痛"),
    "U05": ("Q", "op,pos", "", "S1", "站定架枪 +160 cm 射程"),
    "U06": ("Q", "form", "", "S1", "冲刺碰撞按速度/距离伤害，撞墙返冷却"),
    "U08": ("Q", "pos", "NARROW,TRAP", "S1/S4", "冰面滑行割裂"),
    "U09": ("N", "", "", "S1", "额外生命 → 第 3 段/自身圈伤害"),
    "U10": ("N", "", "", "S1", "额外生命 → 范围；抗击退"),
    "U11": ("C", "", "", "S1", "姿态期反伤加成：站着逼打"),
    "U12": ("C", "", "", "S1", "叠盾迸射破片"),
    "U13": ("C", "", "", "S1", "残血增伤增疗"),
    "U14": ("C", "", "", "S4", "满层灼烧/馊结算"),
    "U15": ("Q", "combo,pos", "NARROW", "S1", "风扇吹过自己的火场/毒雾/水洼 → 风暴；书包吃生命"),
    "U16": ("Q", "combo", "", "S1/S5", "技能 ↔ 普攻交替（双阈值）"),
}
REMOVED = {"Y11": "气短", "D04": "闪完就打", "D09": "越躲越快", "U07": "幻影脱壳"}
# DESIGN: skill cards whose effect needs the host's native direct hit ("这个技能命中"/cast-ledger damage factors).
NEEDS_HOST_HIT = ["K01", "K02", "K03", "K04", "K09", "K13", "K14", "K15", "K16", "K17", "K18", "K25"]
# DESIGN: narrow-trigger supply (what in content produces the trigger).
SUPPLY = {
    "U08": "冰面：N1 2A 路径（2A/3A1/3A2）、D10、水洼+冻转换（水洼来自融化反应）",
    "Y23": "自己的地面状态：N1 2A 冰、N3 毒雾、N4 3B2 火场、D10 冰带、反应生成的水洼（S08 区域不是地面状态）",
    "U15": "风暴：N2 风扇 + 自己的火场/毒雾/水洼；书包部分：N4",
    "U04": "飞行物：S06、N3 弹道，A05 飞行普攻",
}

# ---------------------------------------------------------------- DESIGN: archetype map
# id, name, play change, core card codes, gate skills (any of), status, party value, threat type
ARCHETYPES = [
    ("gatling", "千厘加特林", "普攻变远程多段（A05/N5/U02）", ["A05", "A09", "A12", "U04"], ["S17", "N5"], "成型", "低", "T1→T3 普攻"),
    ("mallet", "千斤重锤", "慢重拳 + 击退，抓招架窗口", ["U03", "A10", "A04", "Y08"], ["S05", "S17"], "成型（U03 稀有）", "高", "T1 重击"),
    ("spell_engine", "技能永动机", "QWE 互减冷却轮转", ["K01", "A03", "K18", "K06"], [], "成型", "中", "随技能"),
    ("spellblade", "文武魔剑", "技能 ↔ 普攻交替（剑气）", ["U02", "U16", "A11", "U01"], [], "成型", "中", "T1 + 剑气"),
    ("control_chain", "控制连锁", "控制 → 爆发/延长控制", ["K05", "K11", "K04", "Y08"], ["S02", "N1", "S01", "S09"], "成型（旧矩阵未列）", "高", "T1 硬控"),
    ("artillery", "憋大招一击", "脱战蓄力，一发首击", ["Y22", "K16", "K09", "Y09"], ["S18", "S08"], "成型；破格靠 3 张传说/稀有", "中", "T3/T4"),
    ("billiards", "台球击退", "推人撞墙/撞人", ["Y08", "A04", "D07"], ["S01", "S09", "S13", "N2"], "成型", "最高", "T1 + 墙"),
    ("dash", "冲刺列车", "冲刺当进攻键，穿阵", ["D01", "D06", "D07", "U06"], ["S13", "S03", "S11"], "成型（D01 稀有）", "高", "T1 接触"),
    ("shield", "反应装甲肉山", "叠盾 → 破片/碎盾/耗盾打人", ["U12", "Y06", "K14", "Y07"], ["S22", "S14", "S13"], "成型", "中", "D → T1"),
    ("hedgehog", "铁刺猬", "嘲讽/架盾逼打反伤", ["Y01", "U11"], ["S15", "S16", "S05"], "成型；门技能全不在开局池", "中", "D → T5"),
    ("blood", "血魔残血", "控血线、吸血、死扛", ["Y17", "Y15", "U13", "Y03"], [], "成型", "中", "—"),
    ("turf", "违章阵地", "放置物封路、改地形", ["Y12", "D11", "Y23", "U15", "U08", "D10"], ["N4", "N2", "S19", "N6", "S08", "N1"], "半截：触发源窄、0 稀有", "最高", "T5"),
    ("reaper", "收割滚雪球", "抓残血刷新", ["Y02", "K03", "Y20"], ["S03", "S02"], "伪：单挑死前零收益", "高（FFA 第三方）", "—"),
]


def resolved_paths(ability: dict) -> dict[str, dict]:
    """Seven branch paths with their resolved op lists (add/remove patches; set/scale keep the op)."""
    chains = {"1": [], "2A": ["2A"], "3A1": ["2A", "3A1"], "3A2": ["2A", "3A2"], "2B": ["2B"], "3B1": ["2B", "3B1"],
              "3B2": ["2B", "3B2"]}
    out = {}
    for name, chain in chains.items():
        ops = [e["op"] for e in ability["effects"]]
        for rank in chain:
            for patch in ability["ranks"][rank]["patches"]:
                eff = patch.get("effect")
                if patch["op"] == "add" and isinstance(eff, dict):
                    ops.append(eff["op"])
                if patch["op"] == "remove" and isinstance(eff, str) and eff in ops:
                    ops.remove(eff)
        out[name] = {**ability, "effects": [{"op": op} for op in ops]}
    return out


# L1: ops that commit a native direct hit (LDCombatDirector.h IsNativeDirectHit): damage, zone_damage (zone pulses,
# LDCombatMechanicsDirector.cpp:604), frenzy_waves (N5, LDCombatActions.cpp:1449, now with a cast ledger), parry_stance
# (S05 counter, LDCombatEffects.cpp:541), brace (S16 answer, LDCombatElementsDirector.cpp:854).
HITTING_OPS = {"damage", "zone_damage", "frenzy_waves", "parry_stance", "brace"}


def main() -> int:
    cards = [c for c in CONTENT["cards"] if c["form"] != "medal"]
    medals = [c for c in CONTENT["cards"] if c["form"] == "medal"]
    by_code = {CARD_CODE[c["id"]]: c for c in cards}
    drift = sorted(set(by_code) ^ set(DESIGN))
    if drift:
        raise SystemExit(f"DESIGN table out of sync with content: {drift}")
    rarity = {100: "普通", 22: "稀有", 6: "传说"}

    rows = []
    for code in sorted(by_code):
        c = by_code[code]
        axis, dims, flags, owner, note = DESIGN[code]
        rows.append({
            "code": code, "id": c["id"], "name": NAMES[c["id"]], "form": c["form"], "type": c["type"],
            "rarity": rarity[c.get("drop_weight", 100)], "weight": c.get("drop_weight", 100), "vocab": c["vocab"],
            "ops": [e["op"] for e in c["effects"]], "axis": axis, "dims": [d for d in dims.split(",") if d],
            "flags": [f for f in flags.split(",") if f], "owner": owner, "note": note, "supply": SUPPLY.get(code, ""),
        })

    total_w = sum(r["weight"] for r in rows)
    axis_weight = Counter()
    rarity_axis = defaultdict(Counter)
    flags = defaultdict(list)
    for r in rows:
        axis_weight[r["axis"]] += r["weight"]
        rarity_axis[r["rarity"]][r["axis"]] += 1
        for f in r["flags"]:
            flags[f].append(r["code"])

    # Vocab supply over all 168 branch paths (approximation: branch target-mode patches are ignored).
    skill_vocab = Counter()
    hostless = {}
    for aid, a in ABILITIES.items():
        words = set()
        missing_hit = []
        for path, resolved in resolved_paths(a).items():
            words.update(ability_vocab(resolved))
            if not {e["op"] for e in resolved["effects"]} & HITTING_OPS:
                missing_hit.append(path)
        skill_vocab.update(words)
        if missing_hit:
            hostless[aid] = {"name": NAMES[aid], "opening": a.get("opening", False), "paths_without_native_hit": missing_hit}
    card_vocab = Counter(v for r in rows for v in r["vocab"])
    orphans = {v: n for v, n in card_vocab.items() if skill_vocab[v] == 0}

    archetypes = []
    for a in ARCHETYPES:
        row = dict(zip(("id", "name", "play", "core", "gate_skills", "status", "party", "threat"), a))
        row["gate_non_opening"] = [s for s in row["gate_skills"] if not ABILITIES[SKILL_ID[s]].get("opening")]
        row["core_rarity"] = {c: rarity[by_code[c].get("drop_weight", 100)] for c in row["core"]}
        archetypes.append(row)

    summary = {
        "cards": len(rows), "medals": len(medals),
        "by_form": dict(Counter(r["form"] for r in rows)), "by_type": dict(Counter(r["type"] for r in rows)),
        "by_rarity": dict(Counter(r["rarity"] for r in rows)),
        "axis_count": dict(Counter(r["axis"] for r in rows)),
        "axis_weight_share": {k: round(v / total_w, 3) for k, v in axis_weight.items()},
        "rarity_axis": {k: dict(v) for k, v in rarity_axis.items()},
        "q_dims": dict(Counter(d for r in rows for d in r["dims"])),
        "flags": {k: sorted(v) for k, v in sorted(flags.items())},
        "owners_primary": dict(Counter(r["owner"].split("/")[0] for r in rows)),
        "orphan_vocab_no_skill_producer": orphans,
        "hosts_without_native_hit": hostless,
        "skill_cards_needing_host_hit": NEEDS_HOST_HIT,
        "removed": REMOVED,
    }
    out = {"summary": summary, "cards": rows, "archetypes": archetypes}
    (HERE / "card_ecology.json").write_text(json.dumps(out, ensure_ascii=False, indent=1) + "\n", encoding="utf-8")
    print(json.dumps(summary, ensure_ascii=False, indent=1))
    for a in archetypes:
        print(a["name"], "| non-opening gates:", a["gate_non_opening"], "| core:", a["core_rarity"])
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
