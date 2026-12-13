# Coverage of the original M08 SRS

Specification: M08 FL Traffic Generator SRS, version 1.0 (document not included in this repository).
The active project is exclusively the communication-level FL workload.

| Requirement | Implementation |
|---|---|
| FR-01: configurable rounds | `FlServerApplication::StartRound`, `EndRound`, aggregation completion |
| FR-02: global-model transfer | Framed, actual TCP/UDP payload received before training |
| FR-03: local training duration | `TrainingDelayModel` and separate client training events |
| FR-04: independent update bytes | `FlWorkloadConfig::clientUpdateBytes` and client profiles |
| FR-05: participation | `AllClientsPolicy`, `RandomFractionPolicy`; ceil ratio times eligible clients, without replacement |
| FR-06: reproducible dropout | Per-client ns-3 random streams, seed/run control |
| FR-07: timeout/minimum success | Collection deadline and ceil minimum-success fraction; no fabricated success |
| FR-08: traceable transitions | All seven SRS TraceSources, event/client records |
| FR-09: no ML dependency | C++ core links ns-3 core, network and internet only |
| FR-10 [R]: delay distributions | Constant, Uniform and Lognormal |
| FR-11 [R]: heterogeneity | Per-client payload/training profiles and heterogeneous access links |
| FR-12 [R]: intermediate aggregation | Cloud/edge/leaf example with actual transfers and aggregation timing |
| FR-13 [O]: observation/action interface | `FlObservation`, `FlAction`, callbacks, JSONL and action replay |
| FR-14 [O]: external Python bridge | Offline adapter outside mandatory C++ core; frameworks are not required |

`FlHelper` installs applications, sets workload attributes and participation,
assigns streams, and enables tracing. All workload defaults and project ranges
are checked in `FlWorkloadConfig`; downlink is unicast. Optional multicast is
not implemented. Optional/recommended features above come from the SRS itself.

## Outputs and examples

Round CSV starts with
`round,start_s,end_s,duration_s,selected,successful,dropped,downlink_bytes,uplink_bytes,timeout`.
Client CSV starts with
`round,client_id,selected,download_ms,training_ms,upload_ms,total_ms,status`.
Additional audit fields follow these required columns.

The seven trace names are RoundStart, GlobalModelReceived, LocalTrainingStart,
LocalTrainingComplete, ClientUpdateReceived, ClientDropped and RoundComplete.

- `fl-example-basic`: ten clients and one server on a LAN, constant training.
- `fl-example-stragglers`: heterogeneous training/access links, deadlines.
- `fl-example-demo`: defaults to 50 clients and 20 rounds; configurable.
- `fl-example-hierarchical`: recommended two-level aggregation.

## Acceptance and validation

| Check | Evidence/check supplied |
|---|---|
| T01 | Exact configured round count, including failed rounds |
| T02 | Deterministic selection count and no-replacement policy |
| T03 | Same seed/run reproduces selected subsets and dropout outcomes |
| T04 | Training follows complete download; upload follows completed training |
| T05 | Quorum and timeout closure, cancellation and deadline timing |
| T06 | Complete TCP/UDP payload counts and summed client counters |
| V1 | Larger update takes longer on the same controlled link |
| V2 | Longer required-client training increases round duration |
| V3 | Lower participation reduces model transfers |
| AC-01/02 | Round state machine and real ns-3 traffic |
| AC-03/04 | Separate training/network timing and explicit RNG streams |
| AC-05 | CSV output directly readable by Python/Pandas |
| AC-06 | Training-delay abstraction and absence of convergence claims documented |

The C++ suite also covers incomplete UDP delivery, framing, delay bounds and
the TCP persist-timer crash guard. `scripts/validate_results.py` audits saved
CSV data; `scripts/analyze_results.py` reports communication measurements.
The retained campaign recorded 210 runs, 235 datasets and a passing CSV audit.

## Scope limits

No actual model, SGD, neural-network layers, accuracy/loss computation,
privacy/security algorithm or convergence claim is implemented. The external
bridge is offline replay, not live ML training. The optional M01/M06 integration
recommendation has no supplied counterpart to test. The referenced common
FutureNet guidelines file was not supplied.
