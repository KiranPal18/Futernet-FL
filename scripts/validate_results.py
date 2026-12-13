#!/usr/bin/env python3
"""Audit real ns-3 output against T01-T06 and V1-V3; no fabricated reference data."""
import argparse
from collections import defaultdict
import csv
import json
import math
from pathlib import Path
import statistics


def read_csv(path):
    with path.open(newline="") as stream:
        return list(csv.DictReader(stream))


def audit(directory):
    config = json.loads((directory / "config.json").read_text())
    rounds, clients = read_csv(directory / "rounds.csv"), read_csv(directory / "clients.csv")
    events = read_csv(directory / "events.csv")
    failures = []
    client_index, event_index = defaultdict(list), defaultdict(dict)
    for client in clients:
        client_index[int(client["round"])].append(client)
    for event in events:
        event_index[int(event["round"]),int(event["client_id"])][event["event"]] = float(event["time_s"])

    def check(condition, message):
        if not condition:
            failures.append(message)

    expected_rounds = len(rounds) if config.get("externallyTriggered") else config["numRounds"]
    check(len(rounds) == expected_rounds and len(rounds) <= config["numRounds"], "T01 number of rounds")
    check([int(r["round"]) for r in rounds] == list(range(1, expected_rounds+1)), "T01 contiguous rounds")
    check(len(clients) == expected_rounds * config["numClients"], "One row per client per round")
    for r in rounds:
        rid = int(r["round"])
        group = client_index[rid]
        selected = [c for c in group if int(c["selected"])]
        check(len({c["client_id"] for c in group}) == config["numClients"], f"R{rid} unique client rows")
        # Action-driven scenarios have a changing participation/deadline policy.
        p, q, timeout = config["participationRatio"], config["minimumSuccessFraction"], config["roundTimeout"]
        actions_path = directory / "actions.csv"
        if actions_path.exists():
            for action in sorted(read_csv(actions_path), key=lambda a: int(a["after_round"])):
                if int(action["after_round"]) < rid:
                    p, q, timeout = map(float, (action["participation_ratio"], action["minimum_success_fraction"], action["round_timeout_s"]))
        check(len(selected) == max(1, math.ceil(p * config["numClients"])), f"T02 R{rid} selected count")
        check(int(r["selected"]) == len(selected), f"R{rid} selected summary")
        success = [c for c in selected if c["status"] == "success"]
        check(int(r["successful"]) == len(success), f"R{rid} successful count")
        check(int(r["required"]) == math.ceil(q * len(selected)), f"T05 R{rid} quorum rounding")
        check(bool(int(r["quorum_met"])) == (len(success) >= int(r["required"])), f"T05 R{rid} quorum flag")
        expected_duration = float(r["end_s"]) - float(r["start_s"])
        check(math.isclose(float(r["duration_s"]),expected_duration,abs_tol=1e-6), f"R{rid} duration arithmetic")
        if int(r.get("aborted",0)):
            check(float(r["duration_s"]) <= timeout + config["aggregationTime"] + 1e-6,
                  f"R{rid} parent abort before local deadline")
        elif int(r["timeout"]):
            check(math.isclose(float(r["duration_s"]),timeout,abs_tol=1e-6), f"T05 R{rid} timeout duration")
        else:
            check(int(r["quorum_met"]) == 1, f"T05 R{rid} early completion needs quorum")
        for field in ("downlink_bytes", "uplink_bytes"):
            check(int(r[field]) == sum(int(c[field]) for c in group), f"T06 R{rid} {field} sums")
        check(int(r["dropped"]) == sum(c["status"] in ("dropout", "hook_failed") for c in group), f"R{rid} dropout summary")
        for c in group:
            cid = int(c["client_id"])
            times = event_index[rid,cid]
            if "upload_start" in times:
                check("local_training_complete" in times and
                      times["upload_start"] >= times.get("local_training_complete", math.inf),
                      f"T04 R{rid} C{cid} upload after training")
            if "local_training_start" in times:
                check(times.get("global_model_received", math.inf) <= times["local_training_start"],
                      f"T04 R{rid} C{cid} training after download")
            if c["status"] == "success":
                factor = 2 if config.get("heterogeneousBytes") and cid % 3 == 0 else 1
                check(int(c["downlink_bytes"]) == config["globalModelBytes"] * factor,
                      f"T06 R{rid} C{cid} model bytes")
                check(int(c["uplink_bytes"]) == config["clientUpdateBytes"] * factor,
                      f"T06 R{rid} C{cid} update bytes")
                check(min(float(c[f]) for f in ("download_ms", "training_ms", "upload_ms", "total_ms")) >= 0,
                      f"R{rid} C{cid} phase timings")
            if not int(c["selected"]):
                check(int(c["downlink_bytes"]) + int(c["uplink_bytes"]) == 0, f"T06 R{rid} C{cid} unselected traffic")
    return failures


