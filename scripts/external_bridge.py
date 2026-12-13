#!/usr/bin/env python3
"""Offline optional ML/RL plugin: observations -> adapter(observation) -> action CSV.

The adapter may import TensorFlow/PyTorch or invoke real ML code. It is separate
from the C++ core, receives traffic observations, and must return the three
documented action fields. Replay the CSV using --actionsFile on a subsequent run.
"""
import argparse
import csv
import importlib
import json
import math
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("observations", type=Path)
    parser.add_argument("--adapter", required=True, help="Trusted Python module:function on PYTHONPATH")
    parser.add_argument("--output", required=True, type=Path)
    args = parser.parse_args()
    if ":" not in args.adapter:
        parser.error("Use module:function")
    module,name = args.adapter.rsplit(":",1)
    adapter = getattr(importlib.import_module(module),name)
    observations = [json.loads(line) for line in args.observations.read_text().splitlines() if line.strip()]
    if not observations:
        parser.error("No completed round observations")
    ids = [int(o["round"]) for o in observations]
    if ids != list(range(1,len(ids)+1)):
        parser.error("Observations must contain contiguous rounds starting at 1")
    rows=[]
    for observation in observations[:-1]:
        action = adapter(observation)
        p,q,t = (float(action[k]) for k in ("participation_ratio","minimum_success_fraction","round_timeout_s"))
        if not all(map(math.isfinite,(p,q,t))) or not (0.01<=p<=1 and 0.01<=q<=1 and 0.1<=t<=100000):
            raise ValueError(f"Adapter returned invalid action after round {observation['round']}")
        rows.append(dict(after_round=observation["round"],participation_ratio=p,
                         minimum_success_fraction=q,round_timeout_s=t))
    args.output.parent.mkdir(parents=True,exist_ok=True)
    with args.output.open("w",newline="") as stream:
        writer=csv.DictWriter(stream,fieldnames=["after_round","participation_ratio","minimum_success_fraction","round_timeout_s"],lineterminator="\n")
        writer.writeheader(); writer.writerows(rows)
    print(f"Wrote {len(rows)} replay actions to {args.output}")


if __name__ == "__main__":
    main()
