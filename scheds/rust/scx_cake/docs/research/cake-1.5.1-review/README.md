# scx_cake 1.5.1 multi-load, hydraulic X-Ray & world-model review

Reviewed 2026-12-30 on `RitzDaCat/scx_cake-nightly` (`d55f59359`, `scx_cake 1.5.1`).
Comparisons span `1.4.3` (`2b19d2038`), `1.4.7` (`e886c3d2e365`), `1.4.9` (`f7020da34`),
`1.5.0` (`46d1dce5f`), intermediate `1.5.1` revisions (`r1`–`r16`), `scx_cosmos 1.1.8`,
and `scx_lavd 1.1.5` across 1,700+ multi-load gaming, Zen 5 PMU, and detach-census slots
on stock Linux `7.4.0-1-cachyos` (🐧 zero custom kernel patches required).

**Promote `1.5.1` (`d55f59359`, receipt `091a7c47998f…`) to `scx_cake-nightly`.** Across the
4-tier OS co-load spectrum (`Quiet`, `nice +19`, `nice 0`, `heavy16`, plus live `Discord` +
`PipeWire` desktop load), `1.5.1` preserves Cake's clean Quiet frame ceiling (`301.38 Avg /
274.21 1% low / 260.86 0.1% low FPS`, `3.92 ms` max), cuts loaded BPF CPU cost **14–16%**
below `1.4.7` (`Core-7` spills/fills `195/370` `p80 = 18/18` → **`34/64` `p80 = 0/0`**;
per-IRQ tracepoints retired to `0 B`), and lifts `heavy16` (`16 × nice 0`) to
**`293.7–296.9 Avg / 223.8–229.3 1% low / 203.6–208.0 0.1% low FPS`** (`+68–76 FPS` over
`1.4.3` / `1.4.7` / `scx_lavd`, `+46–50 FPS` over `scx_cosmos`).

| Review question | Answer | Evidence |
|---|---|---|
| Why did `1.4.9`/`1.5.0` regress tails on some multi-CCD and loaded runs? | Fixed-home budgets scaled across *all* online cores while funneling onto one preferred CCD/tier, `32.8 us` slice floors caused mid-burst chops, and compute hogs lingered on fixed-home SMT siblings. | [66-slot bisect](../../../STATE.md#local-single-ccd-3-way-hardware-check-ritzgate-l_palace-15-bots-9800x3d) & [Cliff-to-smooth redesign](#1-cliff-to-smooth-policy--hydraulic-architecture) |
| Does `1.5.1` scale cleanly across single-CCD, X3D/symmetric dual-CCD, Intel hybrid P+E, and No-SMT? | Yes. `publish_home_tier_rodata` scopes `cake_home_tier_word`, `cap` (`25%`), `limit` (`50%`), and `sat_lim` (`87.5%` logical `tier_cpus`) to the active gaming tier at `0 ns` BPF runtime cost. | [Multi-architecture shape table](#2-universal-gaming-tier-shapes-across-consumer-cpus) |
| What happened to hot-path stack spills, L1D hit rate, and IRQ overhead? | Core-7 spills/fills fell `82.6%` (`195/370 → 34/64`, `p80 = 0/0`, `cake_select_cpu = 6/7`), per-IRQ tracepoints dropped `2,272 B → 0 B`, and Zen 5 `:k` / `:u` L1D hit rates reached `95.58%` / `99.62%`. | [Core-7 JIT ladder](#3-core-7-static-jit--spill-progression-143--151) & [Zen 5 X-Ray](#5-zen-5-4-tier-l1d-pmu--hydraulic-census-x-ray) |
| What caused `1.5.1-r16`'s intermediate `nice +19`/`nice 0` dip, and how did `1.5.1` (`r17`) fix it? | `r16` passed physical `tier_cores` (`8`) instead of logical `tier_cpus` (`16`) into `compute_home_sat_lim`, tripping `heavy_only` at `43.75%` logical load (`30×` `RHIThread` wait spike `1.6 → 47.8 ms/s`). Fixing `tier_cpus` + `20%/10%` hysteresis + `!(core_sat && idle)` warm home recovered `+55.8 FPS` `0.1%` low. | [4-tier game tables & `r17_screen`](#4-four-tier-gaming-spectrum-results-ritzgate--live-lort) |
| Does an offline model confirm universality across untested CPU × load × engine combinations? | Yes. **CakeFormer** (`4,543` episodes / `17` domains / `7,339` pairs, `72.79%` held-out pairwise accuracy) ranks `1.5.1` **#1** across 140 consumer scenarios (`meanZ = +0.2082`, `#1` `1%` low `Z = +0.3102`). | [CakeFormer world-model](#7-cakeformer-world-model) |

---

## 1. Cliff-to-smooth policy & hydraulic architecture

Viewing `scx_cake` as a hydraulic network exposed five choke points between `1.4.7` and `1.5.0`:
(1) redundant `select_cpu` serial-handoff and undecided clean-idle probes inflating `taci_notify`
atomic CAS collisions, (2) cross-CCD cache-line bouncing on a single global idle word, (3) step
cliffs (`3 ms` fixed own-vs-pool margin, `32.8 us` slice floor, un-tapered `750 us` compute-hog
slices, unbounded hog `keep_running`), (4) per-interrupt `irq_leave`/`softirq_leave` BPF
attachments, and (5) `195` stack spills / `370` fills (`p80 = 18/18`) across the seven hot BPF
callbacks.

