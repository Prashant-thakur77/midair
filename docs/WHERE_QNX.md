# Where the QNX code is

Every QNX API MIDAIR calls, with the file, line and function it is called from. Written by `tools/where_qnx.py` from the source; `--check` fails when this file is stale. QNX-only code is compiled with `__QNX__`; the host build uses POSIX stand-ins for the same calls.

## Security and the breaker

| API | used for | where (file:line, function) |
|---|---|---|
| `secpol_resmgr_attach` | attach /dev/breaker/F1..F8 under the security policy, so only the types the policy names can open it | `qnx/lockoutd/lockoutd_qnx.inc:156` qnx_serve() |
| `ChannelCreate` | lockoutd's channel, created with _NTO_CHF_DISCONNECT and _NTO_CHF_UNBLOCK | `qnx/lockoutd/lockoutd_qnx.inc:126` qnx_serve() |
| `_NTO_CHF_DISCONNECT` | the kernel tells lockoutd when a feederd connection dies: the feeder goes BLIND | `qnx/lockoutd/lockoutd_qnx.inc:126` qnx_serve() |
| `io_close_ocb` | a closed feederd connection makes its feeder BLIND (and trips it in fire season) | `qnx/lockoutd/lockoutd_qnx.inc:101` io_close_ocb()<br>`qnx/lockoutd/lockoutd_qnx.inc:144` qnx_serve() |
| `ConnectClientInfo` | the caller's credentials, checked against the role it claims | `qnx/common/ipc.c:91` ipc_server_wait()<br>`qnx/lockoutd/lockoutd_qnx.inc:54` ocb_calloc() |
| `iofunc_func_init` | resource-manager handlers for /dev/breaker | `qnx/lockoutd/lockoutd_qnx.inc:142` qnx_serve() |
| `devctl` | breaker commands from feederd, crewd and linecheck (status in ret_val) | `qnx/common/bkr.c:66` bkr_cmd()<br>`qnx/lockoutd/lockoutd_qnx.inc:143` qnx_serve() |
| `timer_create` | lockoutd's 1 ms pulse: GOOSE retransmission and breaker supervision | `qnx/lockoutd/lockoutd_qnx.inc:173` qnx_serve() |

## Messages between processes

| API | used for | where (file:line, function) |
|---|---|---|
| `name_attach` | named channels: feederd (sample pulses), linecheck (close tests), lockoutd on the host build | `qnx/common/ipc.c:37` ipc_server_open() |
| `name_open` | clients connect by name | `qnx/common/ipc.c:129` ipc_connect() |
| `MsgReceive` | the server side of every request | `qnx/common/ipc.c:60` ipc_server_wait() |
| `MsgReply` | answers, with the status code | `qnx/common/ipc.c:86` ipc_server_wait() |
| `MsgError` | refusals | `qnx/common/ipc.c:96` ipc_server_wait() |
| `MsgSendPulse` | samplerd wakes feederd when new samples are in its ring; lockoutd asks linecheck for a close test | `qnx/common/ipc.c:150` ipc_pulse() |

## Raw Ethernet (/dev/bpf)

| API | used for | where (file:line, function) |
|---|---|---|
| `BIOCSETIF` | bind to the process-bus interface | `qnx/common/ethio.c:28` ethio_open()<br>`qnx/samplerd/samplerd.c:93` rx_open() |
| `BIOCSBLEN` | buffer size for a burst of 9-2LE frames | `qnx/samplerd/samplerd.c:90` rx_open() |
| `BIOCIMMEDIATE` | deliver each frame as it arrives | `qnx/samplerd/samplerd.c:99` rx_open() |
| `BIOCSETF` | kernel filter: only SV and GOOSE EtherTypes reach samplerd | `qnx/samplerd/samplerd.c:112` rx_open() |

## Real time

| API | used for | where (file:line, function) |
|---|---|---|
| `pthread_setschedparam` | SCHED_FIFO priorities per thread (ARCHITECTURE §1) | `qnx/common/rt.c:22` rt_setup() |
| `ThreadCtl` | runmask: protection threads on their own cores, service processes on core 0 | `qnx/common/rt.c:37` rt_setup() |
| `mlockall` | no page faults after start-up | `qnx/common/rt.c:18` rt_setup() |
| `ClockCycles` | receive stamps and decision times | `qnx/common/timeutil.h:26` mt_cycles() |
| `SYSPAGE_ENTRY` | cycles per second, to turn ClockCycles into time | `qnx/common/timeutil.h:35` mt_cycles_per_sec() |
| `clock_nanosleep` | absolute-time periodic loops | `qnx/edged/edged.c:242` edged_main()<br>`qnx/labeller/labeller.c:545` labeller_main()<br>`qnx/recorder/recorder.c:833` recorder_main() |
| `shm_open` | the sample rings and status blocks (seqlock, one writer each) | `qnx/common/shm.c:26` midair_shm_map() |

## Logging

| API | used for | where (file:line, function) |
|---|---|---|
| `slog2_register` | one slog2 buffer set per process | `qnx/common/mlog.c:37` mlog_init() |
| `slog2c` | log lines | `qnx/common/mlog.c:56` mlog()<br>`qnx/common/mlog.c:66` mlog_event() |

## Image, start-up and policy files

| file | what it is |
|---|---|
| `qnx/image/slm-rpi5.xml` | SLM: start order, dependencies and restart of every process on the Pi 5 |
| `qnx/image/slm-qemu.xml` | SLM: the same for the QEMU image |
| `qnx/image/slm-rpi5-mono.xml` | SLM: the monolith build (isolation A/B, ARCHITECTURE §4) |
| `qnx/image/gen_slm.py` | writes the SLM files from one table |
| `qnx/image/secpol/midair.policy` | security policy: which type may open /dev/breaker and /dev/bpf |
| `qnx/image/rpi5/midair-start.build` | Pi 5 image additions |
| `scripts/build-qemu-image.sh` | QEMU x86_64 image build |
| `scripts/make-policy.sh` | compiles the security policy |
