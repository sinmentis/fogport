"""Summarize 淫人王 telemetry logs (RunDemoOpponentCheck.ps1 -Brawl) into BrawlSummary.json.

Reads the LD_BRAWL_* lines of every *.log in the evidence folder: one log is one tournament. Per roster opponent it counts
duels, wins, knockouts, balls by how they ended, ball length and placements; per tournament it keeps the champion and the
places. Over all runs it adds the 15 pairings (balls, ends, median length, who takes the balls) and the ring-outs (rails up
or down, pushed or walked), every skill's outcome by the distance it was cast at, how often a whiffed E or parry was punished and
how much of the balls nobody had a skill in reach. It describes the runs and judges nothing (no balance verdict).
"""
from __future__ import annotations

import json
import re
import statistics
import sys
from pathlib import Path

# The casting distances of the skill table, cm.
BANDS = (150, 300, 450, 600)

FIELD = re.compile(r"(\w+)=(\S+)")


def fields(line: str, tag: str) -> dict[str, str]:
    return dict(FIELD.findall(line.split(tag, 1)[1]))


def band(gap: str | None) -> str:
    cm = int(float(gap)) if gap not in (None, "", "-1") else None
    if cm is None:
        return "unknown"
    return next((f"<{top}" for top in BANDS if cm < top), f">={BANDS[-1]}")