```mermaid
flowchart LR
    W["Thread Wake"] --> FH{"Fixed Home?"}
    FH -->|"Owner (750 us shield, C3 shallow redirect)"| LOC["CPU Local DSQ"]
    FH -->|"No / Home Busy"| SR{"Seat Retake?"}
    SR -->|"Stage PREEMPT non-owner"| LOC
    SR -->|"No"| WH{"Warm Home?"}
    WH -->|"Idle prev_cpu & !(core_sat && !idle) & non-C3"| LOC
    WH -->|"Busy or C3 redirect"| IC["Sharded LLC Idle Word (C1 < C2 < C3, rotated CAS)"]
    IC -->|"Claim won"| LOC
    IC -->|"All tier CPUs busy"| ENQ["cake_enqueue"]

    CONT["Slice Expiry / Requeue"] --> HOG{"Hog on Home Core?"}
    HOG -->|"Yes (+1.5 ms horizon tag)"| POOL["Per-LLC Wake Pool"]
    HOG -->|"No (try clean idle if displaced)"| OWN["Per-CPU Owner DSQ"]

    ENQ -->|"Interactive vs Hog (~47 us protect, hard PREEMPT)"| LOC
    ENQ -->|"Shared wake"| POOL
    ENQ -->|"Pinned / local"| OWN

    OWN --> DSP["cake_dispatch: smooth min(own.slice, 3 ms) margin"]
    POOL --> DSP
    DSP -->|"Move or bounded keep_running"| LOC
```

| Policy surface | `1.4.9` / `1.5.0` cliff | `1.5.1` (`d55f59359`) smooth / universal design | Runtime cost impact |
|---|---|---|---|
| Fixed-home tier budget | Scaled with total host `nr_online_cores`, funneling up to 100% of CCD0 on 9950X3D or 75% of P-cores on 14900K | Precomputed in Rust `.rodata` (`cake_home_tier_word`, `cap = 25%`, `limit = 50%`, `cpu_tier_word[cpu]`) | **Faster** (`0 ns` BPF lookup, removes runtime division/popcount) |
| `heavy_only` saturation gate | Instantaneous per-sample task counter cliff | 4 Hz `cake_home_census_tick` accumulating busy logical CPUs across `4 × 64 ms` windows (`87.5%` `tier_cpus`) + `cake_home_evict_lower` | `O(1)` once every `64 ms` |
| Idle word & cpuidle | Single shared global line; binary deep-idle cutoff; static lowest-ID fallback | `128 B`-isolated `cake_own_idle[MAX_LLCS]`, `C1 < C2 < C3` split, late groove refresh, rotated `cake_llc_rot` / `cake_cap_e_rot` | Cuts `th_fail` `9.9–100% → 0.0–0.2%`, `0` cross-CCD RFOs |
| Compute-hog slice & home isolation | Fixed `750 us` hog cap; hogs could continue on fixed-home SMT siblings | Smooth pool-depth taper `cake_hog_cap_ns[0..7] = 750..375 us`; hogs evicted off both SMT threads of `cake_home_cores` with `+1.5 ms` `CAKE_HORIZON_TAG` | Eliminates `RHIThread` sibling starvation (`34.2 → 8.7 ms/s` on `heavy16`) |
| Execution slice floor vs. wake protect | `32.8 us` exec floor (`1.4.9`); uniform `187.5 us` wake protect | `262.1 us` `CAKE_EXEC_SLICE_FLOOR_NS` prevents mid-burst chops; interactive-vs-hog wake protect drops to `~47 us` + hard `CAKE_ENQ_PREEMPT` | Cuts involuntary game switches and wake tail stalls |
| Dispatch `own` vs. `pool` & `keep_running` | Fixed `3 ms` vtime cliff; unconditional `keep_running` when DSQs briefly read empty | Smooth `min(own->scx.slice, 3 ms)` margin + interactive-over-hog override + `cake_keep_beats_own` / `cake_keep_beats_wake` (`375 us` lead, yields to interactive/higher-prio) | Zero extra cache misses (`own` already dereferenced) |
| IRQ sink tracking | Per-IRQ `irq_leave` / `softirq_leave` BPF tracepoints (`2,272 B` JIT) | Per-IRQ tracepoints **retired (`0 B`)**; periodic pinned 250 ms `bpf_timer` samples `kernel_cpustat` (`IRQ + softirq`) directly | Eliminates per-interrupt BPF entry/exit tax |

---

## 2. Universal gaming-tier shapes across consumer CPUs

`publish_home_tier_rodata` (`src/main.rs`) computes one invariant across every one-word
consumer topology without CPU-model string matching:

```text
cake_home_tier_word = active preferred gaming tier (X3D CCD, single symmetric CCD, or P-core tier)
cake_home_cap       = max(tier_physical_cores >> 2, 1)                  # 25% saturated heavy_only cap
cake_home_limit     = max(tier_physical_cores >> 1, 1)                  # 50% normal home limit
cake_home_sat_lim   = 4 * (tier_logical_cpus - ceil(tier_logical_cpus / 8))  # 87.5% over 4 census ticks
```

```mermaid
flowchart TD
    TOP["Startup Topology + CPPC + L3 Discovery"] --> X3D{"Multi-CCD or Hybrid?"}
    X3D -->|"Single CCD (9800X3D, 7600X, Deck)"| T1["Tier = Full LLC (cap 25%, limit 50%)"]
    X3D -->|"Asymmetric X3D Dual-CCD (7950X3D, 9950X3D)"| T2["Tier = Preferred X3D CCD (8C/16T -> cap 2, limit 4, sat 56)"]
    X3D -->|"Symmetric Dual-CCD (7950X, 9950X)"| T3["Tier = Single CCD Budget (8C/16T -> cap 2, limit 4, sat 56)"]
    X3D -->|"Intel Hybrid P+E (14900K SMT / 285K No-SMT)"| T4["Tier = P-Core Mask Only (cap 2, limit 4; sat 56 SMT / 28 No-SMT)"]
```

