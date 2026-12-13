#!/usr/bin/env python3
"""Read campaign progress without starting, stopping, or modifying simulations."""
import argparse
import csv
import io
import json
from pathlib import Path
import sys
import time


def read_json(path):
    try:
        return json.loads(path.read_text())
    except (OSError, ValueError):
        return {}


def last_record(path):
    """Read a bounded tail, ignoring a final CSV row still being written."""
    try:
        with path.open("rb") as stream:
            header = stream.readline()
            data_start = stream.tell()
            end = stream.seek(0, 2)
            start = max(data_start, end - 8192)
            stream.seek(start)
            data = stream.read()
        if start > data_start:
            _, separator, data = data.partition(b"\n")
            if not separator:
                return {}
        complete = data.rfind(b"\n")
        if complete < 0:
            return {}
        rows = csv.DictReader(io.StringIO((header + data[:complete+1]).decode("utf-8", errors="replace")))
        last = {}
        for row in rows:
            if row and all(value is not None for value in row.values()):
                last = row
        return last
    except (OSError, csv.Error):
        return {}


def elapsed_text(seconds):
    seconds = max(0, int(seconds))
    hours, remainder = divmod(seconds, 3600)
    minutes, seconds = divmod(remainder, 60)
    return f"{hours:02d}:{minutes:02d}:{seconds:02d}"


def run_progress(directory, expected_rounds=20):
    directory = Path(directory)
    config = read_json(directory / "config.json")
    if not isinstance(config, dict):
        config = {}
    level = directory / "cloud" if (directory / "cloud").is_dir() else directory
    completed = last_record(level / "rounds.csv")
    event = last_record(level / "events.csv")
    rounds = int(completed.get("round", 0))
    total = int(config.get("numRounds", expected_rounds))
    active_round = max(rounds, int(event.get("round", 0)))
    current = f"; round {active_round} in progress" if active_round > rounds else ""
    return f"{rounds}/{total} rounds finalized{current}"


def campaign_progress(directory):
    directory = Path(directory)
    plan = read_json(directory / "campaign-plan.json")
    if not isinstance(plan, list):
        return ["Campaign plan is not available yet."]
    complete, incomplete, pending, invalid = 0, [], 0, 0
    for item in plan:
        path = Path(item["output"])
        done = read_json(path / "DONE.json")
        if isinstance(done, dict) and done.get("returncode") == 0 and done.get("signature") == item["signature"]:
            complete += 1
        elif (path / "DONE.json").exists():
            invalid += 1
        elif (path / "experiment.json").exists():
            incomplete.append((item, path))
        else:
            pending += 1
    lines = [f"Campaign: {complete}/{len(plan)} runs complete; {pending} not started; "
             f"{len(incomplete)} incomplete; {invalid} invalid markers"]
    for item, path in incomplete[:8]:
        try:
            elapsed = elapsed_text(time.time() - (path / "experiment.json").stat().st_mtime)
        except OSError:
            elapsed = "unknown"
        lines.append(f"{item['case']} run {item['run']}: "
                     f"{run_progress(path, item.get('options', {}).get('numRounds', 20))}; "
                     f"wall time since launch {elapsed}")
    return lines


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path)
    parser.add_argument("--interval", type=float, default=10)
    parser.add_argument("--once", action="store_true")
    args = parser.parse_args()
    if not 1 <= args.interval <= 300:
        parser.error("--interval must be 1..300 seconds")
    try:
        while True:
            lines = campaign_progress(args.results)
            if sys.stdout.isatty() and not args.once:
                print("\033[2J\033[H", end="")
            print("\n".join(lines), flush=True)
            if args.once:
                return
            time.sleep(args.interval)
    except KeyboardInterrupt:
        return


if __name__ == "__main__":
    main()