def summarize(folder: Path) -> dict:
    tournaments = []
    pairings: dict[tuple[str, str], dict] = {}
    outs: list[dict[str, str]] = []
    ball_wins: dict[str, list[int]] = {}
    seats: dict[str, dict] = {}
    casts: dict[tuple[str, str], dict] = {}
    openings = {"e_whiff": 0, "e_whiff_punished": 0, "parry_whiff": 0, "parry_whiff_punished": 0}
    feints: dict[str, int] = {}
    reach = {"ball_ms": 0, "nobody_ms": 0}
    for log in sorted(folder.glob("*.log")):
        names: dict[str, str] = {}
        duels, balls, kos, starts = [], [], 0, []
        result = None
        # Who stands open now and why (an E or a parry that caught nothing), until a blow is logged as its punish.
        open_kind: dict[str, str] = {}
        for line in log.read_text(encoding="utf-8", errors="replace").splitlines():
            if "LD_BRAWL_ROSTER " in line:
                f = fields(line, "LD_BRAWL_ROSTER")
                names[f["contender"]] = f["name"]
                row = seats.setdefault(f["name"], {"family": f["family"], "duels": 0, "wins": 0, "kos_for": 0,
                                                    "kos_against": 0, "places": [], "championships": 0})
                row["family"] = f["family"]
            elif "LD_BRAWL_BALL " in line:
                balls.append(fields(line, "LD_BRAWL_BALL"))
            elif "LD_BRAWL_DUEL " in line:
                duels.append(fields(line, "LD_BRAWL_DUEL"))
            elif "LD_BRAWL_START_STATS " in line:
                starts.append(line.split("LD_BRAWL_START_STATS", 1)[1].split(" ", 2)[2].strip())
            elif "LD_BRAWL_KO " in line:
                kos += 1
            elif "LD_BRAWL_RINGOUT " in line:
                outs.append(fields(line, "LD_BRAWL_RINGOUT"))
            elif "LD_DUEL_CAST " in line:
                f = fields(line, "LD_DUEL_CAST")
                row = casts.setdefault((names.get(f["src"], f["src"]), f["active"]), {"face": f["face"], "slot": int(f["slot"]), "bands": {}})
                cell = row["bands"].setdefault(band(f.get("gap_cm")), {})
                cell[f["outcome"]] = cell.get(f["outcome"], 0) + 1
                if f["slot"] == "2" and f["outcome"] not in ("hit", "laid"):
                    openings["e_whiff"] += 1
            elif "LD_DUEL_RECOVER " in line:
                f = fields(line, "LD_DUEL_RECOVER")
                if f["slot"] == "2" and f["laid"] == "0":
                    open_kind[f["src"]] = "e_whiff"
            elif "LD_DUEL_PARRY " in line and "outcome=whiff" in line:
                openings["parry_whiff"] += 1
                open_kind[fields(line, "LD_DUEL_PARRY")["body"]] = "parry_whiff"
            elif "LD_DUEL_PUNISH " in line:
                kind = open_kind.pop(fields(line, "LD_DUEL_PUNISH")["body"], None)
                if kind:
                    openings[f"{kind}_punished"] += 1
            elif "LD_DUEL_FEINT " in line:
                via = fields(line, "LD_DUEL_FEINT")["via"]
                feints[via] = feints.get(via, 0) + 1
            elif "LD_BRAWL_RESULT " in line:
                result = fields(line, "LD_BRAWL_RESULT")
        if not names:
            continue
        name = lambda cid: names.get(cid, cid)
        for d in duels:
            winner, loser = name(d["winner"]), name(d["loser"])
            won, lost = (int(x) for x in d["ko"].split("-"))
            drawn = d.get("draw") == "1"
            for who, k_for, k_against, win in ((winner, won, lost, 0 if drawn else 1), (loser, lost, won, 0)):
                row = seats.get(who)
                if row is None:
                    continue
                row["duels"] += 1
                row["wins"] += win
                row["draws"] = row.get("draws", 0) + (1 if drawn else 0)
                row["kos_for"] += k_for
                row["kos_against"] += k_against
        places = []
        if result:
            for entry in result["places"].split(","):
                place, cid = entry.split(":", 1)
                places.append(name(cid))
                if name(cid) in seats:
                    seats[name(cid)]["places"].append(int(place))
            if places and places[0] in seats:
                seats[places[0]]["championships"] += 1
        ends: dict[str, int] = {}
        for b in balls:
            ends[b["end"]] = ends.get(b["end"], 0) + 1
        lengths = [int(b["duration_ms"]) for b in balls]
        for b in balls:
            if "no_reach_ms" in b:
                reach["ball_ms"] += int(b["duration_ms"])
                reach["nobody_ms"] += int(b["no_reach_ms"])
            a_name, b_name = name(b["a"]), name(b["b"])
            pair = tuple(sorted((a_name, b_name)))
            row = pairings.setdefault(pair, {"balls": 0, "ends": {}, "ms": [], "first_wins": 0})
            row["balls"] += 1
            row["ends"][b["end"]] = row["ends"].get(b["end"], 0) + 1
            row["ms"].append(int(b["duration_ms"]))
            if b["scorer"] == "none":
                continue
            row["first_wins"] += name(b["scorer"]) == pair[0]
            for who in pair:
                ball_wins.setdefault(who, []).append(int(name(b["scorer"]) == who))
        tournaments.append({
            "log": log.name,
            "completed": result is not None,
            # Every seat started the tournament with the same build, life, momentum and reach (no card yet).
            "equal_start": len(starts) == 6 and len(set(starts)) == 1,
            "start_stats": sorted(set(starts)),
            "duration_ms": int(result["duration_ms"]) if result else None,
            "champion": places[0] if places else None,
            "places": places,
            "duels": len(duels),
            "balls": len(balls),
            "knockouts": kos,
            "ball_ends": ends,
            "ball_ms_median": statistics.median(lengths) if lengths else None,
            "ball_ms_max": max(lengths) if lengths else None,
        })
    for row in seats.values():
        row["win_rate"] = round(row["wins"] / row["duels"], 3) if row["duels"] else None
        row["mean_place"] = round(statistics.mean(row["places"]), 2) if row["places"] else None
        won = ball_wins.get(next((n for n, r in seats.items() if r is row), ""), [])
        row["ball_win_rate"] = round(sum(won) / len(won), 3) if won else None
    every = [ms for row in pairings.values() for ms in row["ms"]]
    ends: dict[str, int] = {}
    for row in pairings.values():
        for end, count in row["ends"].items():
            ends[end] = ends.get(end, 0) + count
    count = max(len(every), 1)
    overall = {
        "balls": len(every),
        "ends": ends,
        "cap_share": round(ends.get("cap", 0) / count, 3),
        "ring_out_share": round(ends.get("ring_out", 0) / count, 3),
        "ball_ms_median": statistics.median(every) if every else None,
        "ball_ms_p90": sorted(every)[min(len(every) - 1, int(len(every) * .9))] if every else None,
        "ball_ms_max": max(every) if every else None,
        "past_18s_share": round(sum(ms > 18000 for ms in every) / count, 3),
        "e_whiff_punished_share": round(openings["e_whiff_punished"] / openings["e_whiff"], 3) if openings["e_whiff"] else None,
        "parry_whiff_punished_share": round(openings["parry_whiff_punished"] / openings["parry_whiff"], 3) if openings["parry_whiff"] else None,
        "openings": openings,
        "feints": feints,
        "no_reach_share": round(reach["nobody_ms"] / reach["ball_ms"], 3) if reach["ball_ms"] else None,
        "ring_outs": {kind: sum(1 for o in outs if test(o)) for kind, test in {
            "rails_up": lambda o: o["rails"] == "up",
            "rails_down_pushed": lambda o: o["rails"] == "down" and o["pushed"] == "1",
            "rails_down_walked": lambda o: o["rails"] == "down" and o["pushed"] == "0",
            "both_out": lambda o: o["both"] == "1",
            "from_full_life": lambda o: int(o["life_bp"]) >= 9500}.items()},
    }
    table = [{"pair": list(pair), "balls": row["balls"], "ends": row["ends"],
              "cap_share": round(row["ends"].get("cap", 0) / row["balls"], 3), "ball_ms_median": statistics.median(row["ms"]),
              "first_ball_win_rate": round(row["first_wins"] / row["balls"], 3)} for pair, row in sorted(pairings.items())]
    skills = []
    for (who, active), row in sorted(casts.items(), key=lambda kv: (kv[0][0], kv[1]["slot"], kv[0][1])):
        cells = {}
        for name, outcomes in row["bands"].items():
            thrown = sum(outcomes.values())
            cells[name] = {"casts": thrown, "hit_share": round(outcomes.get("hit", 0) / thrown, 3), "outcomes": outcomes}
        skills.append({"opponent": who, "active": active, "slot": "QWE"[row["slot"]], "face": row["face"], "by_distance_cm": cells})
    return {"skills": skills, "overall": overall, "tournaments": tournaments, "seats": seats, "pairings": table}


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8")
    folder = Path(sys.argv[1]) if len(sys.argv) > 1 else Path.cwd()
    summary = summarize(folder)
    (folder / "BrawlSummary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
    for t in summary["tournaments"]:
        print(f"{t['log']}: completed={t['completed']} champion={t['champion']} duels={t['duels']} balls={t['balls']} "
              f"ends={t['ball_ends']} ball_ms_median={t['ball_ms_median']}")
    print("all: " + json.dumps(summary["overall"], ensure_ascii=False))
    for row in summary["pairings"]:
        print(f"{row['pair'][0]} v {row['pair'][1]}: balls={row['balls']} ends={row['ends']} "
              f"ball_ms_median={row['ball_ms_median']} first_ball_win_rate={row['first_ball_win_rate']}")
    for row in summary["skills"]:
        cells = " ".join(f"{name}:{cell['casts']}x{cell['hit_share']:.0%}" for name, cell in sorted(row["by_distance_cm"].items()))
        print(f"{row['opponent']} {row['slot']} {row['active']}（{row['face']}）: {cells}")
    for seat, row in sorted(summary["seats"].items(), key=lambda kv: -(kv[1]["win_rate"] or 0)):
        print(f"{seat}（{row['family']}）: duels={row['duels']} win_rate={row['win_rate']} ball_win_rate={row['ball_win_rate']} ko={row['kos_for']}-{row['kos_against']} "
              f"mean_place={row['mean_place']} titles={row['championships']}")
    if not summary["tournaments"] or not all(t["completed"] for t in summary["tournaments"]):
        print("Not every log reached LD_BRAWL_RESULT.")
        return 1
    if not all(t["equal_start"] for t in summary["tournaments"]):
        print("Not every seat started equal (LD_BRAWL_START_STATS): " + "; ".join(
            f"{t['log']}: {t['start_stats']}" for t in summary["tournaments"] if not t["equal_start"]))
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
