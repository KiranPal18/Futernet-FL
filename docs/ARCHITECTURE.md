# Implementation and measurement semantics

## Classes and integration

`FlWorkloadConfig` holds validated, decimal-byte configuration. `FlHelper`
installs `FlServerApplication` and `FlClientApplication`, applies per-client
payload/training profiles, assigns random streams, and enables tracing.
`ClientParticipationPolicy` is extensible; `AllClientsPolicy` and
`RandomFractionPolicy` are supplied. `TrainingDelayModel` implements Constant,
Uniform, and Lognormal. `FlRoundMetrics` and `FlClientMetrics` provide typed
observations. `FlTransferApplication` handles actual ns-3 socket traffic.

The module core depends on core/network/internet only. CSMA, point-to-point,
and Flow Monitor are example dependencies. Nothing imports a learning library.
The public API and socket destinations allow other ns-3 topologies, including
links provided by future M01/M06 modules. Those modules were not supplied, so
their integration is an extension boundary, not a claimed tested integration.

## Round state machine

1. At `StartRound`, select distinct client IDs using a policy. The default
   count is `max(1, ceil(participationRatio * N))`, capped at N. Clients can
   participate again after prior dropout/timeout; dropout is per round.
2. Prepare selected clients and send one unicast global model to each.
   Configuration, round selection and trace collection are simulator control
   operations. Completion of the actual received payload gates training.
3. At complete download, draw that client's dropout probability once. A
   dropped client sends no update. Otherwise schedule its local training timer.
4. After training completion, start the independent update transfer. Only the
   complete received update counts as a successful client.
5. Required success count is `max(1, ceil(minimumSuccessFraction * selected))`.
   The first time that count is reached, freeze collection and cancel pending
   clients. If it is never reached, the collection deadline closes the round.
   Explicit dropout does not trigger an immediate impossible-quorum shortcut.
6. Apply aggregation delay only when quorum is met, record a completed round,
   then wait the configured gap. Failed rounds still advance; there is no
   early termination. Automatic mode generates exactly NumRounds.

Deadline is measured from round start and excludes final aggregation. The
timeout event is inserted before transfer events: a receive exactly at that
deadline is late. Round duration includes the successful aggregation delay;
inter-round gap is outside duration. Every selected client reaches success,
dropout/hook failure, timeout, or cancellation. A cancelled client at quorum is
distinct from a stochastic dropout. Events and metrics retain this distinction.

## Network representation

Payload is lazily generated dummy data. No 1 GB application buffer is created.
Each chunk has a 36-byte network-order header: magic/version, round, client ID,
kind, 64-bit total size, 64-bit offset, and chunk length. A receiving application
checks expected round, recipient/sender ID, kind, total, and chunk alignment.
Stale traffic is ignored. This is simulator correctness validation, not a
security protocol or authenticated identity system.

TCP creates a connection per transfer, honors socket send-buffer availability,
resumes partial writes, and reconstructs frames across partial or coalesced
reads. The receiver uses a small bitmap to identify unique chunks. UDP sends
one framed datagram per pacing interval per transfer, deduplicates datagrams,
and requires every chunk. UDP has no application retransmission, FEC or delivery
acknowledgment. Loss therefore causes incomplete transfer and eventual timeout.
The default 1,200-byte payload avoids IP fragmentation with ordinary MTUs.
Larger configured chunks can cause fragmentation and are an explicit experiment.

On collection closure, application generation and training stop. Already
queued ns-3 transport/link data may drain after closure and cannot contribute
to the next round. Socket close is graceful TCP behavior, not an instantaneous
network purge. The final drain interval allows queued packets and acknowledgments
to be observed. Flow Monitor counters are not equal to workload payload counters.

## Metrics and traces

`RoundStart(round, selectedCount)` uses a count; individual selected IDs are
listed in the client/event CSVs. Other trace sources implement the SRS names:
GlobalModelReceived, LocalTrainingStart, LocalTrainingComplete,
ClientUpdateReceived, ClientDropped, RoundComplete. ClientDropped includes an
explicit reason for dropout, timeout or cancellation. Its name is broader than
the CSV `dropped` column, which counts explicit dropout/hook failure only.

