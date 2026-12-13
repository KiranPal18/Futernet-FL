# TCP persist-timer compatibility repair

One original ns-3 file is changed: `src/internet/model/tcp-socket-base.cc`.
The exact patch and original/patched SHA-256 values are in `../patches/`.

A previous straggler run exposed a persist callback on a closing socket whose
next sequence had no queued probe byte. Dereferencing that missing item crashed
ns-3. The repair restricts timer scheduling to eligible connection states,
rechecks state/window/endpoints on expiry, and handles absent queued data
without dereferencing it. An open zero-window connection retains a backed-off
timer so later application data can still be probed.

The repair supports reliable execution of the required TCP/straggler workload;
it adds no separate networking experiment or FL feature. A regression in the
`futurenet-fl` suite covers closed/closing states, empty buffers, reopened
windows and detached endpoints. The stock `tcp-zero-window-test` suite can also
be run using the commands in `../README.md`.