def validate_campaign(root):
    failures = []
    directories = sorted(p.parent for p in root.rglob("rounds.csv"))
    if not directories:
        raise ValueError(f"No rounds.csv files under {root}")
    for directory in directories:
        try:
            failures += [f"{directory}: {message}" for message in audit(directory)]
        except (OSError, ValueError, KeyError) as error:
            failures.append(f"{directory}: malformed or incomplete output: {error}")
    def run_dirs(case):
        return sorted((root / case).glob("run-*"))
    def paired(left, right):
        a, b = run_dirs(left), run_dirs(right)
        if a or b:
            if {p.name for p in a} != {p.name for p in b}:
                failures.append(f"Unpaired validation runs: {left}, {right}")
            return [(p, root / right / p.name) for p in a if (root / right / p.name).exists()]
        return []
    for a, b in paired("reproducibility-a", "reproducibility-b"):
        signature = lambda p: [(c["round"],c["client_id"],c["selected"],c["status"]) for c in read_csv(p / "clients.csv")]
        if signature(a) != signature(b):
            failures.append(f"T03 RNG reproducibility failed: {a.name}")
    def mean_upload(path):
        rows = [float(c["upload_ms"]) for c in read_csv(path / "clients.csv") if c["status"] == "success"]
        if not rows:
            raise ValueError(f"Validation requires successful transfers: {path}")
        return statistics.mean(rows)
    comparisons = [
        ("v1-small", "v1-large", lambda a,b: mean_upload(b) >= mean_upload(a), "V1 upload size monotonicity"),
        ("v1-large", "v2-long-training", lambda a,b: statistics.mean(float(r["duration_s"]) for r in read_csv(b/"rounds.csv")) > statistics.mean(float(r["duration_s"]) for r in read_csv(a/"rounds.csv")), "V2 training sensitivity"),
        ("v1-large", "v3-full-participation", lambda a,b: sum(int(r["downlink_bytes"]) for r in read_csv(b/"rounds.csv")) > sum(int(r["downlink_bytes"]) for r in read_csv(a/"rounds.csv")), "V3 participation sensitivity"),
    ]
    for left, right, compare, description in comparisons:
        for a, b in paired(left,right):
            try:
                if not compare(a,b):
                    failures.append(f"{description}: {a.name}")
            except (OSError, ValueError) as error:
                failures.append(str(error))
    return directories, failures


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path)
    args = parser.parse_args()
    try:
        directories, failures = validate_campaign(args.results.resolve())
    except ValueError as error:
        parser.error(str(error))
    report = dict(datasets=len(directories), passed=not failures, failures=failures,
                  note="T03 and V1-V3 checked when paired named campaign cases are present; C++ suite remains separate.")
    (args.results / "validation.json").write_text(json.dumps(report,indent=2) + "\n")
    print(json.dumps(report,indent=2))
    raise SystemExit(1 if failures else 0)


if __name__ == "__main__":
    main()