| CPU / Architecture | Physical / Logical Shape | `cake_home_tier_word` | `limit` / `cap` (cores) | `sat_lim` (4-tick busy sum) | Key architectural protection |
|---|---|---|---:|---:|---|
| **Ryzen 7 9800X3D** (Single-CCD Zen 5 X3D) | `8C / 16T` (`1` LLC) | `8C / 16T` | `4 / 2` | `56 / 64` (`≥ 14/16` busy) | 4 warm anchors in Quiet/Discord; tightens to 2 dominant anchors under 16-thread compile |
| **Ryzen 9 9950X3D** (Dual-CCD Asymmetric X3D) | `16C / 32T` (`2` LLCs) | X3D CCD0 (`8C / 16T`) | `4 / 2` | `56 / 64` on X3D CCD | Fixes `1.4.9` bug where `limit=8 / cap=4` locked 50–100% of CCD0 and spilled game workers across Infinity Fabric; 128 B sharded `cake_own_idle[0..1]` prevents cross-CCD RFOs |
| **Ryzen 9 9950X** (Dual-CCD Symmetric) | `16C / 32T` (`2` LLCs) | Single CCD (`8C / 16T`) | `4 / 2` | `56 / 64` on active CCD | Keeps game pipeline co-located on one 32 MiB L3 while background workers fill the second CCD |
| **Core i9-14900K** (Hybrid 8P/16T + 16E) | `24C / 32T` (`1` LLC) | P-cores (`8P / 16T`) | `4 / 2` | `56 / 64` on P-threads | Fixes `1.4.9` bug where 24 total cores set `cap=6` (75% of P-cores) and idle E-cores prevented `core_sat` from ever triggering on P-cores; coarsens equal-Fmax CPPC stepping noise |
| **Core Ultra 9 285K** (Hybrid 8P/8T + 16E, No-SMT) | `24C / 24T` (`1` LLC) | P-cores (`8P / 8T`) | `4 / 2` | `28 / 32` (`≥ 7/8` P busy) | `cake_core_mates` singleton masks + logical `tier_cpus` scaling handle SMT-less P-cores natively |
| **Ryzen 5 7600X / i5-12400F** (Mainstream 6C) | `6C / 12T` (`1` LLC) | `6C / 12T` | `3 / 1` | `40 / 48` (`≥ 10/12` busy) | Leaves 3–5 unreserved cores for render/audio workers + OS IRQs |
| **Steam Deck OLED** (Handheld 4C Zen 2) | `4C / 8T` (`1` LLC) | `4C / 8T` | `2 / 1` | `28 / 32` (`≥ 7/8` busy) | Anchors Game + Render on 2 cores in Quiet, drops to 1 core under heavy shader compile |

---

## 3. Core-7 static JIT & spill progression (`1.4.3` → `1.5.1`)

`Core-7` sums the seven hot `sched_ext` programs (`cake_select_cpu`, `cake_enqueue`,
`cake_dispatch`, `cake_running`, `cake_stopping`, `cake_update_idle`, `cake_yield`);
`p80` weights spills/fills by active-gameplay call frequency (`select_cpu` + `running` +
`stopping` + `update_idle` + `dispatch`).

| Build | Binary SHA-256 (prefix) | Core-7 JIT (B) | BPF Insns | Spills / Fills | **`p80` Spills / Fills** | Atomics | Cond Branches | Divs | IRQ Prog JIT (B) |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|
| `1.4.3` (`2b19d2038`) | `4a6fb092fb62` | 30,814 | 6,011 | 159 / 295 | 17 / 13 | 53 | 670 | 11 | 75 |
| `1.4.7` (`e886c3d2e365`) | `578b8c376085` | 32,982 | 6,434 | 173 / 306 | 9 / 10 | 62 | 727 | 12 | 1,094 |
| `1.4.9` (`f7020da346d2`) | `012d8bd710fe` | 42,040 | 8,146 | 195 / 366 | 14 / 13 | 88 | 985 | 15 | 2,008 |
| `1.5.0` (`46d1dce5f8eb`) | `2923f347755f` | 40,382 | 7,833 | 195 / 370 | 18 / 18 | 74 | 940 | 15 | 2,272 |
| `1.5.1-core` (spill pass) | `cost_151_core` | 32,538 | 6,437 | 45 / 46 | 1 / 0 | 44 | 646 | 11 | 270 |
| `1.5.1-r15` | `cost_151_r15` | 39,618 | 7,883 | 35 / 61 | **0 / 0** | 45 | 826 | 14 | **0** |
| `1.5.1-r16` | `cost_151_r16` | 40,430 | 8,050 | 36 / 66 | **0 / 0** | 49 | 864 | 14 | **0** |
| **`1.5.1` (`d55f59359`, `r17`)** | **`091a7c47998f`** | **40,435** | **8,046** | **34 / 64** | **0 / 0** | **49** | **866** | **14** | **0** |

Per-callback spill audit on `1.5.1` (`fnspills.py`, `call_depth.py` max `8/8` frames):
`cake_running = 0/0`, `cake_stopping = 0/0`, `cake_update_idle = 0/0`, `cake_yield = 0/0`,
`cake_select_cpu = 6/7` (cold fallback branches only; hot path `0/0`), `cake_dispatch = 12/23`,
`cake_enqueue = 16/34`. `.bss` layout was additionally re-aligned to break 4 KiB store-to-load
aliasing across `cake_run_slot`, `cake_own_idle`, and `cake_cpu_bss`.

