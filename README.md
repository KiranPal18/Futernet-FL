# futurenet-fl: Federated Learning Traffic Generator for ns-3

An ns-3.46.1 module that simulates the **network side of federated learning**:
a server sends a global model to its clients, the clients "train" for a
configurable time, and their updates travel back over real simulated TCP or UDP
sockets. It answers questions such as *how long does a round take with 100
clients?* or *what happens when some clients are slow or drop out?*

Training is modelled as a time delay only. No neural network is trained, and
nothing here makes claims about accuracy, loss or convergence.

```
             FL server
           /     |     \        1. send global model
      client  client  client    2. train (simulated delay)
           \     |     /        3. send update
            aggregation         4. aggregate, start next round
```

## Features

- Configurable rounds, model and update sizes, and client participation
- Constant, uniform or lognormal training delays
- Stragglers: slower clients on slower links
- Reproducible client dropout, round deadlines and minimum-success (quorum) rules
- Hierarchical mode: clients → edge aggregators → cloud server
- CSV and JSONL output per round, client and event
- C++ test suite, plus Python scripts to run, validate and analyse experiments
- A fix for an ns-3 TCP crash found while running the straggler experiments
  ([details](docs/TCP_PERSIST_FIX.md))

## Results

From a campaign of 210 simulation runs: 42 scenarios, 5 runs each, 20 rounds per
run. Unless noted, the workload is 50 clients, 10 MB model and update, a shared
1 Gbit/s LAN, and a 30 s round deadline.

| Scenario | Mean round time (s) | Rounds meeting quorum |
|---|---:|---:|
| Baseline, 50 clients | 12.87 | 100% |
| 100 clients | 23.68 | 100% |
| 250 clients | 30.00 (deadline) | 0% |
| 50% of clients participate | 7.36 | 100% |
| 10% of clients participate | 3.19 | 100% |
| Accept a round at 50% of updates* | 10.44 | 100% |
| 500 Mbit/s link | 21.92 | 100% |

\* This scenario also uses 10% dropout and lognormal training delays.

The baseline moves 10 GB in each direction per run. In the hierarchical setup,
the cloud server handles 1 GB each way, because five edge aggregators replace
fifty direct clients. Traffic inside the edge groups is extra.

See the [full results table](results/campaign-fixed/analysis/report.md) and the
[research report](docs/RESEARCH_REPORT.md) for method, confidence intervals and
limits.

## Build

You need Linux, Python 3, CMake, Ninja and a C++ compiler. The folder must be named
`futurenet-fl` inside ns-3's `contrib/` directory.

```bash
wget https://www.nsnam.org/releases/ns-3.46.1.tar.bz2
tar xjf ns-3.46.1.tar.bz2
cd ns-3.46.1

# Put this repository in contrib/
git clone <this-repository-url> contrib/futurenet-fl

# Apply the TCP fix (the test suite needs it)
patch -p1 < contrib/futurenet-fl/patches/ns-3.46.1-tcp-persist-guard.patch

python3 ./ns3 configure --build-profile=default --enable-examples --enable-tests --disable-python-bindings --disable-precompiled-headers --enable-modules=futurenet-fl,csma,point-to-point,flow-monitor
python3 ./ns3 build futurenet-fl futurenet-fl-test fl-example-basic fl-example-demo fl-example-stragglers fl-example-hierarchical test-runner
```

## Run

Run everything from the `ns-3.46.1` directory. These use small payloads so they
finish quickly.

```bash
# Tests
python3 ./ns3 run 'test-runner --suite=futurenet-fl --verbose' --no-build

# 10 clients on a LAN
python3 ./ns3 run 'fl-example-basic --numRounds=2 --globalModelBytes=10000 --clientUpdateBytes=10000 --trainingTime=0.05 --outputDir=results/basic' --no-build

# 50 clients, 20 rounds
python3 ./ns3 run 'fl-example-demo --numClients=50 --numRounds=20 --globalModelBytes=10000 --clientUpdateBytes=10000 --trainingTime=0.05 --outputDir=results/demo' --no-build

# Slow clients on slow links
python3 ./ns3 run 'fl-example-stragglers --numClients=10 --numRounds=4 --globalModelBytes=10000 --clientUpdateBytes=10000 --trainingTime=0.05 --outputDir=results/stragglers' --no-build

# Clients, edge aggregators and a cloud server
python3 ./ns3 run 'fl-example-hierarchical --numClients=6 --numEdges=2 --numRounds=2 --globalModelBytes=10000 --clientUpdateBytes=10000 --trainingTime=0.05 --outputDir=results/hierarchical' --no-build
```

Sample output from the 50-client demo is in [results/demo-50x20](results/demo-50x20).
All options are listed in [docs/USAGE.md](docs/USAGE.md).

## Layout

| Path | Contents |
|---|---|
| `model/`, `helper/` | The module: server, client, transfers, policies, delay models, metrics |
| `examples/` | Basic, 50-client demo, stragglers, hierarchical |
| `test/` | C++ test suite |
| `scripts/` | Experiment runner, CSV validation and analysis (standard library only) |
| `docs/` | [Architecture](docs/ARCHITECTURE.md), [usage](docs/USAGE.md), [requirements coverage](docs/REQUIREMENTS_MATRIX.md), [research report](docs/RESEARCH_REPORT.md) |
| `patches/` | The ns-3 TCP fix |
| `results/` | Campaign summary and sample demo output |

## License

GPL-2.0-only, the same as ns-3. See [LICENSE](LICENSE).
