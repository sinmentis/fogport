"""Summarize 淫人王 telemetry logs (RunDemoOpponentCheck.ps1 -Brawl) into BrawlSummary.json.

Reads the LD_BRAWL_* lines of every *.log in the evidence folder: one log is one tournament. Per roster opponent it counts
duels, wins, knockouts, balls by how they ended, ball length and placements; per tournament it keeps the champion and the
places. It describes the runs and judges nothing (no balance verdict).
"""
from __future__ import annotations

import json
import re
import statistics
import sys
from pathlib import Path

FIELD = re.compile(r"(\w+)=(\S+)")


def fields(line: str, tag: str) -> dict[str, str]:
    return dict(FIELD.findall(line.split(tag, 1)[1]))


def summarize(folder: Path) -> dict:
    tournaments = []
    seats: dict[str, dict] = {}
    for log in sorted(folder.glob("*.log")):
        names: dict[str, str] = {}
        duels, balls, kos, starts = [], [], 0, []
        result = None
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
    return {"tournaments": tournaments, "seats": seats}


def main() -> int:
    sys.stdout.reconfigure(encoding="utf-8")
    folder = Path(sys.argv[1]) if len(sys.argv) > 1 else Path.cwd()
    summary = summarize(folder)
    (folder / "BrawlSummary.json").write_text(json.dumps(summary, ensure_ascii=False, indent=2), encoding="utf-8")
    for t in summary["tournaments"]:
        print(f"{t['log']}: completed={t['completed']} champion={t['champion']} duels={t['duels']} balls={t['balls']} "
              f"ends={t['ball_ends']} ball_ms_median={t['ball_ms_median']}")
    for seat, row in sorted(summary["seats"].items(), key=lambda kv: -(kv[1]["win_rate"] or 0)):
        print(f"{seat}（{row['family']}）: duels={row['duels']} win_rate={row['win_rate']} ko={row['kos_for']}-{row['kos_against']} "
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