Round CSV begins with the exact ten required columns, followed by `required`,
`quorum_met`, and `aborted`. Client CSV begins with the required eight columns,
followed by per-client downlink/uplink payload counters. `aborted=1` identifies
an edge round cancelled by its upstream parent, potentially before its own
deadline. Automatic root rounds are never aborted by this example.

Bytes count unique complete **application chunks received while the round is
open**, including chunks from incomplete/cancelled transfers. A partial TCP
frame still in reassembly at closure is not counted. Counters exclude framing,
IP/TCP/UDP/MAC headers, acknowledgments and retransmissions. Completed transfers
have exactly their configured payload size; counter sums match client summaries.
Use optional pcap/Flow Monitor to assess protocol traffic and congestion.

Client timings in milliseconds:

| Field | Measurement |
|---|---|
| download_ms | round start to fully received model; includes connection/queue delay |
| training_ms | local training start to local training completion |
| upload_ms | local update start to fully received update at its server |
| total_ms | round start to client terminal state, before server aggregation |

Missing/incomplete phases use **-1**, never fabricated zero. Unselected rows
have `selected=0`, `status=not_selected`, zero payload counters and missing
timings. The analysis includes successful clients only in phase means and
reports failed/cancelled outcomes separately to expose censoring.

## Randomness and heterogeneity

`AssignStreams` assigns one explicit participation stream, then one dropout
stream and two training streams per client. Training streams stay separate
from dropout. The random subset uses a partial Fisher–Yates shuffle without
replacement. Set seed and run before constructing random objects.

Uniform samples lie in `[mean*(1-spread), mean*(1+spread)]`. Lognormal uses
`mu=log(mean)-sigma^2/2`, so mean is correct before clipping; spread is sigma
in log space. Samples are capped at 10,000 seconds, including Uniform. A zero
mean returns zero in all modes. Clipping changes the realized mean near the
upper bound. Client profiles independently override payload sizes and scale
training means; examples can also vary per-client access rates.

## Hierarchical FL

Every edge node hosts a manual-round `FlServerApplication` for its leaf group
and a root-facing `FlClientApplication`. Its asynchronous training hook starts
one downstream communication round when the cloud model finishes downloading.
After leaf quorum and edge aggregation, it sends one update of configured
aggregate size to the cloud. This is actual store-and-aggregate communication;
no numerical model averaging is performed. A failed leaf quorum causes an
upstream `hook_failed` outcome. Cloud timeout aborts active downstream work.

All edges are selected by the root; cloud requires all edge aggregates. Leaf
participation and quorum apply inside each group. Root success counts edges,
not leaf updates; cloud-facing `training_ms` is subtree work duration, not
leaf computation alone. Outputs separate these levels. Root and edge round
IDs are local; `edge-round-map.csv` maps them, including situations where a
cloud model times out before reaching an edge. An edge may execute fewer than
NumRounds in that case. Payload sizes in this example are homogeneous; custom
helper profiles can be used independently in each subtree.

## External interfaces

`SetRoundFinishedCallback` supplies an immutable `FlObservation`. During that
callback, `ApplyAction` can set the next round's participation, quorum and
timeout without resetting the policy RNG stream. It requires the default
RandomFractionPolicy. `SetTrainingHook` can integrate a compute abstraction or
edge server through an asynchronous simulator-thread callback. It also accepts
a cancellation hook; stale completion callbacks are ignored by round/state.

`external_bridge.py` loads a trusted Python adapter outside the C++ core and
converts completed-round JSONL into an action CSV. The adapter may call real
ML code or M10/RL code, but only the documented workload actions are replayed.
`--actionsFile` applies each action after its numbered round on a subsequent
run. This is **offline two-pass replay**, not wall-clock synchronous co-simulation,
tensor transport, or real-time training feedback. No result claims otherwise.

## Test-network controls and example LAN defaults

Byte-accounting/timing tests use permanent ARP entries inside their fixture so cold ARP queue overflow does not invalidate a loss-free comparison. A separate receive-error test deliberately drops one client's packets and checks timeout without training. Production UDP/ARP semantics remain unchanged. Basic/demo CSMA LANs and hierarchical LANs now default to 1 microsecond propagation; the routed straggler preset keeps 1 ms. Console summaries distinguish rounds reaching quorum from timeouts.
