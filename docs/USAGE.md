# Workload parameters and external replay

Run commands from the ns-3.46.1 root. Build first using the steps in `../README.md`.

## Flat examples

`fl-example-basic`, `fl-example-demo`, and `fl-example-stragglers` share these
options. Defaults below are basic/demo workload defaults; the straggler preset
uses 1 MB model/update payloads, Lognormal training, a 10-second timeout,
0.8 quorum, star topology and every fifth client slow. Byte units are decimal.

| Option | Default | Meaning / validated range |
|---|---|---|
| numClients | 10 basic; 50 demo | 2–1,000 |
| numRounds | 20 | 1–10,000 |
| participationRatio | 1 | 0.01–1; ceil(ratio*N), min 1 |
| globalModelBytes | 10000000 | 1,000–1,000,000,000 |
| clientUpdateBytes | 10000000 | independent 1,000–1,000,000,000 |
| trainingTime | 2 | seconds, 0–10,000 |
| trainingDelayMode | Constant | Constant / Uniform / Lognormal |
| trainingSpread | 0.5 | 0–1; relative half-width or log sigma |
| aggregationTime | 0.1 | seconds, 0–1,000 |
| roundTimeout | 30 | seconds, 0.1–100,000; collection only |
| dropoutProbability | 0 | 0–1; one draw after model download |
| minimumSuccessFraction | 1 | 0.01–1; ceil(fraction*selected) |
| transport | TCP | TCP / UDP |
| interRoundGap | 0.1 | seconds, 0–1,000 |
| chunkBytes | 1200 | 128–60,000; plus 36-byte framing |
| udpIntervalUs | 100 | positive; microseconds per frame per transfer |
| topology | lan | lan / star |
| linkRate | 1Gbps | ns-3 DataRate; shared LAN or server backbone |
| linkDelayMs | 0.001 basic/demo; 1 straggler preset | nonnegative one-hop channel delay in ms |
| accessRate | 50Mbps | star access links for normal clients |
| slowRate | 1Mbps | star access links for slow clients |
| slowEvery | 0 | zero disables; otherwise every kth client is slow |
| slowTrainingScale | 5 | training multiplier; effective mean must stay in range |
| heterogeneousBytes | 0 | every third client has double model/update sizes |
| seed | 1 | nonzero ns-3 seed |
| run | 1 | independent RNG run/substream |
| outputDir | results/basic | existing CSV files are overwritten |
| flowMonitor | 0 | optional IP-level XML export |
| pcap | 0 | optional per-device pcap export |
| drainSeconds | 1 | nonnegative final network cleanup interval |
| actionsFile | empty | optional next-round action CSV |

The helper also supports string-valued `SetWorkloadAttribute`, with the exact
SRS PascalCase names. Time values there include units, e.g.
`SetWorkloadAttribute("RoundTimeout", "30s")`. `DownlinkMode` accepts `Unicast`
only; multicast was optional and is not implemented. Configure attributes
before installation. Direct C++ users can construct `FlWorkloadConfig` and
`FlClientProfile` instead. All registered client IDs must match their position
in the server's registration order (the helper handles this).

Example for heterogeneous access and compute with optional diagnostics:

```bash
python3.12 ./ns3 run 'fl-example-stragglers --numClients=50 --numRounds=20 --slowEvery=5 --slowRate=1Mbps --accessRate=50Mbps --slowTrainingScale=5 --flowMonitor=1 --pcap=1 --outputDir=results/stragglers' --no-build
```

For a controlled UDP comparison, pace below the access-link capacity. At the
default frame size, 1,200 microseconds gives 8 Mbit/s of payload per sender:

```bash
python3.12 ./ns3 run 'fl-example-demo --topology=star --numClients=2 --participationRatio=0.5 --globalModelBytes=10000 --clientUpdateBytes=1000000 --transport=UDP --udpIntervalUs=1200 --accessRate=10Mbps --linkRate=100Mbps --outputDir=results/udp-controlled' --no-build
```