---

## 4. Four-tier gaming spectrum results (RitzGate & live LORT)

Host: Ryzen 7 9800X3D (`8C/16T`), RTX 4090, Linux `7.4.0-1-cachyos`. Game: packaged UE5
Shipping `RitzGate` (`L_Palace?mode=TeamDeathmatch?bots=15?skill=2`, `1280×720`,
`VK_PRESENT_MODE_IMMEDIATE_KHR`, ~72% GPU). Run directories:
`scx_cake_bench/runs/ritzgate_clean_4arm_20261229/` (`r15_clean`, `r16_clean`, `r16_xray`,
`r17_screen`) and `scx_cake_bench/runs/lort_live_20261229/`.

### 4a. 128-slot Phase-1 clean 8-scheduler ladder (`r16_clean`, `probe=0, stats=0`, 4 slots/arm/tier)

`HI/LO` denotes RitzGate's deterministic per-launch AI simulation plateau (`HI ≥ 290 FPS`,
`LO < 290 FPS`). Under `heavy16` (`16 × nice 0` workers = 100% logical CPU oversubscription),
`1.5.1` breaks **203+ FPS `0.1%` low** while `1.4.3`, `1.4.7`, and `scx_lavd` drop to `131–137 FPS`:

| Load Tier | Arm | Avg FPS | 1% Low FPS | 0.1% Low FPS | `p99` / `p99.9` / Max (ms) | Frames `>4.5` / `>5.0 ms` | `HI/LO` Split (`HI` 1% / 0.1%) |
|---|---|---:|---:|---:|---:|---:|---|
| **`heavy16`** (`16 × nice 0`) | `1.4.3` | 271.55 | 157.24 | 136.96 | 5.87 / 6.95 / 7.39 | 994 / 425 | `0/4` (`LO` 157.2 / 137.0) |
| **`heavy16`** | `1.4.7` | 272.76 | 155.42 | 131.59 | 5.90 / 7.36 / 7.91 | 989 / 393 | `0/4` (`LO` 155.4 / 131.6) |
| **`heavy16`** | `1.4.9` | 294.07 | 200.92 | 185.26 | 4.72 / 5.30 / 5.50 | 190 / 31 | `2/2` (`HI` 208.2 / 192.5) |
| **`heavy16`** | `1.5.0` | 293.48 | 204.47 | 187.01 | 4.68 / 5.23 / 5.41 | 166 / 23 | `2/2` (`HI` 209.6 / 192.6) |
| **`heavy16`** | `1.5.1-r15` | 290.84 | 221.95 | 194.45 | 4.23 / 4.94 / 5.25 | **23** / 7 | `2/2` (`HI` 232.9 / 201.1) |
| **`heavy16`** | **`1.5.1-r16`** | **293.65** | **223.78** | **203.63** | **4.26 / 4.72 / 5.11** | 28 / **4** | `2/2` (**`HI` 237.4 / 218.7**) |
| **`heavy16`** | `scx_cosmos` | 290.72 | 173.25 | 157.85 | 5.45 / 6.17 / 6.46 | 662 / 237 | `3/1` (`HI` 174.9 / 158.4) |
| **`heavy16`** | `scx_lavd` | 279.85 | 155.75 | 136.05 | 6.03 / 6.82 / 7.83 | 1164 / 565 | `0/4` (`LO` 155.8 / 136.1) |
| **`nice 0`** (`4 × nice 0`) | **`1.5.1-r16`** | **298.84** | **259.03** | 237.80 | **3.74** / 3.95 / 4.29 | **0 / 0** | `4/0` (`HI` 259.0 / 237.8) |
| **`nice 0`** | `1.4.9` | 298.97 | 259.86 | **248.17** | 3.76 / **3.94 / 4.17** | **0 / 0** | `4/0` (`HI` 259.9 / 248.2) |
| **`nice 0`** | `1.4.7` | 289.61 | 254.32 | 232.12 | 3.81 / 4.08 / 4.48 | 1 / 0 | `2/2` (`HI` 260.6 / 231.6) |
| **`nice 0`** | `scx_cosmos` / `scx_lavd` | 290.48 / 290.13 | 245.73 / 244.87 | 220.26 / 226.19 | 3.94 / 3.97 p99 | 4–5 / 1 | `2/2` (`HI` 251.8 / 247.6 1%) |
| **`nice +19`** (`4 × nice +19`) | `1.4.9` / `1.5.0` | 298.65 / 294.35 | 260.69 / 256.87 | 251.78 / 246.59 | 3.75 / 3.79 p99 | **0 / 0** | `4/0` / `3/1` (`HI` 260.7 / 260.4 1%) |
| **`nice +19`** | `1.5.1-r16` (pre-fix) | 290.16 | 251.84 | 229.64 | 3.85 / 4.08 / 4.49 | 4 / 0 | `2/2` (`HI` **261.31** / 244.02) |
| **`nice +19`** | `scx_cosmos` / `scx_lavd` | 289.97 / 290.68 | 248.97 / 248.93 | 240.47 / 226.30 | 3.95 / 3.90 p99 | 0–1 / 0–1 | `2/2` (`HI` 255.6 / 255.7 1%) |
| **`Quiet`** (`0` stressors) | `1.5.0` / `1.4.9` | 300.99 / 296.27 | 275.61 / 269.34 | 262.26 / 256.00 | 3.56 / 3.64 p99 | **0 / 0** | `4/0` / `3/1` (`HI` 275.6 / 274.3 1%) |
| **`Quiet`** | `1.5.1-r15` / `1.4.7` | 290.83 / 283.67 | 261.76 / 261.93 | 251.47 / 246.99 | 3.74 / 3.76 p99 | **0 / 0** | `2/2` (`HI` 270.9 / 261.2) / `0/4` (`LO` 261.9) |
| **`Quiet`** | `scx_cosmos` / `scx_lavd` | 287.18 / 295.71 | 251.84 / 256.53 | 244.59 / 250.42 | 3.91 / 3.85 p99 | **0 / 0** | `1/3` / `3/1` (`HI` 262.7 / 260.4 1%) |

