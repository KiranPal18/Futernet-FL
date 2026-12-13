#!/usr/bin/env python3
"""Summarize measured runs; Student-t 95% intervals across independent run means."""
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


def write_csv(path, rows):
    if not rows:
        return
    with path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=list(rows[0])); writer.writeheader(); writer.writerows(rows)


def critical_t(df):
    values = [12.706,4.303,3.182,2.776,2.571,2.447,2.365,2.306,2.262,2.228,
              2.201,2.179,2.160,2.145,2.131,2.120,2.110,2.101,2.093,2.086,
              2.080,2.074,2.069,2.064,2.060,2.056,2.052,2.048,2.045,2.042]
    # Round degrees of freedom down for a conservative tabulated critical value.
    if df <= 30:
        return values[df-1]
    if df < 40:
        return 2.042
    if df < 60:
        return 2.021
    if df < 120:
        return 2.000
    return 1.980  # conservative for all finite df >=120


def summarize(directory):
    rounds, clients = read_csv(directory/"rounds.csv"), read_csv(directory/"clients.csv")
    if not rounds:
        raise ValueError(f"No rounds in {directory}")
    metadata = next((p / "experiment.json" for p in [directory,*directory.parents]
                     if (p / "experiment.json").exists()), None)
    if metadata:
        experiment = json.loads(metadata.read_text()); base = metadata.parent
        case, run = experiment["case"], experiment["run"]
    else:
        base, case, run = directory, directory.name, 1
    level = str(directory.relative_to(base)) if directory != base else "flat"
    durations = [float(r["duration_s"]) for r in rounds]
    selected = sum(int(r["selected"]) for r in rounds)
    successful = sum(int(r["successful"]) for r in rounds)
    seconds = sum(durations)
    uplink = sum(int(r["uplink_bytes"]) for r in rounds)
    downlink = sum(int(r["downlink_bytes"]) for r in rounds)
    row = dict(case=case,level=level,run=run,rounds=len(rounds),
               mean_round_s=statistics.mean(durations),
               p95_round_s=sorted(durations)[max(0,math.ceil(0.95*len(durations))-1)],
               quorum_rate=statistics.mean(int(r["quorum_met"]) for r in rounds),
               timeout_rate=statistics.mean(int(r["timeout"]) for r in rounds),
               client_success_rate=successful/selected if selected else 0,
               dropout_rate=sum(int(r["dropped"]) for r in rounds)/selected if selected else 0,
               downlink_bytes=downlink,uplink_bytes=uplink,
               # Received payload goodput during active rounds; includes partial transfers.
               received_payload_mbps=(uplink+downlink)*8/seconds/1e6 if seconds else 0)
    for phase in ("download_ms", "training_ms", "upload_ms", "total_ms"):
        samples = [float(c[phase]) for c in clients if c["status"] == "success" and float(c[phase]) >= 0]
        row["mean_success_"+phase] = statistics.mean(samples) if samples else None
    return row,rounds


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("results", type=Path)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--plots", action="store_true", help="Requires optional matplotlib")
    args = parser.parse_args()
    output = args.output or args.results / "analysis"; output.mkdir(parents=True,exist_ok=True)
    directories = sorted(p.parent for p in args.results.rglob("rounds.csv"))
    if not directories:
        parser.error("No real simulation output found")
    rows, by_case, series = [], defaultdict(list), defaultdict(list)
    for directory in directories:
        row, rounds = summarize(directory); rows.append(row)
        by_case[row["case"],row["level"]].append(row)
        series[row["case"],row["level"]].append([float(r["duration_s"]) for r in rounds])
    write_csv(output/"per-run.csv",rows)
    summary = []
    metrics = [k for k in rows[0] if k not in ("case","level","run","rounds")]
    for (case,level), samples in sorted(by_case.items()):
        for metric in metrics:
            values = [s[metric] for s in samples if s[metric] is not None]
            if not values:
                continue
            count = len(values); mean = statistics.mean(values)
            half = critical_t(count-1) * statistics.stdev(values)/math.sqrt(count) if count > 1 else None
            summary.append(dict(case=case,level=level,metric=metric,n=count,mean=mean,
                                ci95_half_width=half,ci95_low=mean-half if half is not None else None,
                                ci95_high=mean+half if half is not None else None))
    write_csv(output/"summary.csv",summary)
    report = ["# Measured experiment report", "",
              "Generated only from simulator CSVs. Intervals use independent run means, not individual rounds.",
              "A single run has no estimated confidence interval. Client phase means include successful clients only.",
              "", "| Case / level | Runs | Round mean (s) | 95% half-width | Quorum rate | Timeout rate |",
              "|---|---:|---:|---:|---:|---:|"]
    index = {(s["case"],s["level"],s["metric"]):s for s in summary}
    for case,level in sorted(by_case):
        get = lambda metric: index[case,level,metric]
        duration = get("mean_round_s"); ci = duration["ci95_half_width"]
        report.append(f"| {case} / {level} | {duration['n']} | {duration['mean']:.6g} | "
                      f"{ci if ci is not None else 'not estimated'} | {get('quorum_rate')['mean']:.4f} | "
                      f"{get('timeout_rate')['mean']:.4f} |")
    report += ["", "Interpretation must account for timed-out rounds, cancelled stragglers, and successful-client censoring.",
               "Hierarchical cloud and edge rows describe different aggregation levels; byte totals must not be conflated.",
               "No neural-network accuracy, loss, convergence, privacy or energy conclusions follow from these traces."]
    (output/"report.md").write_text("\n".join(report)+"\n")
    if args.plots:
        try:
            import matplotlib
            matplotlib.use("Agg")
            import matplotlib.pyplot as plt
        except ImportError:
            parser.error("Install optional matplotlib, or omit --plots; CSV summaries have already been written")
        main_rows = [s for s in summary if s["metric"] == "mean_round_s" and s["level"] in ("flat","cloud")]
        fig,ax = plt.subplots(figsize=(max(10,len(main_rows)*0.35),5),layout="constrained")
        ax.bar(range(len(main_rows)),[s["mean"] for s in main_rows],
               yerr=[s["ci95_half_width"] or 0 for s in main_rows],capsize=3)
        ax.set_xticks(range(len(main_rows)),[s["case"] for s in main_rows],rotation=75,ha="right")
        ax.set_ylabel("Mean round duration (s), 95% CI across runs")
        ax.grid(axis="y",alpha=0.25); fig.savefig(output/"round-comparison.png",dpi=180); plt.close(fig)
        fig,ax = plt.subplots(figsize=(10,5),layout="constrained")
        for (case,level), values in sorted(series.items()):
            if case in ("baseline-50","stragglers","hierarchical") and level in ("flat","cloud"):
                n = min(map(len,values)); means=[statistics.mean(v[i] for v in values) for i in range(n)]
                ax.plot(range(1,n+1),means,marker="o",label=f"{case}/{level}")
        ax.set_xlabel("Round"); ax.set_ylabel("Mean duration (s)"); ax.grid(alpha=0.25)
        if ax.lines:
            ax.legend()
        fig.savefig(output/"round-series.png",dpi=180); plt.close(fig)
    print(f"Analyzed {len(rows)} measured datasets; report: {output/'report.md'}")


if __name__ == "__main__":
    main()
