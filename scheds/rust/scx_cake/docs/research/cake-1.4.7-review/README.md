# scx_cake 1.4.7 nightly review

Reviewed 2026-12-13 on `RitzDaCat/scx_cake-nightly`. All source references
are relative to `e886c3d2e365` (1.4.7). The comparison starts at
`2b867d9ceeb9` (1.4.6).

**Keep the 1.4.7 changes for the next build.** In ordinary ShadowGate
play the candidate gained **3.68 FPS** and saved **10,237 ns per frame**.
It won all four pairs. With eight CPU workers it lost **0.24 FPS** and
cost **1,152 ns per frame**, but the 0.1% low rose **20.42 FPS**.

**Fix queue progress and LTS loading before promoting the build.** Both
problems existed before 1.4.7. Reverting the handoff changes would leave
both in place. The review used stock sched_ext kernels and needs no custom
kernel patch. It did not change the desktop scheduler.

| Review question | Answer | Evidence |
|---|---|---|
| Did the game run the new code? | Yes. The experiment still printed 1.4.6. | Both executables reproduced byte for byte. [Build identity](#build-identity) |
| Which change earned the gain? | The game tested the changes together. | [Four launch pairs per condition](#shadowgate-results) and [the next comparison](#what-to-check-next) |
| What could leave work queued? | A stale counter reset can erase a new service credit. | [Controlled callback interleaving](#1-a-runnable-task-can-lose-its-service-credit) |
| What fails to load? | A ranked two-CCD layout on CachyOS 6.18.67 LTS. | [Guest verifier comparison](#2-the-lts-verifier-rejects-one-ranked-layout) |
| Which placement inputs can be wrong? | IRQ masks, probe origin and CPU class. | [IRQ race](#3-concurrent-irq-updates-can-exclude-every-fixed-home), [probe fallback](#4-an-unpinned-probe-can-be-counted-as-cross-cpu), [capacity test](#5-a-policy-cap-can-turn-equal-cores-into-different-classes) |
| Can another die miss work? | Yes, during deferred queue insertion. | [Remote rescue replay](#6-a-second-cache-domain-can-miss-newly-queued-work) |
| Which callback costs changed? | Dispatch fell 0.547 ns and idle updates rose 0.347 ns in a separate experiment. | [AppSim timings and limits](#appsim-callback-timings) |

## What changed in 1.4.7

Cake can let a newly woken task run next on the CPU that woke it. If the
waker blocks promptly, the pair avoids moving work to a cold core. If it
keeps running, the new task waits. The handoff threshold decides when to
take that risk.

The old calculation subtracted two similar probe medians. That difference
can be tiny even though the waker needs a full wake-and-block cycle.
[The loader](../../../src/main.rs#L441) now uses twice the sum of the two
medians, clamped to 1,024 through 12,000 ns. It also derives the pipeline
stage threshold separately from 100 times the cross-CPU median, clamped to
64 through 256 microseconds.

| Using the [test inputs](../../../src/main.rs#L2567) of 505 ns local and 552 ns cross-CPU | 1.4.6 | 1.4.7 |
|---|---:|---:|
| Handoff threshold | 512 ns | 2,114 ns |
| Wait above which Cake drops handoff confidence | 1,024 ns | 4,228 ns |
| Deep-idle threshold | 4,000 ns | 4,228 ns |
| Minimum slice | 512 ns | 512 ns |
| Stage threshold | 64,000 ns | 64,000 ns |

The example widens the decision window by 1,602 ns. The game captures
do not record the startup probe values used in those launches.

On hosts whose CPU IDs fit in one 64-bit word,
[CPU selection](../../../src/bpf/cake.bpf.c#L2377) can now return a
short non-stage task or a non-stage I/O worker to its idle CPU while
the other hardware thread on that core is busy. The idle claim,
affinity, interrupt and seat checks still apply.

On synchronous wakes, a worker with `PF_IO_WORKER` can also try
[serial placement](../../../src/bpf/cake.bpf.c#L2341) or keep its previous
CPU. Fixed homes come first. The [serial path](../../../src/bpf/cake.bpf.c#L2113)
rejects stage tasks and needs at least three quarters of the waker's cache domain
idle on this host. Eight busy workers on 16 logical CPUs can therefore
close that path. The game captures lack branch counts to say how often
it did.

## ShadowGate results

The December 11 runs contain 84,538 ordinary and 65,105 loaded MangoHud
frame samples. A is `v146` and B is `exp1`. Changes below are B minus A.
Lower times and higher FPS are better. A frame includes the game, driver
and scheduler. A saving per frame cannot be assigned to one BPF call.

| Metric | Ordinary A | Ordinary B | Change | 8 workers A | 8 workers B | Change |
|---|---:|---:|---:|---:|---:|---:|
| Mean FPS | 600.167 | 603.847 | **+3.680** | 462.208 | 461.964 | **-0.244** |
| Mean ns/frame | 1,666,313.1 | 1,656,075.7 | **-10,237** | 2,163,569.6 | 2,164,721.2 | **+1,152** |
| Frame p99, ns | 1,847,262 | 1,838,261.5 | -9,000.5 | 2,454,065 | 2,454,868 | +803 |
| Frame p99.9, ns | 2,078,230.5 | 2,024,070 | -54,160.5 | 2,735,617 | 2,741,761 | +6,144 |
| 1% low, FPS | 512.83 | 515.10 | +2.27 | 381.21 | 381.61 | +0.40 |
| 0.1% low, FPS | 396.32 | 403.21 | **+6.89** | 283.28 | 303.69 | **+20.42** |
| Simulated input p99, ns | 1,731,012.5 | 1,713,248 | -17,764.5 | 2,267,886 | 2,265,467 | -2,419 |

The 0.1% low uses the **mean of the slowest frames**. The p99.9 is
the **boundary** of that tail. With eight workers, the slowest eight
frames per launch could improve while the boundary worsened. The 0.1%
low rose in three of four pairs in each workload.

| Workload | A slot / B slot | A FPS | B FPS | Change in FPS | Change in ns/frame | Change in p99, ns |
|---|---|---:|---:|---:|---:|---:|
| Ordinary | 1 / 2 | 607.331 | 607.722 | +0.391 | -1,060 | +10,490 |
| Ordinary | 4 / 3 | 600.078 | 601.910 | +1.832 | -5,073 | +2,682 |
| Ordinary | 6 / 5 | 593.583 | 601.738 | +8.154 | -22,829 | -41,164 |
| Ordinary | 7 / 8 | 599.675 | 604.017 | +4.342 | -11,987 | -19,751 |
| 8 workers | 2 / 1 | 462.118 | 461.935 | -0.182 | +854 | +11,809 |
| 8 workers | 3 / 4 | 463.149 | 460.946 | -2.202 | +10,316 | +4,403 |
| 8 workers | 5 / 6 | 464.526 | 465.470 | +0.944 | -4,366 | -23,962 |
| 8 workers | 8 / 7 | 459.040 | 459.503 | +0.463 | -2,197 | -9,404 |

**How much weight to give the result.** The ordinary mean improved in
both orders. Even leaving out the largest win gives +2.19 FPS across the
other three pairs. Ordinary p99 improved in only two pairs. All ordinary
B launches also had less outside CPU activity than their paired A launch.
With four pairs per workload, the size of the scheduler's contribution
remains uncertain.

All 16 runs recorded `valid=true` and `quiet=true`. Each recorded
`pass=false` because `IO_GUARD` detected five blocking pipeline compilations
during play. Keep all the samples and the failure flags. The timing
comparison is useful, but the game still failed that check.

<details>
<summary>How to check the frame math and the rest of the timing data</summary>

Use `results.json` and `frames.csv.gz` in the sibling benchmark repository.

- `scx_cake_bench/runs/shadowgate_iouring_exp1_ord_146/` ran `ABBA BAAB`.
- `scx_cake_bench/runs/shadowgate_iouring_exp1_cpu8_146/` ran `BAAB ABBA`.

Group rows by slot. Each launch has `N - 1` elapsed intervals.
Compute `ns/frame = (last elapsed_ns - first elapsed_ns) / (N - 1)`
and `FPS = 1e9 / (ns/frame)`. Average each metric across the four
launches of an arm, with equal weight. Inverting the arm's mean FPS gives
a different answer. Adjacent launches form pairs. The 149,643 rows are
not independent comparisons.

For frame percentiles, sort each launch's `frametime_ms`, using zero-based
index `floor(q * N)` for p95, p99 and p99.9. For each low, invert the mean
of the slowest `floor(N / 100)` or `floor(N / 1000)` frame times.
Jitter is the absolute difference between adjacent frame times within one
launch. Take the median of the four launch summaries for each timing,
low and peak. Subtract before rounding. Half nanoseconds come from taking
a median across four runs. The `in_p99` field measures simulated input.
Physical input-to-photon delay was not measured.

| Other metric | Ordinary A | Ordinary B | 8 workers A | 8 workers B |
|---|---:|---:|---:|---:|
| Frame median, ns | 1,656,101 | 1,647,402 | 2,150,555 | 2,155,766.5 |
| Frame p95, ns | 1,770,542.5 | 1,761,470 | 2,323,459.5 | 2,326,627.5 |
| Worst frame, ns | 4,317,668 | 4,235,584 | 5,761,493.5 | 5,666,115.5 |
| Peak instantaneous FPS | 649.06 | 650.87 | 525.26 | 527.53 |
| Frame standard deviation, ns | 63,693 | 62,751 | 103,625 | 100,975 |
| Mean jitter, ns | 56,188 | 54,255 | 88,417 | 88,353 |
| Jitter p95, ns | 153,736 | 147,519 | 229,848 | 228,785.5 |
| Maximum jitter, ns | 2,383,932.5 | 2,394,404 | 3,354,127.5 | 3,279,216 |
| Simulated input median, ns | 835,383 | 836,844.5 | 1,092,670 | 1,089,794.5 |
| Mean adjusted outside CPU, % | 1.115 | 0.901 | 1.946 | 2.008 |
| Mean GPU use, % | 54.20 | 54.13 | 41.42 | 41.66 |

Peak instantaneous FPS uses the shortest interval reported in
`frametime_ms`. Outside CPU excludes the eight load workers. The harness
classified all slots as low adjusted noise. No captured frame exceeded
8.333 ms. The eight workers used 48.47% versus 48.48% of host CPU and
averaged 17,694.08 versus 17,689.68 bogo-ops/s, down 0.025%.

In every slot the loader log and executed hash agreed, the game
used sched_ext, the scheduler and enable sequence matched during and at
the end of play, and unregister restored the disabled state.

</details>

## Findings for Neon

For the older changes, start at `5686d06deb51` (1.4.3) and compare
`3da001387145` (1.4.4, core classes), `173f6b3d22fc` (1.4.5, wake
probes) and `2b867d9ceeb9` (1.4.6, event-driven IRQ tracking). The
1.4.7 diff changes timing and wake placement. None of the six findings
requires undoing that diff.

### 1. A runnable task can lose its service credit

**P1, inherited.** The failure reproduced with the 1.4.7 C callbacks in
a controlled interleaving. No live stall was induced.

[Pool accounting](../../../src/bpf/cake.bpf.c#L671) keeps two numbers.
`pending` counts task tokens that have yet to retire. `unserved` counts
inserts that a CPU can still claim. A cancellation can leave surplus
credits. [The repair](../../../src/bpf/cake.bpf.c#L706) looks for zero
pending tokens, then compares and clears only the credit count. The
credit count can return to the same number for different tasks. This
is the ABA race.

| Step in the same last-level cache (LLC) pool | Pending | Unserved | Queue depth |
|---|---:|---:|---:|
| Cancel two pooled tasks via `cake_quiescent(p, 0)` | 0 | 2 | 0 |
| CPU A reads both counters, pauses before compare-and-swap | 0 | 2 | 0 |
| CPU B clears the stale credits | 0 | 0 | 0 |
| Two new inserts land | 2 | 2 | 2 |
| A's old comparison succeeds, clears both and gives back one | 2 | 1 | 2 |
| Serve one task and retire its token | 1 | 0 | 1 |

Now [`cake_pool_serve`](../../../src/bpf/cake.bpf.c#L694) returns before
trying the real dispatch queue (DSQ). [Idle entry](../../../src/bpf/cake.bpf.c#L3221)
also saw zero credits and issued zero kicks. Even an eligible CPU can
leave the last task waiting.

**Compare both counters in one atomic operation.** With a packed word,
guard the low half against borrowing from the high half when a claim
races another claim at zero. Preserve the ordering
between publishing an insert and checking the idle CPUs. Give a visible,
eligible task a bounded recovery path if credits are wrong. Replay the
table and require two successful moves, zero final counts and no repeated
idle kicks after cancellation. Include competing claims and failed moves.

The committed [pool fixture](../../../bench/pool_regressions.c) passes
its original cases. To replay this race, use the committed fixture with
the [callback extractor](../../../bench/pool_regressions.py), pause CPU A
at [the compare-and-swap](../../../src/bpf/cake.bpf.c#L711) and run
the two intervening steps before resuming A.

At review time an uncommitted edit expected `counts` and packed-field
constants. It cannot compile against the separate fields
in 1.4.7. That edit is a test proposal. The runtime fix is still open.

### 2. The LTS verifier rejects one ranked layout

**P1 for compatibility, inherited.** A four-CPU load succeeds on
`6.18.67-1-cachyos-lts`. The [preferred-die case](../../../src/main.rs#L2362)
with 32 logical CPUs, two CCDs and 16 ranked SMT pairs takes
`cake_enqueue` past the verifier's 1,000,000-instruction budget. The
irregular two-LLC case passes. The failure also reproduced in 1.4.3,
1.4.5 and 1.4.6. The LTS comparison did not include 1.4.4.

| Guest load check | Result |
|---|---|
| 1.4.7 on `7.3.8-1-cachyos` | [All 31 layouts](../../../src/main.rs#L2281) passed, including the ranked case and 1,024 CPUs |
| 1.4.7 on 6.18.67 LTS, ranked case | `E2BIG` at 1,000,001 processed instructions |
| Temporary 1.4.7 change on 6.18.67 LTS | Both preferred-die cases passed, ranked `cake_enqueue` processed 249,989 instructions |

**Have the verifier check the idle picker separately.** The temporary
build removed `static` from the [declaration](../../../src/bpf/cake.bpf.c#L1836) and
[definition](../../../src/bpf/cake.bpf.c#L2448) of `cake_pick_idle_clean`.
Keep `__noinline` and the trusted task argument. The deepest call chain
stayed at eight frames. The instruction counts measure verifier work.
Runtime ns per call still need measuring.

The 54 standard release tests passed. The extra verifier tests loaded
BPF in isolated guests without attaching Cake. Before merging a fix,
repeat both tests on supported kernels, including 6.13 and 6.16, and
run [the call-depth check](../../../bench/call_depth.py) on the exact
object. The temporary change was discarded.

### 3. Concurrent IRQ updates can exclude every fixed home

**P2, introduced in 1.4.6.** [`cake_irq_hot_set`](../../../src/bpf/cake.bpf.c#L790)
counts hot CPUs before it atomically adds a bit. On two SMT cores with
siblings (0, 2) and (1, 3), CPUs 0 and 1 can both see an empty mask and
individually pass the strict minority check. Together they produce
`hot_words=0x3` and `hot_cores=0xf`.
[Fixed-home selection](../../../src/bpf/cake.bpf.c#L1899) then excludes
both cores. Tasks can still run.

A second interleaving cleared the core mask while sibling 2 became hot,
leaving `hot_words=0x4` with `hot_cores=0`. Both cases used controlled C
callbacks. All 336 game snapshots showed consistent masks
`0x2000` and `0x2020`. The snapshots cannot rule out shorter races.

**Reserve a place under the cap atomically** on the infrequent update
path. Derive or reconcile the core mask from current sibling bits.
Test simultaneous set/set and clear/set, including siblings in different
words. Assert the minority limit and a correct mask after both updates.

### 4. An unpinned probe can be counted as cross-CPU

**P2, introduced in 1.4.5 and used by 1.4.7.** If CPU selection or pinning
fails, [startup calibration](../../../src/main.rs#L519) puts an unpinned
ping-pong result in the cross-CPU field. A one-vCPU guest reported
`same 0 ns / cross 990 ns`. The zero meant missing. Both threads could
only run on the same CPU.

That one value set a 2,970 ns handoff threshold, 2,976 ns minimum slice,
5,940 ns deep-idle threshold and 99,000 ns stage threshold. It also fed
the tick predictor. This case says nothing about the desktop's actual
probe values.

**Track where each probe ran.** Choose permitted CPUs, prefer different
cores in one LLC and distinguish an unpinned sample from a pinned pair.
Keep a valid same-CPU reading when a cross-CPU pair is unavailable.
Exercise one CPU, SMT-only, restricted affinity and
failed pinning. Also correct [the flag description](../../../README.md#L228).
With a valid cross sample, `--handoff-ns` no longer moves the stage cutoff.

### 5. A policy cap can turn equal cores into different classes

**P2, 1.4.4 classification change.** Without kernel class masks,
[the loader](../../../src/core_performance.rs#L385) uses capacity after
frequency limits to infer little cores. A synthetic input with two
identical SMT cores, both raw capacity 1,024 and reference 5,000,000 kHz,
gave effective capacities 1,024 and 1,023 after one policy ceiling fell
to 4,999,000 kHz.

On a single-LLC host, [the capacity mask](../../../src/main.rs#L1551)
can then [discard an entirely idle core](../../../src/bpf/cake.bpf.c#L1554)
before considering whether a higher-ranked core is already busy. The
reviewed 9800X3D reported uniform capacities.

**Separate CPU class from rank.** Use validated hardware classes or raw
architectural capacity for the hard filter. Keep policy limits in the
ranking. Verify that the 1 MHz cap changes rank without creating a hybrid
class, and that genuine P, E and LP-E classes keep their ordering.

### 6. A second cache domain can miss newly queued work

**P2, inherited publication gap.** A queue marker tells a CPU whether
to look for work in another LLC. A direct insert from `ops.enqueue`
can record the destination first. In the reviewed kernel,
`scx_dsq_insert_commit` records the direct dispatch and
`scx_do_enqueue_task` completes it after the callback returns. A CPU
on another die can inspect the queue between those events.

1. [The producer](../../../src/bpf/cake.bpf.c#L1829) registers a token,
   requests insertion and leaves the marker set.
2. [A second CPU](../../../src/bpf/cake.bpf.c#L1764) clears the marker,
   sees physical depth zero and leaves it clear.
3. The insertion lands with `pending=1`, `depth=1` and `mark=0`.
   [Foreign rescue](../../../src/bpf/cake.bpf.c#L2988) skips the pool
   until a producer or local dispatcher republishes it.

Local service succeeded in the replay. This case affects remote rescue
and requires multiple LLCs. It cannot explain the single-LLC game result.

**Check for pending publication before retiring the marker.**
Allow a stale marker to clear after cancellation. Test a delayed insert,
a remote retire and then publication without a second insert. The 1.4.6
[early return](../../../src/bpf/cake.bpf.c#L665) also merits the
[store-ordering model](../../../bench/pool_mark_ordering.py). An
unconditional mark exchange alone cannot close the delayed-insert gap.

## Build identity

Both ShadowGate executables report `cake_1.4.6`. The following offline
rebuilds matched the complete SHA-256 in `executed_loader_sha256` and
`loader.log_sha` for **all 16 launches**.

| Artifact | Source used | Loader SHA-256 prefix | Embedded BPF prefix |
|---|---|---|---|
| A, `v146` | 1.4.6 | `b1ee0c6351a9` | `29e5d2e51fe6` |
| B, `exp1` | 1.4.7 production sources with 1.4.6 package metadata | `e2308e748fb5` | `fd9a3c300de7` |
| Local 1.4.7 release | 1.4.7 sources and package metadata | `ef4e9d6d1031` | `cac74a5db1f2` |

B and the local 1.4.7 release have identical bytes in **all 23 executable
BPF sections** and their relocations. The only differing section was
`.BTF`. Replacing the Cargo output directory hash in the embedded paths
made both 417,384-byte objects identical. A and B have different
`struct_ops/cake_select_cpu` instructions.

The archived `expected_bpf_sha256` values differ between workloads for
each identical loader, and none matches its embedded object. Use the
executed loader hashes and byte comparisons above for attribution.
The builds establish which code ran. They cannot establish which
placement branch produced the gain.

<details>
<summary>How to reproduce the comparison and verify the hashes</summary>

Use isolated builds with the same absolute workspace path. The paths
enter the binary. The review used rustc 1.97.1, Clang 23.1.5, the locked
dependencies and `-C target-cpu=native` on the Ryzen 7 9800X3D. No
scheduler activation is needed.

1. Start with `2b867d9ceeb9` for A, including its `Cargo.lock` and
   manifests. For B, change only `scheds/rust/scx_cake/src/main.rs` and
   `scheds/rust/scx_cake/src/bpf/cake.bpf.c` to the blobs at
   `e886c3d2e365`. These are the only production source files changed.
2. For each tree, build with `cargo build --release --locked --offline -p scx_cake`
   and hash `target/release/scx_cake`. Compare against both workloads'
   per-launch hashes. Do not infer identity from the version banner.
3. Locate `bpf.bpf.o` via `include_bytes!` in the generated `bpf_skel.rs`.
   Check that the full object occurs exactly once in that executable.
   A build directory can hold several objects. Compare each ELF section
   and the relocations against the versioned 1.4.7 build.

```text
A loader   b1ee0c6351a9b0cdfe9a13df152de36cc3b5e59510928b71fc6d31ec5f0cef08
A BPF      29e5d2e51fe6420e98e1cec17c6711c1f2f152fee1c185ba87e4d3257afb9418
B loader   e2308e748fb583a9cb1368e471958eb7f09310daee5dd793ba01ae86b92aaf46
B BPF      fd9a3c300de7a4bf87114e66f38723a19c9701439e0826ed8a0d31f7bc192629
1.4.7 ELF  ef4e9d6d103176d5ce7e03f81b4c4411886112ba4a29ab5ce96fb31855ab1ce4
1.4.7 BPF  cac74a5db1f2190b166f0382919767909e944fd61e482c20093d5b5726198b86
```

The BPF path components were `scx_cake-908123bc87565b0d` for B and
`scx_cake-2666a7f726f10dfd` for the local 1.4.7 release.

</details>

## AppSim callback timings

The December 11 AppSim run used a synthetic workload with
[BPF runtime accounting](../../PERFORMANCE.md) on. Its working-tree tag
matches the reviewed changes, but the rebuilt executable hashes differ.
These timings belong to the archived AppSim binaries.

Dispatch was faster in **4/4** pairs. Idle updates were slower in
**4/4**. Mean enqueue time fell, but
one pair accounted for the gain. Compare the total separately because
the callbacks run at different rates.

| BPF callback | A ns/call | B ns/call | Change in ns/call | Faster pairs |
|---|---:|---:|---:|---:|
| `select_cpu` | 79.271 | 79.298 | +0.027 | 1/4 |
| `enqueue` | 146.014 | 144.871 | -1.143 | 1/4 |
| `dispatch` | 17.713 | 17.166 | -0.547 | 4/4 |
| `running` | 23.424 | 22.900 | -0.524 | 3/4 |
| `stopping` | 18.9994 | 18.9989 | -0.0005 | 1/4 |
| `update_idle` | 9.525 | 9.872 | +0.347 | 0/4 |
| `quiescent` | 9.540 | 9.665 | +0.125 | 0/4 |
| `irq_leave` | 886.121 | 843.467 | -42.654 | 3/4 |

Total BPF time averaged 26.7663 to 26.6934 ms per second, lower in
one pair. AppSim frame p99 fell 1,525 ns and p99.9 fell 1,600 ns,
each in all four pairs. The 0.1% low rose 5.40 FPS. Chain p99 rose
135 ns. Mean throughput held at 2,079.09 FPS to two decimals.

<details>
<summary>AppSim attribution and measurement limits</summary>

`scx_cake_bench/runs/cost/20261211T112202_appsim/` holds the eight
`ABBA BAAB` slots. All reported valid, attached throughout and restored,
with no recorded stalls. The 748,475 frame rows cover three chain
stages and 47 background threads. Take total nanoseconds divided by
calls within each slot, then average the four slots per arm. Host busy
averaged 31.36% and 31.30%. External CPU averaged 2.385% and 2.745%.
Two A slots and three B slots had noise warnings.

The recorded loaders start with `65b8d070e062` and `4caebbf1f3ce`.
The harness labels B `2b867d9ceeb9-wt4e00ed`. The reviewed source diff
plus the uncommitted pool test reproduced the six-digit tag. The command
below depends on that local edit to `bench/pool_regressions.c`.

```sh
git diff 2b867d9ceeb9 -- scheds/rust/scx_cake/src scheds/rust/scx_cake/bench | sha256sum
```

The ShadowGate runs used separate executables and had BPF accounting off.

</details>

## What to check next

1. Fix the two P1 cases independently. Repeat cancellation, racing
   inserts and failed claims, then load the exact resulting BPF on the
   ranked LTS layout and the full topology matrix.
2. Keep the event-driven IRQ path and separate measurement of same-CPU
   and cross-CPU wakeups. Check the four P2 cases before tuning the
   thresholds again. Measure the cost of each correction in ns/call.
3. For a game retest, use the same settings, precache the missing
   pipelines, match outside CPU use and retain the order reversal.
   Record the exact executable and embedded BPF hashes for each arm.
   Compare ordinary and eight-worker play separately. Keep mean
   ns/frame, 0.1% lows, p99, p99.9 and simulated input together.
4. To isolate the gain, compare the old and new calibration with each
   of the old and new placement rules. Count serial attempts, actual
   placements, busy-sibling returns and `PF_IO_WORKER` synchronous
   wakes in a separate diagnostic run. Keep instrumentation off for
   the frame comparison.