UDP is intentionally unreliable. Do not interpret a shorter timed-out round
as faster successful learning. Examine quorum, timeouts, payload receipt, and
successful-client timing together.

## Hierarchical example

The hierarchical executable supports `numClients` (50 leaves), `numEdges` (5),
`numRounds` (20), model/update sizes (10 MB each), trainingTime (2 s),
trainingDelayMode (Constant), participationRatio (1 within groups),
dropoutProbability (0 for leaves), minimumSuccessFraction (1 for leaves),
edgeTimeout (30 s), roundTimeout (60 s cloud), aggregationTime (0.1 s each),
transport (TCP), backboneRate/accessRate (1Gbps), lanDelayUs (1 microsecond), seed/run (1), and outputDir.
There must be at least two leaves per edge and 2–500 edges; leaves total <=1,000.
Remaining configuration uses `FlWorkloadConfig` defaults. Cloud participation
and quorum are both 1; cloud-facing clients do not stochastically drop out.

Outputs include `cloud/`, `edge-0/`, …, effective per-level configuration, and
`edge-round-map.csv`. The top-level configuration records leaf count and all
hierarchical CLI inputs. Compare backbone traffic at the cloud separately
from traffic inside edge groups. The hierarchical example has a shared
cloud-edge LAN and independent leaf LANs; the flat demo has one shared LAN,
so their default timings are topology comparisons, not isolated algorithm gains.

## Validation and analysis

```bash
python3.12 contrib/futurenet-fl/scripts/run_project.py --ns3-root "$PWD" --ns3-python python3.12 --output-root "$PWD/results/fl-validation" --suite validation --runs 1 --execute
python3.12 contrib/futurenet-fl/scripts/validate_results.py results/fl-validation
python3.12 contrib/futurenet-fl/scripts/analyze_results.py results/fl-validation
```

The first command runs the C++ suite and six controlled cases for T03/V1–V3,
then validates and analyzes their outputs. Saved-result validation/analysis do
not launch simulations. Use fresh output paths for new runs. The optional full
parameter campaign is available with `--suite full`; it is not required to
repeat the SRS acceptance checks. Multiple replicas/workers remain configurable.

## Optional external observation/action replay

```bash
PYTHONPATH="$PWD/contrib/futurenet-fl/scripts" python3.12 contrib/futurenet-fl/scripts/external_bridge.py results/demo/observations.jsonl --adapter bridge_adapters:deadline_policy --output results/actions.csv
python3.12 ./ns3 run "fl-example-demo --numClients=50 --numRounds=20 --actionsFile=$PWD/results/actions.csv --outputDir=results/replay" --no-build
```

A trusted adapter receives an observation and returns participation ratio,
minimum-success fraction and round timeout. Actions are replayed after the
specified rounds on a subsequent run. This is offline two-pass replay, not live
training or synchronous ML co-simulation. The core never imports a learning
framework. An adapter may optionally call one outside the mandatory core.

Action CSV columns are
`after_round,participation_ratio,minimum_success_fraction,round_timeout_s`.
Round indices must be unique and between 1 and NumRounds-1. Values are validated.
`SetTrainingHook` supports asynchronous simulator-event compute integration;
calling simulator APIs from external worker threads is not supported.

## Scale and interpretation

Input ranges are validation limits, not guarantees that extreme combinations
are inexpensive. The default 50-client/20-round demonstration can generate
20 GB of bidirectional payload if every transfer completes. Use smaller bytes
for smoke checks; retain 50 clients and 20 rounds when checking minimum scale.
Missing timing phases use -1. Examine successful-client counts and timeouts
alongside duration. UDP does not retransmit incomplete model/update transfers.
Pcap and Flow Monitor are optional diagnostics. Do not infer model convergence
or real deployment accuracy from these communication measurements.
