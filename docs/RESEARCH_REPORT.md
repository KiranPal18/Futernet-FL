# M08 research and experimental design

Prepared 23 October 2026; updated with measured findings on 25 October 2026
for the supplied ns-3.46.1 installation. **The full 210-run campaign completed
and its 235 datasets passed CSV validation.** The loss-free UDP test fixture preloads ARP entries; the TCP timer repair is
documented in `TCP_PERSIST_FIX.md`.
This document supplies researched motivation, a communication model,
reproducible experiments, and interpretation rules. Numerical simulation
findings below are derived from the completed campaign. It does not claim empirical accuracy
of a real deployment or convergence of a neural network.

## Problem and research basis

Federated learning repeatedly distributes a shared model, performs local work,
and returns updates for aggregation. McMahan et al. introduced the model
averaging formulation and identified communication cost as an important
constraint. This motivates a round-structured workload with independent model
and update sizes, partial participation, and explicit local computation delay.
This simulator models that communication skeleton; it does not implement their
learning algorithm. [McMahan et al., AISTATS 2017](https://proceedings.mlr.press/v54/mcmahan17a.html).

Li et al. distinguish systems heterogeneity from statistical heterogeneity.
The former motivates varying client training delays, link rates, and completion
deadlines here. Non-IID datasets and FedProx optimization are outside this
traffic-only model, so no FedProx accuracy or convergence result is inferred.
[Li et al., MLSys 2020](https://proceedings.mlsys.org/paper_files/paper/2020/hash/1f5fe83998a09396ebe6477d9475ba0c-Abstract.html).

Liu et al. study client-edge-cloud FL with intermediate partial aggregation.
Their architecture motivates the supplied two-level communication example.
The implementation has one downstream round per cloud round and a fixed-size
edge aggregate. It does not reproduce the paper's complete HierFAVG algorithm,
multi-step learning schedule, energy evaluation, or convergence analysis.
[Liu et al., 2019](https://arxiv.org/abs/1905.06641).

The ns-3.46 manual documents the module layout and CMake registration mechanism
used for this standalone contrib module. Its random-variable facilities provide
seed/run control for reproducible simulated stochastic processes. These are
implementation references, not empirical FL workload calibrations.
[Module guide](https://www.nsnam.org/docs/release/3.46/manual/html/new-modules.html),
[random-variable guide](https://www.nsnam.org/docs/release/3.46/manual/html/random-variables.html).

Flow Monitor operates at IP level, counts TCP retransmissions as packets, and
includes IP headers in byte measurements. The application counters here instead
measure unique logical payload receipt. The final cleanup interval follows its
recommendation to let outstanding queued traffic drain before simulation ends.
[ns-3.46 Flow Monitor](https://www.nsnam.org/docs/release/3.46/models/html/flow-monitor.html).

## Communication model and explicit assumptions

For N eligible clients, select `K=max(1,ceil(p*N))` distinct clients per round.
Require `Q=max(1,ceil(q*K))` complete updates. Payload is decimal bytes. Every
selected client receives a complete unicast model before any training begins.
Its local delay is independent of the network-transfer timers, with an explicit
random stream. A dropout draw follows complete download. Device recovery is
allowed next round. No permanent availability or correlated-outage model is
assumed.

For a successful client i, define:

```
D_i = model-completion time - round-start time
C_i = training-completion time - training-start time
U_i = update-receipt time - update-start time
F_i = D_i + C_i + U_i
```

When at least Q clients finish before deadline T, collection stops at the Qth
completion order statistic, `F_(Q)`. Duration is `F_(Q)+A`, where A is aggregation
delay. Otherwise duration is T and quorum fails. These equations describe this
implementation's policy; other FL systems may wait for all clients, aggregate
partial updates, change deadlines, or use asynchronous learning.

Without loss, cancellation, dropout, or heterogeneity, full participation has:

```
downlink payload = K * M
uplink payload   = K * U
framing overhead per transfer = 36 * ceil(payload / chunkBytes)
```

For the required 50-client, 20-round example with 10 MB model and 10 MB update,
this is **20 GB total bidirectional payload if every selected transfer completes**:
`50*20*(10,000,000+10,000,000)`. This is an arithmetic workload budget, not an
observed result. A single shared 1 Gbit/s channel needs at least 8 seconds of
serialization per such round for those payload bytes alone. Protocol overhead,
contention, retransmission, propagation and computation can add time; overlap
means training cannot simply be added as a universal lower-bound equality.

If all E edge groups contribute one same-size aggregate, the hierarchical
cloud-backbone budget is E*M downlink and E*U uplink per cloud round. Leaf-LAN
traffic remains additional. The reduction in cloud-facing transfer count from
N to E is an architectural calculation; total network traffic and completion
time do not automatically decrease.

## Hypotheses to test

| ID | Hypothesis | Controlled comparison / primary response |
|---|---|---|
| H1 / V1 | Larger updates take no less upload time on the same uncongested fixed link | v1-small vs v1-large; successful upload duration |
| H2 / V2 | Increasing required-client training increases round duration | v1-large vs v2-long-training; same transport/link/payload |
| H3 / V3 | Lower participation reduces model transfers | v1-large vs v3-full-participation; selected count, delivered model bytes |
| H4 | Heterogeneous clients increase tail delay under full quorum | straggler preset and controlled custom star baselines |
| H5 | Lower quorum can avoid waiting for some stragglers while reducing accepted updates | quorum sweep; success counts, cancellation, round duration |
| H6 | Dropout and short deadlines reduce quorum success | dropout/deadline sweeps; quorum and timeout rates |
| H7 | UDP reliability differs from TCP under congestion | transport sweep; complete updates and payload receipt, not duration alone |
| H8 | Intermediate aggregation reduces cloud-facing transfers | hierarchy cloud counters and explicit architecture budget |

The measured findings below evaluate the comparisons available in this
campaign. H4 requires matching payload, delay
distribution, topology and rates when estimating an isolated straggler effect.
The convenient supplied presets vary multiple factors and are demonstrations.
H8's default flat/hierarchical topologies also differ; causal performance claims
need a matched physical topology and an explicit backbone measurement point.

## Reproducible campaign

`scripts/run_experiments.py` defines the exact cases and prints their commands
without executing by default. Each case has 20 rounds. Five runs use seed 17
and ns-3 run numbers 1–5. The two reproducibility cases intentionally reuse
the same configuration and run numbers to compare selected IDs and terminal
outcomes. All other run pairs use the same run indices for controlled
comparisons. Actual commands, options, configurations and process logs are saved.

The full campaign includes a 50-client baseline; a 10-client basic case;
stragglers; hierarchy; heterogeneous payloads; and one-factor sweeps:

| Factor | Additional values |
|---|---|
| Client population | 10, 100, 250 |
| Participation | 0.1, 0.25, 0.5, 0.75 |
| Independent update/model sizes | 0.1 MB, 1 MB, 50 MB |
| Training mean | 0, 5, 10 seconds |
| Training distribution | Uniform, Lognormal |
| Dropout | 0.1, 0.3, 0.5 |
| Collection timeout | 5, 10, 60 seconds |
| Quorum | 0.5, 0.8 with dropout 0.1 and lognormal training |
| Shared channel rate | 100, 500 Mbit/s |
| One-hop delay | 10, 50 ms |
| Transport | UDP in addition to TCP baseline |

The six-case validation subset uses small controlled payloads for V1–V3 and
reproducibility. UDP pacing is explicitly below the 10 Mbit/s access capacity
there, avoiding offered-load loss as a confounder. The broad UDP stress case
retains the default pacing and may overload the shared LAN intentionally.
No full Cartesian product is implied. Resource-heavy endpoints of SRS ranges
are accepted configuration limits, not exhaustively enumerated experiments.

## Validation and statistical analysis

The C++ suite covers T01–T06 and V1–V3 with actual ns-3 socket transfers,
plus header serialization, subset uniqueness, and delay-distribution bounds.
`validate_results.py` audits emitted rows, exact quorum counts, byte-counter
sums, timing-event ordering, deterministic repeated statuses, and controlled
sensitivity comparisons. Parent-aborted edge rounds are identified separately.
The completed campaign's saved `validation.json` reports 235 audited datasets,
`passed: true`, and no failures. It includes the paired reproducibility and
V1–V3 checks. This CSV audit is distinct from the C++ suite; the workflow runs
that suite before experiments and stops if it fails.

`analyze_results.py` first computes each run's mean/p95 round duration,
quorum/timeout/dropout rates, selected-client success rate, delivered bytes,
and received-payload goodput during active rounds. It then summarizes independent
run estimates with `mean +/- t_(0.975,n-1)*s/sqrt(n)` 95% intervals. Five runs
use t=2.776. The p95 statistic uses nearest rank within each run; it is not a
global pooled latency percentile. A single run has no estimated interval.

Rounds within one run share a topology and process, so they are not treated
as independent replications. Phase means are conditional on success; poor links
or slow clients may be censored by timeout/quorum cancellation. Compare those
means with failure rates. No significance claim follows merely because a pair
of confidence intervals overlap or do not overlap. Increase independent runs
before drawing close quantitative conclusions.

## Measured findings from the completed campaign

All 42 cases completed five runs each, using 20 rounds per run. All 210
`DONE.json` records match the current campaign plan and indicate success.
There are 205 flat datasets and 30 hierarchical datasets: each of five
hierarchical runs exports a cloud dataset plus five edge datasets. Thus the
235 datasets contain 4,700 recorded round summaries, with five replications
for each of 47 case/aggregation-level groups. Edge datasets are aggregation
levels within a run, not additional independent experiment replications.

Measured evidence is saved in
`results/campaign-fixed/analysis/report.md`, `summary.csv`, and `per-run.csv`
in this repository; the raw per-run CSVs are not included. Confidence intervals below are Student-t
intervals across the five independent run means, not across individual rounds.

| Case / level | Mean round duration (s) | 95% half-width (s) | Quorum rate | Timeout rate |
|---|---:|---:|---:|---:|
| baseline-50 / flat | 12.86919 | 0.01795 | 100% | 0% |
| clients-100 / flat | 23.68225 | 0.05540 | 100% | 0% |
| clients-250 / flat | 30.00000 | 0.00000 | 0% | 100% |
| stragglers / flat | 5.86507 | 0.20805 | 100% | 0% |
| hierarchical / cloud | 6.29860 | 0.01415 | 100% | 0% |
| quorum-0.5 / flat | 10.44352 | 0.10416 | 100% | 0% |
| quorum-0.8 / flat | 11.20898 | 0.48927 | 99% | 1% |

**Controlled validation.** V1 increased update payload from 10,000 to
1,000,000 bytes on the same controlled link; mean successful upload time
increased from 10.01208 to 1,000.01208 ms. V2 increased required-client training
from 0.1 to 1.0 s; mean round duration increased from 1.21002416 to 2.11002416 s,
an increase of 0.9 s. V3 increased participation from one of two clients to
both; total received model payload over 20 rounds doubled from 200,000 to
400,000 bytes. The paired reproducibility checks passed. These deliberately
controlled cases produced identical estimates across run numbers, hence zero
estimated confidence half-widths for those comparisons.

**Baseline and scale.** Each baseline run received 10 GB downlink and 10 GB
uplink payload over its 20 rounds. All selected clients succeeded, all rounds
met quorum, and none timed out. Increasing population to 100 increased mean
round duration to 23.68225 s. With 250 clients and the unchanged 30 s deadline,
every round timed out; selected-client success averaged only 3.576%. This
indicates a capacity/deadline limit in this workload rather than successful
completion in 30 s.

**Participation and quorum.** In the full workload, participation values
0.1, 0.25, 0.5 and 0.75 produced mean durations 3.18830, 4.80606, 7.36253 and
10.2188 s respectively, with all rounds meeting quorum. In the quorum sweep,
the 50% rule finished sooner than the 80% rule while accepting fewer updates:
50% versus approximately 79.98% of selected clients. The 80% setting had one
timeout among 100 rounds. This is the intended completion/update-count tradeoff.

**Dropout, deadlines and unreliable transport.** With full-client quorum and
dropout probability 0.1, approximately 89.62% of clients succeeded but no
round reached full quorum. The dropout 0.3 and 0.5 cases also timed out in
every round. Likewise, deadlines of 5 or 10 s truncated the default workload;
their smaller durations do not represent faster successful completion.
The UDP stress case recorded no successful clients and no quorum rounds.
This result applies to the supplied unreliable, paced workload on its shared
LAN; the separate controlled UDP cases succeeded and passed V1–V3.

**Hierarchy and stragglers.** Cloud-facing hierarchical receipt was 1 GB in
each direction per run, versus 10 GB per direction in the flat baseline.
This is consistent with five cloud-facing edge aggregators replacing fifty
direct clients. Traffic within the edge groups is additional. The hierarchy
and straggler presets differ from the flat baseline in topology and other
settings; their shorter durations do not isolate an algorithmic speedup or
prove that adding stragglers improves performance. A matched physical topology
and workload would be needed for that causal comparison.

The generated report includes all remaining sweeps and their confidence
intervals. Several congestion, delay and large-payload cases intentionally
reached their configured deadlines. Their completed simulation processes and
valid timeout records are compatible with a passing state-machine audit.

## Limits and provenance

All workload defaults come from the supplied SRS, not a measured production
dataset. Training distributions are configurable abstractions; no calibration
against real hardware was supplied. Dropout is independent per fully downloaded
model, not correlated with a user's battery, availability, dataset or radio.
The default LAN is wired. The star abstraction provides heterogeneous access,
not a Wi-Fi/5G/NTN propagation model. No M01/M06 implementation was supplied.

The hierarchy does not implement numerical averaging or multi-epoch edge
learning. Tensor payloads are dummy bytes. Optional offline Python replay
cannot establish learning accuracy, convergence, privacy or real-time co-simulation.
UDP lacks repair; TCP connection setup is included in each transfer. Application
byte receipt and IP counters measure different quantities. Close-to-deadline
delivery follows the documented timeout event ordering.

The campaign resumed after the TCP repair while retaining 37 already completed
runs. The repair's exact source diff and hashes are included in `patches/`;
the earlier completion audit is recorded in `TCP_PERSIST_FIX.md`. Workload
signatures match across all 210 runs, but signatures do not encode source or
compiler hashes. The dataset therefore includes results from before and after
that targeted timer repair, rather than a uniform source-build provenance.
No further simulation was launched while preparing these final findings.

Plots are optional artifacts: the completed command generated Markdown and
CSV analysis without `--plots`. The SRS-referenced common-guidelines document
was never supplied; this report covers the supplied M08 requirements. The
measured results support communication-model conclusions only, within the
workloads and implementation limits documented above.