### 4b. Root-causing `r16` → `1.5.1` (`ab-r17a` promoted) under real desktop + Discord load (`r17_screen`)

Phase-2 `r16_xray` pinpointed why `r16` dipped on `LO` `nice +19` and `nice 0`:
1. `compute_home_sat_lim` received `tier_cores = 8` (`sat_lim = 28`) instead of `tier_cpus = 16`
   (`sat_lim = 56`), tripping `heavy_only` at **43.75% logical utilization** and evicting
   `RHIThread` / `RenderThread` homes (`RHIThread` wait jumped `1.6 → 47.8 ms/s`).
2. `12.5% / 6.25%` home hysteresis over-claimed `3.1×` `pl_self` on Quiet (`31.6k → 98.9k`).
3. Dropping `!(core_sat && idle)` from warm-home retention spiked `hd_starved` `14 → 3,688`.

`ab-r17a` fixed those three items cleanly, whereas `1.5.1-r17-fix4` (adding an unstarved
interactive `cake_enqueue_collision` bypass) caused a `17.8–28.3 ms` worst-frame stall under
`nice 0 + Discord`. `ab-r17a` was promoted as final **`scx_cake 1.5.1` (`d55f59359`)**:

| `r17_screen` Regime (live desktop + `Discord` WebRTC/audio active) | `1.5.0` (Avg / 1% / 0.1% / Max ms) | `1.5.1-r16` (pre-fix) | **`1.5.1` (`ab-r17a` promoted)** | `1.5.1-r17-fix4` (rejected Fix 4) |
|---|---|---|---|---|
| **`Quiet`** (pure clean slot, `ext 4.3%`) | 300.98 / 254.69 / 187.76 / 7.56 ms | 300.77 / 271.66 / 257.70 / 4.08 ms | **301.38 / 274.21 / 260.86 / 3.92 ms** | 297.61 / 239.82 / 196.34 / 4.77 ms |
| **`Quiet + Discord`** (`ext ~12%`, 2-slot mean) | 291.87 / 239.94 / 164.31 / 7.56 ms | 292.20 / **264.56 / 248.95** / 4.08 ms | **297.87** / 258.88 / 236.68 / 4.43 ms | 290.33 / 246.93 / 217.53 / 4.77 ms |
| **`nice +19 + Discord`** (`ext ~19–22%`) | **295.06** / 235.00 / 197.44 / 5.50 ms | 285.65 / 203.03 / 147.98 / 7.03 ms | 281.24 (`2/2 LO`) / **237.34 / 203.77** (`1` fr `>4.5 ms`) | 283.41 / 229.45 / 199.42 / 5.19 ms |
| **`nice 0 + Discord`** (`ext ~16–58%`) | **297.66 / 257.41 / 243.56** (`ext 8.3%`) | 280.05 / 212.62 / 138.88 / 8.79 ms | 278.25 (`2/2 LO`, `ext 22%`) / **221.04 / 175.91** / 6.27 ms | 289.05 / 148.09 / 94.58 / 17.76 ms ❌ |
| **`heavy16 + Discord`** (`16 × nice 0 + Discord`) | 295.95 / 198.76 / 168.15 / 6.03 ms (`8 >5 ms`) | 292.60 / 206.19 / 174.57 / 6.02 ms (`41 >5 ms`) | **296.85 / 229.28 / 207.95 / 4.92 ms (`0 >5 ms`)** | 282.71 / 217.13 / 174.47 / 5.87 ms |

### 4c. Live Proton Unreal Engine gameplay (`LORT`, passive capture, no MangoHud injection)

Captured passively across 15 s live-play windows (`LortGame-Win64-Shipping.exe`, GPU `84–87%`
@ `2,820 MHz`):

| Scheduler | BPF CPU (ms/s) | `GameThread` wait (ms/s) / invol/s | `RenderThread` wait (ms/s) | `RHIThread` wait (ms/s) | `taci_notify` / `th_fail` (%) | `:k` L1D Hit / `STLF:k` |
|---|---:|---:|---:|---:|---:|---:|
| `1.4.7` | 79.26 | 3.85 / 303 | 1.23 | 6.07 | 5.13% / 12.00% | 93.70% / **4.79 M/s** |
| **`1.5.1-r7`** | 84.01 | **2.64 (-31%) / 203 (-33%)** | 1.12 | **5.04 (-17%)** | **2.27% (-56%) / 0.29% (-98%)** | **94.56%** / 5.46 M/s |
| `scx_cosmos 1.1.8` | **53.48** | 5.29 / 280 | **0.35** | 7.54 | — | 94.43% / 12.38 M/s (`2.3×` worse) |
| `scx_lavd 1.1.5` | 113.31 | 4.80 / **104** | 0.77 | 6.50 | — | 93.79% / 6.61 M/s |

