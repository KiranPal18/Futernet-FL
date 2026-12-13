#!/usr/bin/env python3
"""Plan by default. Run the reproducible ns-3 campaign only with --execute."""
import argparse
from dataclasses import dataclass, field
import hashlib
import json
from pathlib import Path
import shlex
import shutil
import sys
from campaign_engine import (CampaignCancelled, CampaignError, campaign_lock,
                             check_legacy_runner, execute_plan, prepare_outputs, write_json)


@dataclass
class Case:
    name: str
    program: str = "fl-example-demo"
    options: dict = field(default_factory=dict)


def cases(suite):
    controlled = dict(numClients=2, numRounds=20, globalModelBytes=10000,
                      clientUpdateBytes=10000, trainingTime=0.1, roundTimeout=10,
                      topology="star", linkRate="100Mbps", accessRate="10Mbps",
                      participationRatio=0.5, transport="UDP", udpIntervalUs=1200)
    result = [Case("v1-small", options=controlled),
              Case("v1-large", options={**controlled, "clientUpdateBytes": 1000000}),
              Case("v2-long-training", options={**controlled, "clientUpdateBytes": 1000000,
                                              "trainingTime": 1}),
              Case("v3-full-participation", options={**controlled, "clientUpdateBytes": 1000000,
                                                   "participationRatio": 1}),
              Case("reproducibility-a", options=dict(numClients=10, numRounds=20,
                   globalModelBytes=10000, clientUpdateBytes=10000,
                   dropoutProbability=0.3, roundTimeout=5)),
              Case("reproducibility-b", options=dict(numClients=10, numRounds=20,
                   globalModelBytes=10000, clientUpdateBytes=10000,
                   dropoutProbability=0.3, roundTimeout=5))]
    if suite == "validation":
        return result
    result += [Case("baseline-50"), Case("basic-10", "fl-example-basic"),
               Case("stragglers", "fl-example-stragglers"),
               Case("hierarchical", "fl-example-hierarchical"),
               Case("heterogeneous-bytes", options={"heterogeneousBytes": 1})]
    axes = {
        "clients": ("numClients", [10, 100, 250]),
        "participation": ("participationRatio", [0.1, 0.25, 0.5, 0.75]),
        "update": ("clientUpdateBytes", [100000, 1000000, 50000000]),
        "model": ("globalModelBytes", [100000, 1000000, 50000000]),
        "training": ("trainingTime", [0, 5, 10]),
        "distribution": ("trainingDelayMode", ["Uniform", "Lognormal"]),
        "dropout": ("dropoutProbability", [0.1, 0.3, 0.5]),
        "timeout": ("roundTimeout", [5, 10, 60]),
        "quorum": ("minimumSuccessFraction", [0.5, 0.8]),
        "rate": ("linkRate", ["100Mbps", "500Mbps"]),
        "delay": ("linkDelayMs", [10, 50]),
        "transport": ("transport", ["UDP"]),
    }
    for label, (parameter, values) in axes.items():
        for value in values:
            options = {parameter: value}
            # Quorum/dropout interaction: avoid a no-drop homogeneous quorum-only comparison.
            if label == "quorum":
                options.update(dropoutProbability=0.1, trainingDelayMode="Lognormal")
            result.append(Case(f"{label}-{value}", options=options))
    return result


def ns3_python():
    # The unmodified ns-3.46 launcher uses an argparse construct removed in Python 3.14.
    if sys.version_info >= (3, 14) and shutil.which("python3.12"):
        return shutil.which("python3.12")
    return sys.executable


def build_plan(root, output, selected, runs, seed, interpreter):
    plan = []
    for case in selected:
        for run in range(1, runs + 1):
            destination = output / case.name / f"run-{run:03d}"
            options = {**case.options, "seed": seed, "run": run, "outputDir": str(destination)}
            argv = [case.program] + [f"--{k}={v}" for k, v in options.items()]
            command = [interpreter, str(root / "ns3"), "run", shlex.join(argv), "--no-build"]
            signature = hashlib.sha256(json.dumps([case.program, options], sort_keys=True).encode()).hexdigest()
            plan.append(dict(case=case.name, run=run, seed=seed, program=case.program,
                             options=options, output=str(destination), command=command, signature=signature))
    return plan


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--ns3-root", required=True, type=Path)
    parser.add_argument("--output-root", type=Path, default=Path("results/campaign"))
    parser.add_argument("--suite", choices=["validation", "full"], default="full")
    parser.add_argument("--runs", type=int, default=5)
    parser.add_argument("--seed", type=int, default=17)
    parser.add_argument("--cases", nargs="+", help="Only these case names")
    parser.add_argument("--ns3-python", default=ns3_python())
    parser.add_argument("--execute", action="store_true")
    parser.add_argument("--resume", action="store_true", help="Skip completed runs with the same signature")
    parser.add_argument("--retry-incomplete", action="store_true",
                        help="With --resume, preserve partial output outside the campaign and retry it")
    parser.add_argument("--workers", type=int, default=1,
                        help="Independent simulation processes to run concurrently (1..64; start with 4)")
    parser.add_argument("--progress-interval", type=float, default=15,
                        help="Print per-run progress every N wall-clock seconds (1..300)")
    args = parser.parse_args()
    if args.runs < 1 or not 1 <= args.seed <= 0xFFFFFFFF:
        parser.error("Use positive --runs and a 32-bit nonzero --seed")
    if not 1 <= args.progress_interval <= 300:
        parser.error("--progress-interval must be 1..300 seconds")
    if not 1 <= args.workers <= 64:
        parser.error("--workers must be 1..64")
    if args.retry_incomplete and not args.resume:
        parser.error("--retry-incomplete requires --resume")
    selected = cases(args.suite)
    if args.cases:
        known = {c.name for c in selected}
        if set(args.cases) - known:
            parser.error(f"Unknown cases: {sorted(set(args.cases)-known)}")
        selected = [c for c in selected if c.name in args.cases]
    root, output = args.ns3_root.expanduser().resolve(), args.output_root.expanduser().resolve()
    plan = build_plan(root, output, selected, args.runs, args.seed, args.ns3_python)
    if not args.execute:
        print(json.dumps(dict(status="PLAN_ONLY", cases=len(selected), runs=len(plan),
                              workers=args.workers, plan=plan), indent=2))
        return
    if not (root / "ns3").is_file():
        parser.error("Invalid --ns3-root")
    try:
        check_legacy_runner(output)
        with campaign_lock(output):
            prepare_outputs(plan, output, args.resume, args.retry_incomplete)
            write_json(output / "campaign-plan.json", plan)
            print(f"Running up to {args.workers} independent simulations concurrently", flush=True)
            execute_plan(plan, root, args.workers, args.progress_interval)
    except CampaignCancelled as error:
        parser.exit(130, f"{error}\n")
    except (CampaignError, OSError) as error:
        parser.exit(1, f"Campaign stopped: {error}\n")
    print(f"Completed {len(plan)} runs in {output}")


if __name__ == "__main__":
    main()
