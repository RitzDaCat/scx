# scx_cake design

The scheduling policy in this checkout. Commands and flags: [README.md](./README.md).
Measurements and history: [STATE.md](./STATE.md).

## Idea

Run waiting tasks quickly **without moving them away from the cache they need**.
Inputs: task behaviour, idle CPUs and topology. Games are never identified by name.

| Term | Meaning |
|---|---|
| CPU | a logical CPU; SMT siblings share one core |
| LLC | last-level cache shared by a group of CPUs (an AMD CCD) |
| One-word host | every present CPU ID is below 64, so one 64-bit word holds a CPU set |
| Handoff floor | startup-calibrated wake-then-block quantum (`2 x (same + cross)` pinned ping-pong probe within permitted CPU affinity, 1,024 to 12,000 ns; fallback 1,464 ns): a run this short "woke someone and got out of the way" |
| Seat | one-word hosts: the CPU a stage task last blocked on. Others avoid it while it sits idle; once something else runs there, the stage may take it back |
| Fixed home | one-word hosts: a physical core in the active gaming tier (`cake_home_tier_word`) claimed every 64 blocks by an unpinned, non-hog (`mean burst < 3 ms`), `nice <= 0` non-batch/non-idle thread running >= 1/5 (20%) of a 64 ms window (released below 1/10 = 10%), tracked in a 512-slot PID hash table, primary-CPU owner/elevated-nice bitmasks (`cake_home_owners`, `cake_home_nice`), and SMT-expanded `cake_home_cores`. A 4 Hz `cake_home_census_tick` accumulates busy logical CPUs across four 64 ms windows against `cake_home_sat_lim` (`87.5%` of gaming-tier logical CPUs): below saturation, homes scale up to `cake_home_limit` (`50%` of gaming-tier physical cores); at or above saturation, Cake enters `heavy_only` capped at `cake_home_cap` (`25%` of gaming-tier physical cores, `>= 25%` on / `< 15%` off), where higher-tier anchors (`nice < 0`, then heavy stages) evict lower-tier owners (`cake_home_evict_lower`). Past `50%` heavy saturation (`cake_home_crowded`), all homes disable. Background `nice > 0`, continuous compute hogs (`>= 3 ms`), `SCHED_BATCH`, and `SCHED_IDLE` tasks never claim homes or increment the census. Stale homes unsampled past 2 s are reclaimed before ranking |
| IRQ-busy | an IRQ sink sampled via periodic `bpf_timer` `kernel_cpustat` (`IRQ + softirq`), or IRQ-hot on a patched kernel ([signals](#interrupt-aware-placement)) |

| Queue | Holds |
|---|---|
| CPU-local queue | the kernel's per-CPU queue: what that CPU runs next |
| Owner queue | one per CPU, ordered by virtual runtime; other CPUs may steal from it |
| LLC wake pool | one per LLC, ordered by virtual runtime (one shared pool when the layout does not fit) |

Task classes come from the kernel's per-task totals: mean wait = `run_delay / pcount`,
mean burst = `sum_exec_runtime / nvcsw`.

| Class | Rule | Used for |
|---|---|---|
| Interactive | `nice <= 0`, non-batch/non-idle, mean burst < `750 us` (`SLICE_NS >> 2`) | immune to hog preemption; preempts compute hogs past `~47 us` protect; overrides own-vs-pool margin against hog `own` and stops hog `keep_running` |
| Compute hog | `nice >= 0`, mean burst >= `1.5 ms` (`CAKE_GRANT_CAP_NS`) | slice tapered `750..375 us` by LLC pool depth; evicted off active fixed-home cores on continuation with `+1.5 ms` non-compounding vtime horizon |
| Starved | mean wait > mean burst | never preempted on wake; deeper wake key |
| Turn-starved | mean wait > 2 x mean burst | takes the wake path; may leave its home |
| Stage | mean burst >= calibrated seat burst (`100 x cross_median`, clamped 64 to 256 us) | earns a seat; keeps its home on SYNC wakes; may move to the preferred LLC |
| Sub-handoff | mean burst < `4 x` handoff floor when a whole idle core exists on the LLC, or `< 2 x` handoff floor when all cores are busy | keeps its warm home even when turn-starved or when its SMT sibling is busy |

---

## Where work goes

```mermaid
flowchart TD
    W["Task wakes"] --> S["select_cpu: fixed home, seat, warm home or idle claim"]
    S --> D{"Placed?"}
    D -->|Yes| L["CPU-local queue"]
    D -->|No| E["enqueue: choose a route"]
    R["Slice used up or forced requeue"] --> E
    E -->|claimed CPU or preempt| L
    E -->|stays home| O["Owner queue"]
    E -->|shared or hog eviction| P["LLC wake pool"]
    O --> X["dispatch: find work this CPU may run"]
    P --> X
    X -->|move| L
    L --> C["CPU runs the task"]
```

Affinity applies everywhere. A read of the per-LLC idle word or mask is only a candidate list;
**the atomic idle claim decides**. Kicks and preempt requests only notify a CPU.

### 1. CPU selection (`select_cpu`)

```mermaid
flowchart LR
    H["fixed home"] -->|no| B["seat retake"] -->|no| C["warm home"] -->|no| D["LLC idle claim (C1 < C2 < C3)"] -->|none| U["undecided (affinity check)"] --> E["enqueue"]
    H -->|busy home and no idle claim| E
```

| Step | Rule |
|---|---|
| Fixed home | An owner returns to its allowed home first with at least a `750 us` grant (matching its wake-preempt shield). If the home core sits in C3+ deep idle and a clean shallow-idle whole core exists on the same LLC, Cake redirects to the shallow core to avoid the C3 exit stall; if the home is currently busy (higher class or non-owner), Cake tries another allowed idle CPU on the same LLC before falling back to `enqueue`. Primary Fixed-Home CPUs (`cake_home_owners`) stay exclusive, while their SMT siblings (`cake_home_cores & ~cake_home_owners`) block external processes (`tgid != cake_home_tgid[cpu]`) and `nice > 0` tasks yet share V-Cache capacity with same-process (`same tgid`, `nice <= 0`) game workers once whole cores are busy |
| Seat retake | a stage task takes its seat back from a queued, unpinned, non-stage task that does not own an uncrowded fixed home on that CPU, with `PREEMPT` (enqueue reroutes that task); only once something else ran there, never on an IRQ-busy CPU |
| Warm home | the previous CPU, if idle (redirecting off C3+ deep idle when a shallow whole core is free on the same LLC, and on X3D multi-LLC hosts skipping secondary-CCD warm homes via `cake_pref_llc_has_room` whenever an exiled same-`tgid` game thread or stage can return to the preferred V-Cache LLC). Skipped for: a primary Fixed-Home CPU owned by another task or an external-`tgid` Fixed-Home SMT sibling (`cake_home_blocks_task`); a `WAKE_SYNC` wake that is neither a stage nor `PF_IO_WORKER`; a core whose SMT sibling is busy when a whole idle core is free in the task's gaming tier (`cpu_tier_word`), or for `nice > 0` tasks (when all tier cores are busy — `core_sat` — idle `prev_cpu` is retained for `nice <= 0`, `PF_IO_WORKER`, and sub-handoff tasks even if turn-starved); another task's held seat; turn-starved when an idle whole core exists; IRQ-busy; a contended core (wide hosts) |
| Idle claim | one-word hosts, inside one LLC (`cake_own_idle[llc]`): the task's, or the waker's for an external non-stage task on a multi-LLC host (keeping same-`tgid` game helpers on `cake_llc_pref_word`, pulling exiled game/stage threads back to `cake_llc_pref_word`, and falling back to `p->thread_info.cpu`'s LLC when the waker's LLC is full). Refreshes the target LLC's sharded idle word right before claiming, rotates starting picks (`cake_llc_rot`, `cake_cap_e_rot`) to prevent concurrent thundering-herd collisions, and prefers: big cores (hybrid), whole idle cores, shallow cpuidle (`C1 < C2 < C3`), non-seat and non-IRQ cores, unowned cores outside `cake_home_cores` (then SMT siblings outside `cake_home_owners`), platform core rank, then rotated ID |
| Undecided | if `prev_cpu` is no longer allowed on a one-word host, returns the highest-ranked allowed online CPU (`cake_online_word`, P-cores first on hybrid); otherwise passes `prev_cpu` straight to `enqueue` without a duplicate `select_cpu` idle sweep |

**Clean idle pick** (`enqueue` uses it for unplaced wakes, forced requeues, and displaced
continuations): one-word hosts rank the task's LLC in two passes, first skipping IRQ-busy CPUs,
C3+ deep-idle CPUs (when shallow peers exist), and CPUs with a tick due. If every claim loses,
multi-LLC hosts give up (so the caller can offer the work to another LLC) and single-LLC hosts
re-read the LLC idle word once. Wide hosts ask the kernel picker. Both take a whole idle core,
then any idle CPU.

### 2. Enqueue (selection did not place it)

| Case | Route |
|---|---|
| Kernel-thread wake, unpinned | clean idle CPU, flat 3 ms slice; else the wake path |
| Kernel-thread wake, pinned | its CPU's local queue, flat 3 ms; preempts if its key is more than 3 ms earlier than the occupant's live vtime |
| Turn-starved wake, or unpinned wake onto an idle `prev_cpu` | the wake path (`cake_enqueue_wake`: clean idle claim, preempt probe, or pool) |
| Wake whose CPU runs a task that is not starved (unpinned) | preempts via `cake_wake_preempt` + `cake_enq_preempt_vs` when eligible (below) and `local_dsq` is empty (`cake_local_nr_self == 0`); else pool + idle kick |
| Forced requeue, or seat collision (unpinned) | on Linux 7.3+/7.4+, an `SCX_TASK_REENQ_IMMED` bounce on an uncrowded fixed home reclaims the home with `PREEMPT`; otherwise claim a clean idle CPU; else for `SCX_TASK_REENQ_PREEMPTED` elevated-nice or fixed-home tasks run wake placement; else pool + idle kick |
| Pinned wake, own queue empty | its CPU's local queue at once, no dispatch pass: when that CPU is idle, or to preempt its occupant by the same test (never `SCHED_BATCH`/`SCHED_IDLE`), with its own slice |
| External compute-hog continuation on an active fixed-home core (unpinned) | evicted off primary `cake_home_owners` CPUs and external-`tgid` `cake_home_cores` SMT siblings (`cake_home_blocks_task`): tries a clean non-home idle CPU (`LOCAL_ON \| ENQ_IMMED`), else routes to the LLC wake pool with a non-compounding `+1.5 ms` vtime horizon (`CAKE_HORIZON_TAG`, stripped on re-enqueue via `cake_horizon_unbias`) + idle kick |
| Displaced continuation (another task already running on `prev_cpu`, unpinned) | tries a clean idle CPU (`LOCAL_ON \| ENQ_IMMED`) before falling back to the owner queue |
| Anything else: continuation, pinned wake, other wakes | its CPU's owner queue (a pinned wake may preempt by the same test, with its own slice, sent as a kick), then kick an idle CPU unless the task is still on its CPU with nothing else waiting there or in its pool |

**Wake path** (`cake_wake_place`), in order:

1. A wake racing its own switch-out goes to its owner queue.
2. A clean idle CPU (`LOCAL_ON | ENQ_IMMED`).
3. Preempt the CPU's occupant (`cake_wake_preempt`, never for `SCHED_BATCH`/`SCHED_IDLE` wakers, and never stacking onto a non-empty `local_dsq`):
   - **Interactive vs. compute hog:** a compute hog (`>= 1.5 ms`) never preempts an interactive occupant (`< 750 us`); conversely, an interactive wakee preempting a compute hog caps `protect` at `~47 us` (`SLICE_NS >> 6`) and biases the hog's live-vtime comparison by `+1.5 ms` (`CAKE_HOG_HORIZON_NS`).
   - **Priority & anchor shields:** non-hog `nice <= 0` occupants are shielded for `750 us` against `nice > 0` preemptors; elevated-nice occupants (`nice < 0`), stages on their seat, and uncrowded fixed-home owners keep a `750 us` shield unless the waker is starved; all other occupants get `min(burst-proportional wake_slice, 187.5 us)`.
   - **Hard vs. lazy preempt (`cake_enq_preempt_vs`):** emits `CAKE_ENQ_PREEMPT_LAZY` only for `nice > 0` wakees preempting equal-or-higher-priority non-hogs, upgrading to immediate `CAKE_ENQ_PREEMPT` whenever preempting a lower-priority occupant or compute hog.
4. The same test on up to `probe_depth` neighbours (`clamp(widest LLC / 5, 2, 6)`) in steal order (IDs below 128), capping ordinary protect at `min(wake_slice, 750 us)`.
5. The LLC wake pool, one more idle search and kick; if none is free, multi-LLC hosts offer it
   to an idle CPU on another LLC.

### 3. Dispatch

```mermaid
flowchart LR
    A["offer from another LLC"] --> B["own queue vs LLC pool (smooth slice margin)"] --> C["forward a kick"] --> D["steal owner queues"] --> E["other LLC pools (same-NUMA first)"] --> F["bounded keep running prev"]
```

| Step | Rule |
|---|---|
| Offer | multi-LLC: an idle CPU picked by another LLC serves that LLC's pool at once |
| Own queue or pool | pool first if the own queue is empty, `own` is a compute hog while the pool head is a non-hog `nice <= 0` task (`< 1.5 ms` burst, `375 us` margin), the pool head's key is earlier than `own` by more than `3 ms`, or the pool went unserved for 24 ms; then the other |
| Seat / home stays free | a held seat or primary fixed-home CPU (`cake_home_owners`) with an empty own queue claims and kicks a free unreserved CPU on its LLC that can run the work, and stays idle (a fixed-home SMT sibling serving a same-`tgid` `nice <= 0` game wake only deflects when a whole unreserved core is free on the LLC); it serves the pool itself if no claim wins or the pool went unserved for 24 ms |
| Forward | one-word hosts, both moves failed (affinity): kick an idle CPU on this LLC that can run the pool head, non-seat and non-home first |
| Steal | other owner queues in steal order, SMT sibling first, gated by thief-cleared `smask` (set only for migratable tasks past solo `put_prev` continuations, split from owner-private per-CPU `qmarked`, guarded by per-CPU `qgen` and a `depth > 0` check so empty and pinned DSQ locks are skipped); another LLC's queue only if its head is a slice behind the frontier |
| Other pools | multi-LLC, draining same-NUMA peer LLC pools before cross-NUMA pools: only a head a slice behind the frontier, or a pool unserved for 24 ms |
| Bounded keep running | both queues empty: re-pick up to 4 times for a pool insert under way; then `prev`, if still runnable and allowed (`cake_keep_beats_own` / `cake_keep_beats_wake`), keeps running with a fresh slice — yielding immediately if a pinned `own` task, a higher-priority waiter, or a non-hog `nice <= 0` (`< 1.5 ms` burst) wake-pool head is waiting, or if `keep_live + 375 us >= waiter_vtime` (`0` margin against lower-priority waiters) |

An idle CPU can see an empty pool while the kernel is still committing an
enqueue. Cake counts the task before submitting the insert so that CPU can
wake to serve it. Each pool packs its pending tokens and unserved credits
into one 64-bit word, and multi-LLC mark retirement checks unserved credits
alongside queue depth so deferred `ops.enqueue` inserts stay visible. The
task owns its count in BPF task storage. A hint in its slice lets ordinary
wakes and runs skip the lookup. When the kernel removes a runnable task
during a property change or suspend, the quiescent callback returns its
count even if the kernel has replaced the slice. Ordinary sleeps return
immediately. Cake creates the storage in `ops.init_task`, at fork and at
attach, where no rq lock is held. Every other callback only looks it up,
because a create under the rq lock can deadlock in the memory charge. A
task whose create failed goes to the kernel's global dispatch queue.

When Cake observes 64 or more tasks in an owner queue or wake pool, it
examines up to eight tasks and asks the kernel to move one that can run
on the destination CPU. The limit applies per queue. The first choice
between the owner queue and its pool reuses the depth already read for
ordering. A steal or retry takes another depth reading. A queue can grow
after Cake reads it, including while entering a shallow queue's bulk move.
The verifier checks the deep search as a separate BPF function. Checking
it in each caller's context exceeded the verifier's instruction budget
on test layouts with 1024 possible CPU IDs.

For a game thread that wakes while real-time work holds its fixed home,
an eligible idle core can start the thread sooner. Moving can also cost
more than waiting out a short interruption because the new core has cold
private caches. Preferring a core that shares L3 limits that cost.

Only a successful queue move proves work was taken; counts and marks are hints.

---

## Hardware discovery

The loader reads CPU IDs, SMT siblings and LLCs at start; nothing from the build
machine is baked in.

```mermaid
flowchart TD
    T["Read topology"] --> B{"Possible CPU-ID span > 1024?"}
    B -->|Yes| F["Refuse to start"]
    B -->|No| N{"Present CPU IDs all < 64?"}
    N -->|No| G["Kernel idle picker, one pool"]
    N -->|Yes| Q{"At most 16 LLCs?"}
    Q -->|Yes| M["One pool per LLC"]
    Q -->|No| U["One shared pool"]
```

| Detail | |
|---|---|
| ID span | counts sparse and offline IDs, not just online CPUs |
| Steal order | same LLC, then LLCs with the same cache size, then the rest; within each, SMT sibling first, then the following IDs, wrapping. Precomputed below ID 128; wider hosts walk a ring |
| Idle word | one-word hosts: cake keeps one claimable idle word per LLC (`cake_own_idle[MAX_LLCS]`, 128 B isolated per LLC so multi-CCD hosts take zero cross-CCD RFOs). A claim atomically clears the bit directly via bounded CAS (exiting on lost bit); `ops.update_idle(true)` and dispatch re-arm set it (paired with `pool[llc].counts` Dekker ordering), and `ops.update_idle(false)` / `ops.dispatch` clear it only if still set. `cake_core_word()` reads the claimable word so concurrent wakers never stack onto an already-claimed core's SMT sibling. Wide hosts keep the kernel's masks and picker |
| Claim tries | max(4, online CPUs in the widest LLC / 4) |
| Neighbour probe depth | clamp(online CPUs in the widest LLC / 5, 2, 6) |
| Preferred LLC | On a one-package, multi-LLC host within the idle word, prefer an LLC when all its cores outrank every core outside it. If ranks overlap on a two-LLC X3D system, use the driver's startup mode and measured unified L3 sizes. Cache mode prefers the larger L3 and frequency mode the smaller one. Ambiguous inputs give no die preference. A fixed home uses an eligible unowned core on the preferred LLC when available. |
| Gaming-tier home budget | Startup precomputes `cake_home_tier_word` (`pref_llc & cap_word`, or one CCD on symmetric multi-CCD hosts), `cpu_tier_word[cpu]` (`0 ns` per-CPU tier mask), `cake_home_cap = max(tier_cores >> 2, 1)` (`25%`), `cake_home_limit = max(tier_cores >> 1, 1)` (`50%`), and `cake_home_sat_lim = 4 * (tier_cpus - ceil(tier_cpus / 8))` (`87.5%` logical saturation over four 64 ms census ticks, irregular-SMT and no-SMT safe via `cake_core_mates`) |
| Cpuidle C2 / C3 split | one-word hosts precompute two 16-state cpuidle bitmasks: `cake_c2_idle_mask` (`exit_latency >= handoff_max`) and `cake_deep_idle_mask` (`exit_latency > max(64,000 ns, 2 x handoff_max)`), ordering claims `C1 < C2 < C3+`, redirecting C3+ fixed/warm homes to shallow same-LLC whole cores, and leaving `cpu_idle` unloaded when no states qualify |
| Core ranking | At startup, classify hybrid big and little cores from kernel core classes (`/sys/devices/cpu_core`, `cpu_atom`, `cpu_lowpower`) or raw architectural `cpu_capacity` (including `< 130%` sub-ratio hybrid split detection), scale comparable capacities by policy and firmware ceilings for tier ranking, and coarsen equal-Fmax CPPC ranks so minor firmware stepping noise does not serialize picks onto one core. An explicit preferred-core opt-out suppresses CPPC hints while retaining hardware core classes. Governor, EPP and frequency floors are reported for inspection. |
| Optional kernel features | detected at start, with fallbacks ([README table](./README.md#kernel-features)) |

### Architecture shapes across consumer and workstation CPUs

| Topology class | Representative CPUs | Active gaming tier (`cake_home_tier_word`) | Normal / heavy homes (`limit` / `cap`) | `heavy_only` trigger (`cake_home_sat_lim`) | Idle & pool layout |
|---|---|---|---:|---:|---|
| Single-CCD SMT | Ryzen 7 7800X3D, 9800X3D (`8C/16T`) | CCD0 (`8C / 16T`) | `4 / 2` cores | `56 / 64` (`>= 14/16` logical busy) | 1 sharded idle word, 1 LLC pool |
| Asymmetric X3D Dual-CCD | Ryzen 9 7950X3D, 9950X3D (`16C/32T`) | Preferred X3D CCD (`8C / 16T`) | `4 / 2` cores | `56 / 64` on X3D CCD | 2 128 B-isolated LLC idle words, 2 LLC pools |
| Symmetric Dual-CCD | Ryzen 9 7950X, 9950X (`16C/32T`) | Single CCD budget (`8C / 16T`) | `4 / 2` cores | `56 / 64` on active CCD | 2 128 B-isolated LLC idle words, 2 LLC pools |
| Hybrid P+E (SMT P-cores) | Core i7-14700K, i9-13900K / 14900K (`8P/16T + 16E`) | P-core mask (`8P / 16T`) | `4 / 2` P-cores | `56 / 64` on P-tier (`E-cores` excluded) | 1 LLC idle word (`cap_word` P-first, rotated E-fallback) |
| Hybrid P+E (No-SMT) | Core Ultra 7 265K, Ultra 9 285K (`8P/8T + 16E`) | P-core mask (`8P / 8T`) | `4 / 2` P-cores | `28 / 32` (`>= 7/8` P-threads busy) | 1 LLC idle word (`cake_core_mates` singleton safe) |
| Mainstream 6C / Handheld 4C | Ryzen 5 7600X, i5-12400F (`6C/12T`); Steam Deck (`4C/8T`) | Full LLC (`6C/12T` or `4C/8T`) | `3 / 1` or `2 / 1` | `40 / 48` or `28 / 32` | 1 sharded idle word, 1 LLC pool |
| Wide / Server (`> 64` IDs) | Threadripper / EPYC / Xeon (`65..1024` IDs) | Kernel idle picker (no fixed-home word) | — | — | Kernel idle masks, shared wake pool, steal ring (`< 128`) |

Restart Cake after changing placement settings. `--print-topology` uses the same
discovery as scheduler startup and prints the selected mask and its source.

---

## Interrupt-aware placement

| Signal | Source |
|---|---|
| IRQ sink | periodic in BPF with **zero per-interrupt tracepoint overhead** (`cake_irq_enter/leave` and `cake_softirq_enter/leave` are not attached), zero userspace polling, and zero `ops.stopping` coupling: pinned one-shot 250 ms `bpf_timer` callbacks (`cake_irq_timers`, `BPF_F_TIMER_CPU_PIN`) sample `kernel_cpustat` (`IRQ + softirq`) via `cake_irq_hot_set`. `> 3.12%` (`1/32`) flags the CPU and its SMT sibling core via lock-free CAS + `xchg`; `<= 1.56%` (`1/64`) clears it, keeping flagged sinks a strict minority (`< 1/2` online physical cores, 4-way SMT safe), and disarms once quiet |
| Tick about to fire | next tick within one wake hop (startup probe p99; off if that exceeds a quarter tick) |
| IRQ-hot (patched kernel) | `--kernel-signals on`: more than 1/8 of recent time in handlers |

Hints only: a noisy CPU is still used when nothing cleaner is free.

---

## CPU time and fairness

Virtual runtime charges CPU time scaled by nice weight. A shared frontier, raised in
`ops.running`, bounds how old a key can be (not a strict global order). `ops.running`
stamps each run's clock, `dsq_vtime`, and reciprocal-weight index into the per-CPU
`cake_run_slot` (before publishing `pid`) so `cake_frontier_candidate` sweeps active
occupants locklessly without calling `scx_bpf_cpu_curr`.

| Key floor | |
|---|---|
| Normal | frontier - 3 ms |
| Starved | lower by 3/4 of (3 ms - mean burst) |
| Forced requeue | lower by 2.25 ms |
| Evicted compute hog | `+1.5 ms` non-compounding horizon (`CAKE_HORIZON_TAG`, stripped on re-enqueue via `cake_horizon_unbias`) |

Slice (ns), with one division (skipped via 32-bit / micro-burst / cap fast paths on ~90% of wakes):

```text
n          = voluntary switches | 1
want       = min(2 * floor(runtime / n), floor(age / (2 * n)))
hog_cap    = cake_hog_cap_ns[min(pool_pending, 7)]   # 750, 600, 500, 450, 400, 375, 375, 375 us
cap        = hog_cap if (want >= 3000000 and nice >= 0 and not home_or_seat) else 1500000
wake_slice = max(slice_floor, min(want, cap))
exec_slice = max(262144, wake_slice)                 # >= 750000 on an active fixed-home wake
```

`slice_floor` is calibrated at startup from the pinned same-CPU switch probe (512 to 4096 ns,
tag-aligned) and governs wake-preemption protection so microsecond sleepers remain responsive
(`~47 us` cap when an interactive wakee preempts a compute hog).
Execution grants apply a decoupled `262.1 us` floor (`CAKE_EXEC_SLICE_FLOOR_NS = 262144`) so
game, audio, and GPU-submission bursts do not suffer mid-burst slice chops, while fixed-home
placements align their grant to the `750 us` fixed-home shield. Startup probes stay within the
loader's permitted CPU affinity; when only one CPU is allowed (or cross-CPU pinning is
unavailable), Cake calibrates `slice_floor` from the same-CPU sample, keeps the fallback
`handoff_max`, and leaves the tick predictor off.

A `nice >= 0` non-home/non-seated task that wants a whole 3 ms slice never blocks inside it: it
is a compute hog, and its grant tapers smoothly from `750 us` on an empty LLC pool down to
`375 us` (`cake_hog_cap_ns[0..7]`) as waiting pool tasks queue up.

Age under 3 ms counts as 3 ms. The returned grant clears its low six bits
(`CAKE_SLICE_TAG_MASK = 0x3f`: bits `0..4` hold the pool tag, bit `5` holds `CAKE_HORIZON_TAG`).
Kernel threads placed directly get a flat 3 ms. A slice is a budget the kernel tick
enforces, not a preemption promise: cake has no `ops.tick`.

A `sched_yield` keeps its slice unless something waits for this CPU: another task on
its run queue, work in its LLC pool, or another LLC's offer. Then the slice drops to 0,
as the kernel does without `ops.yield`.

---

## Lifecycle

```mermaid
flowchart LR
    A[toggles set] --> B[BPF loads] --> C[loader drops capabilities] --> D[running]
    D -->|kernel restart request| E[re-exec with same args] --> B
    D -->|Ctrl+C| F[release scheduler]
    D -->|deep queue with overdue work| F
```

If the eight tasks examined in a deep queue cannot run on the destination
CPU, other CPUs can still serve them. When the head has already waited
2.5 s, Cake checks that the same head still leads a deep queue before
requesting a voluntary exit. The loader reports the queue, CPU and PID.
The kernel returns queued work to native scheduling. The age check uses
the tick period measured at startup. If that measurement is unavailable,
Cake still limits the search to eight candidates. The kernel's 5 s
runnable-task watchdog also applies.

## Starvation fallback (24 ms)

| | |
|---|---|
| Stamp | each pool's served time, refreshed when served (coalesced within 1 ms) or seen empty |
| Past 24 ms (`WAKE_STARVE_WALL_NS`) | dispatch serves that pool first, overrides the seat rule, lets other LLCs take it, and drains a visible pool task even if unserved credits drifted to zero |
| Not | per-task timing, nor a 24 ms service promise |
| Value | eight 3 ms slices; not derived from behaviour or hardware |

## Known limits

| Limit |
|---|
| The wait and service totals are quantized before comparing their ratios. Large products take an exact 128-bit comparison in BPF. |
| A late queue mark or remote offer can delay cross-LLC service |
| Passing the verifier and the tests does not prove performance |