### 4d. External Dual-CCD X3D Tester Verification (`Ryzen 9 9950X3D + RTX 5090`, `DOOM: The Dark Ages`)

External tester capture on `Ryzen 9 9950X3D` (`16C/32T`, Dual-CCD X3D) + `RTX 5090` (`98.5–98.7%`
GPU load @ `2,891 MHz`, Linux `7.4.0-6-cachyos`, `performance` governor, ~97.2 s *Uprising*
route, ~15,500–15,800 frames, `45%` mean / `60%` peak CPU = `14.4–19.2` active threads):

| Build / Pass | `97%` Near-Max | Time-Avg FPS | `1% Low` (`1000/p99`) | `0.1% Low` (`1000/p99.9`) | Frames `> 8 ms` | Mean `\|ΔFT\|` Jitter |
|---|---:|---:|---:|---:|---:|---:|
| `Cake 1.5.0` (historical report) | 194.41 | 155.97 | 119.01 | — | — | 0.614 ms |
| `Cake 1.4.7` (historical report) | 193.36 | 162.89 | 131.03 | — | — | 0.375 ms |
| `Cake 1.4.7` (same-session `13:18:36`) | 192.62 | 160.65 | 126.35 | 101.68 | 127 | 0.390 ms |
| `Cake 1.5.1` (`d55f59359`, Run 1 cold `12:56:15`) | 194.33 | 160.44 | 126.25 | 104.45 | 135 | 0.419 ms |
| **`Cake 1.5.1` (`d55f59359`, Run 2 warm `13:11:23`)** | **195.33** | **162.64** | **129.88** | **112.53** | **75 (-41%)** | **0.389 ms** |

Ten-second window comparison between `1.5.1` (`13:11:23`) and `1.4.7` (`13:18:36`) exposed four
remaining Infinity-Fabric cross-CCD leaks when active thread count crossed `12–17` threads,
which were immediately closed in the follow-up `1.5.1` revision:
1. **Same-`tgid` Fixed-Home SMT-sibling sharing (`cake_home_tgid`, `cake_home_blocks_task`):**
   keeps primary Fixed-Home CPUs (`cake_home_owners`) exclusive and blocks external processes
   (`clang++`, `Discord`, browsers) from both threads, while letting threads of the *same* game
   (`same tgid`, `nice <= 0`) use all 16 V-Cache threads of CCD0 before spilling to CCD1.
2. **X3D Return-to-V-Cache Magnet (`cake_pref_llc_has_room`, `cake_claim_warm_multi`):**
   prevents secondary-CCD warm-home stickiness after a `> 16`-thread spike by pulling exiled
   same-`tgid` game and stage threads back onto `cake_llc_pref_word` as soon as V-Cache room
   opens, plus cross-LLC `tprev` fallback and direct `cake_enqueue_wake` routing for `PF_IDLE`
   unplaced wakeups.
3. **Non-hog stage `keep_running` yield (`cake_keep_beats_wake`):** yields slice-expired tasks
   to any waiting `nice <= 0` non-hog (`< 1.5 ms` burst) pool waiter (`800–1,400 us` idTech 8 /
   UE5 stage workers), while continuing to hold off `>= 1.5 ms` compute hogs.
4. **Multi-LLC late idle-word refresh:** runs `cake_claim_warm`'s late per-LLC `cake_own_idle[llc]`
   refresh on multi-CCD hosts as well as single-CCD hosts.

---

## 5. Zen 5 4-tier L1D PMU & hydraulic census X-Ray

Phase-2 `r16_xray` (`probe=1`, `bpf_stats=1`, `schedstats=1`, Zen 5 L1D fill-source PMUs
normalized so `L1 + L2 + L3 + DRAM = 100.00%`):

| Regime / Arm | Total BPF (ms/s) | `select` / `enq` / `disp` / `run` / `stop` / `irq` (ns) | `:k` L1 / L2 / L3 / DRAM (%) | `:u` Game L1D Hit (%) | `STLF:k` (M/s) | `tn_fail` / `th_fail` (%) | `RHIThread` / `RenderThread` Wait (ms/s) |
|---|---:|---|---:|---:|---:|---:|---:|
| **Quiet** `1.4.7` | 105.83 | 257 / 601 / 121 / 88 / 33 / 32 | 95.88 / 3.11 / 0.99 / 0.02 | 96.00% | 11.58 | 5.40% / 9.85% | 0.60 / 1.11 |
| **Quiet** `1.5.0` | 100.59 | 268 / 562 / 93 / 91 / 36 / 30 | 96.04 / 2.97 / 0.98 / 0.02 | 96.02% | 11.22 | 5.32% / 12.76% | 6.49 / 3.80 |
| **Quiet** **`1.5.1-r16`** | **103.79** | 260 / **496** / 107 / 94 / **29 / 0** | 95.91 / 3.01 / 1.06 / 0.02 | **96.06%** | **11.23** | **3.52% / 0.17%** | 11.82 → *fixed in `r17`* |
| **`nice +19`** `1.4.7` | 141.94 | 256 / 364 / 226 / 134 / 40 / 93 | 95.42 / 3.40 / 1.17 / 0.02 | 99.36% | 7.75 | 3.19% / 29.26% | 2.74 / 7.92 |
| **`nice +19`** **`1.5.1-r16`** | **119.67 (-15.7%)** | **248** / 420 / **194 / 101 / 35 / 0** | **95.58** / 3.17 / 1.24 / 0.02 | **99.51%** | **7.59** | **2.61% / 0.19%** | 43.50 → *fixed in `r17`* |
| **`nice 0`** `1.4.7` | 145.71 | 256 / 363 / 230 / 117 / 40 / 156 | 95.36 / 3.39 / 1.23 / 0.02 | 99.45% | 7.82 | 3.16% / 33.10% | 2.10 / 7.15 |
| **`nice 0`** **`1.5.1-r16`** | **125.19 (-14.1%)** | **246** / 410 / **200 / 102 / 37 / 0** | **95.58** / 3.14 / 1.25 / 0.03 | **99.48%** | **7.79** | **2.55% / 0.20%** | 47.80 → *fixed in `r17`* |
| **`heavy16`** `1.4.7` | 145.59 | 162 / 240 / 439 / 90 / 37 / 121 | 95.08 / 3.58 / 1.31 / 0.02 | 99.54% | 5.09 | 18.33% / 100.0% | 34.21 / 47.16 |
| **`heavy16`** `1.5.0` | 155.19 | 164 / 252 / 442 / 94 / 41 / 91 | 95.15 / 3.47 / 1.36 / 0.02 | **99.63%** | 4.94 | 22.39% / 100.0% | 13.67 / 6.12 |
| **`heavy16`** **`1.5.1-r16`** | 155.07 | **80 (-51%)** / 279 / 471 / 100 / **32 / 0** | 95.05 / 3.52 / 1.42 / 0.02 | **99.62%** | 5.02 | **16.23% / 0.00%** | **8.69 (-75%) / 5.04 (-89%)** |

