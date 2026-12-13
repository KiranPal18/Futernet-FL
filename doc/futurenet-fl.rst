FutureNet FL communication workload
==================================

This optional contrib module targets ns-3.46. It models model distribution,
abstract training delay, update transmission, participation, dropout,
collection deadlines, quorum and aggregation delay. It performs no actual
neural-network training and makes no convergence or accuracy claim.

The public entry point is ``ns3::FlHelper`` with ``ns3::FlWorkloadConfig``.
The examples are ``fl-example-basic``, ``fl-example-demo``,
``fl-example-stragglers``, and ``fl-example-hierarchical``.
The test suite is ``futurenet-fl``.

Each server can export round/client/event CSVs and observation JSONL.
Successful transfers count unique received payload bytes, excluding wire
headers and retransmissions. Missing timing phases use -1 milliseconds.
Collection ends at the configured success quorum or deadline; aggregation
delay applies only when quorum is met. TCP and paced unreliable UDP are
available. Global model/update byte sizes are independently configurable.

The complete project package contains README.md and docs/ARCHITECTURE.md,
docs/USAGE.md, docs/RESEARCH_REPORT.md and docs/REQUIREMENTS_MATRIX.md.
These document measurement definitions, limitations, research references,
build/run commands and the retained measured experiment results.