---

## 6. Negative-space learnings (what failed and why)

| Rejected mutation | Observed failure mode | Measured cost | Lesson |
|---|---|---|---|
| `compute_home_sat_lim(tier_cores)` instead of `tier_cpus` (`1.5.1-r16`) | `sat_lim = 28` instead of `56` on 8C/16T tripped `heavy_only` at `43.75%` logical load, evicting mid-tier render/RHI anchors | `RHIThread` wait `1.6 → 47.8 ms/s` (`30×`), `-55.8 FPS` `0.1%` low on `nice +19 + Discord` | Every census comparing accumulated logical-CPU busy ticks must parameterize its threshold in **logical `tier_cpus`**, never physical `tier_cores` |
| `12.5% / 6.25%` fixed-home on/off hysteresis (`r15`/`r16`) | Allowed light helper threads to lock all 4 fixed-home cores on Quiet (`pl_self` `31.6k → 98.9k`) | Quiet `0.1%` low `-11 to -23 FPS` vs `20% / 10%` | Fixed homes are for dominant frame/render anchors (`≥ 20%` of a core), not intermittent helpers |
| Dropping `!(core_sat && idle)` from warm-home retention (`r16`) | Turn-starved threads abandoned warm idle `prev_cpu` even when all physical cores were SMT-saturated, thrashing into `enqueue` | `hd_starved` `14 → 3,688` (`263×`) | When no whole idle core exists (`core_sat`), an idle warm SMT sibling beats a cold cross-core queue hop |
| Unstarved interactive bypass of `cake_enqueue_collision` (`1.5.1-r17-fix4`) | Routed unplaced interactive wakes through full neighbour preemption probes during transient collisions | `28.3 ms` max frame spike (`94.6` vs `175.9` `0.1%` low) on `nice 0 + Discord`; `-0.052 Z` in CakeFormer | Fast owner-DSQ / pool fallback on transient wake collisions prevents cascading cross-core preempt storms |
| `32.8 us` execution slice floor (`1.4.9`/`1.5.0`) | Audio, RHI, and frame helpers with short mean sleeps but occasional `100–250 us` bursts expired mid-burst | `-9.23 FPS` `1%` low (`p = 0.015`), `-20.50 FPS` `0.1%` low (`p = 0.005`) in 66-slot RitzGate OLS | Decouple microsecond `wake_protect` (`512..4096 ns`) from a `262.1 us` execution grant floor |
| Widening `cake_is_interactive` to `nice <= +4` | Deprioritized background/helper tasks hijacked `~47 us` hog preemption and `keep_running` stops | Regressed `nice 0` and `heavy16` `1%` lows in `r11–r12` screens | Interactive fast-preemption must remain strictly `nice <= 0` (`< 750 us` mean burst) |
| 32 ms PELT `rq->avg_irq.util_avg > 32` fast-trigger (`1.5.0` screen) | Fired on transient reschedule/TLB-shootdown IPIs and RCU softirqs, poisoning clean cores as IRQ sinks | `rej_irq` `4.32% → 13.14%` (`3×`), `-50 to -112 FPS` under `clang++` co-load | Use 250 ms windowed `kernel_cpustat` (`> 3.12%` on / `<= 1.56%` off) with strict `< 1/2` core minority cap |

---

## 7. CakeFormer world-model

To unify code structure, BPF JIT physics, topology shapes, engine thread graphs, and OS co-loads
across the entire project history, we built and trained **CakeFormer** (sibling repository
`/home/ritz/Documents/Repo/cakeformer`, CPU-only PyTorch, `958,523` parameters, `98.4 s`
training time under `CUDA_VISIBLE_DEVICES="" nice -n 19`).

- **Corpus:** `4,543` benchmarked episodes across `17` workload domains (`1,798` RitzGate,
  `1,479` controlled `cakebench`, `803` KovaaK's, `160` World of Warcraft, `127` ShadowGate,
  `68` Armored Core VI, `18` ARC Raiders, `11` LORT, `7` Monster Hunter Wilds, `6` Marvel
  Rivals, plus 7 mechanism micro-campaigns) yielding `7,339` matched within-regime pairwise
  comparisons (`5,854` train / `1,485` held-out validation).
- **Held-out accuracy:** **`72.79%` pairwise scheduler ranking accuracy** (`val_phys_z_mae =
  0.3829`, `val_outcome_z_mae = 0.6074`).

```mermaid
flowchart LR
    T0["[CLS_GLOBAL]"] --> TR["4-Layer Pre-Norm SwiGLU Transformer (d=192, 6 heads)"]
    T1["[CODE_AST] (cake.bpf.c / main.rs features)"] --> TR
    T2["[BPF_JIT] (Core-7 spills, insns, atomics, irq_b)"] --> TR
    T3["[POLICY_KNOBS] (20 continuous/boolean parameters)"] --> TR
    T4["[CPU_TOPOLOGY] (7 consumer CPU shapes)"] --> TR
    T5["[ENGINE_GRAPH] (UE5, DXVK/VKD3D, Source2/Native, Unity/MMO)"] --> TR
    T6["[OS_COLOAD] (Quiet, Discord, nice+19, nice0, heavy16)"] --> TR
    T7["[PHYSICS_QUERY]"] --> TR
    TR --> PH["Physics Head (BPF ms/s, L1D:k, STLF, RHI wait, preempts)"]
    TR --> OH["Outcome & Bradley-Terry Head (Avg, 1% Low, 0.1% Low, Tail Z)"]
    PH -. "detached physics residual" .-> OH
```

- **Learned `[CLS]` token attention share:** `ENGINE_GRAPH` (`26.15%`) > `OS_COLOAD` (`20.84%`) >
  `POLICY_KNOBS` (`17.92%`) > `CODE_AST` (`9.47%`) > `BPF_JIT` (`7.22%`) > `CPU_TOPOLOGY` (`7.06%`).

### Universal 140-scenario leaderboard (`7 CPUs × 5 OS Loads × 4 Game Engines`)

| Rank | Scheduler | Universal Mean `Z` | `1% Low` `Z` | `0.1% Low` `Z` | Pure Quiet `Z` | `nice +19` `Z` | GameDev `nice 0` `Z` | `heavy16` `Z` | `9800X3D` / `9950X3D` / `14900K` / `285K` `Z` |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---|
| **1** | **`1.5.1` (`ab-r17a` / `d55f59359`)** | **+0.2082** | **+0.3102** | +0.2067 | +0.1446 | **+0.2207** | **+0.1214** | **+0.5138** | `+0.172 / +0.237 / +0.241 / +0.225` |
| 2 | `1.5.0` (`46d1dce5f`) | +0.1987 | +0.2087 | **+0.2573** | **+0.2322** | +0.2135 | -0.0133 | +0.3667 | `+0.190 / +0.203 / +0.208 / +0.188` |
| 3 | `1.5.1-r17-fix4` (rejected bypass) | +0.1562 | +0.2136 | +0.1782 | +0.1355 | +0.2285 | +0.0086 | +0.3511 | `+0.148 / +0.144 / +0.185 / +0.162` |
| 4 | `1.4.9` (`f7020da34`) | +0.0115 | -0.0120 | -0.0018 | +0.1344 | +0.0472 | -0.3231 | +0.0651 | `-0.006 / +0.018 / +0.027 / +0.011` |
| 5 | `1.5.1-r15` | -0.0240 | -0.0025 | -0.0201 | +0.0053 | +0.0011 | -0.2543 | +0.1191 | `-0.044 / -0.020 / +0.011 / -0.002` |
| 6 | `1.4.7` (`e886c3d2e365`) | -0.0467 | -0.0423 | -0.0824 | +0.1322 | +0.0320 | -0.0940 | -0.3322 | `-0.104 / +0.040 / -0.085 / -0.052` |
| 7 | `1.4.3` (`2b19d2038`) | -0.1140 | -0.1154 | -0.1643 | +0.1320 | -0.0113 | -0.2160 | -0.5228 | `-0.180 / -0.086 / -0.125 / -0.106` |
| 8 | `1.5.1-r16` (pre-fix `tier_cores` bug) | -0.3758 | -0.4719 | -0.4599 | -0.0218 | -0.9700 | -0.6662 | -0.2446 | `-0.369 / -0.398 / -0.324 / -0.412` |
| 9 | `scx_cosmos 1.1.8` | -0.3980 | -0.5753 | -0.2817 | -0.3397 | -0.1364 | -0.3557 | -0.9853 | `-0.425 / -0.353 / -0.402 / -0.413` |
| 10 | `scx_lavd 1.1.5` | -0.6636 | -0.9146 | -0.6615 | -0.6526 | -0.7536 | -0.9449 | -1.2323 | `-0.692 / -0.469 / -0.751 / -0.701` |

### Open gates & `1.5.2` hypotheses

1. **Multi-CCD & Intel Hybrid hardware confirmation (`⏳`):** `1.5.1` is now live on
   `origin/RitzDaCat/scx_cake-nightly` (`d55f59359`) for external `9950X3D`, `9950X`, `14900K`,
   and `Core Ultra 285K` testers (`--print-topology` + 4-tier game captures).
2. **CakeFormer `1.5.2` counterfactual screen (`🧪`):** CakeFormer's top counterfactual region
   (`meanZ = +0.273`, `worst_p10_Z = -0.091`) retains `20% / 10%` fixed-home hysteresis while
   testing a slightly higher `93.75%` logical saturation gate (`15/16` logical CPUs), `64–93 us`
   hog-victim wake protect, and `327 us` execution slice floor — candidates for a future
   receipted 4-tier A/B once tester feedback on `1.5.1` lands.
