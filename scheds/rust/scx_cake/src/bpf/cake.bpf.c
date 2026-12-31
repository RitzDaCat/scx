/* SPDX-License-Identifier: GPL-2.0 */
/*
 * scx_cake: claimed idle placement, per-CPU continuation queues, per-LLC
 * wake pools and weighted virtual time.
 *
 * This software may be used and distributed according to the terms of the GNU
 * General Public License version 2.
 */
#define __SCX_CID_BPF_H
#define __bpf_fastcall
#include <scx/common.bpf.h>
#include "intf.h"

#define cake_bstr_preamble(fmt, args...)					\
	static char ___fmt[] = fmt;						\
	static unsigned long long ___param[___bpf_narg(args) ?: 1];		\
	_Pragma("GCC diagnostic push")						\
	_Pragma("GCC diagnostic ignored \"-Wint-conversion\"")			\
	___bpf_fill(___param, args);						\
	_Pragma("GCC diagnostic pop")

#define cake_bpf_exit(code, fmt, args...)					\
({										\
	cake_bstr_preamble(fmt, args)						\
	scx_bpf_exit_bstr(code, ___fmt, ___param, sizeof(___param));		\
	___scx_bpf_bstr_format_checker(fmt, ##args);				\
})

#define cake_bpf_error(fmt, args...)						\
({										\
	cake_bstr_preamble(							\
		__FILE__ ":" SCX_TOSTRING(__LINE__) ": " fmt, ##args)		\
	scx_bpf_error_bstr(___fmt, ___param, sizeof(___param));			\
	___scx_bpf_bstr_format_checker(						\
		__FILE__ ":" SCX_TOSTRING(__LINE__) ": " fmt, ##args);		\
})

extern u64 bpf_ctz64(u64 x) __weak __ksym;
extern u64 bpf_popcnt64(u64 x) __weak __ksym;

enum {
	CAKE_NEIGHBOUR_PROBE_DEPTH = 3,
	CAKE_NEIGHBOUR_PROBE_MAX   = 6,
};

/* Explicit initializers keep hot rodata scalars with cake_weight_tbl on the first 4 KiB page. */
const volatile bool cake_native_ctz = false;
const volatile bool cake_native_popcnt = false;
const volatile bool cake_single_llc = true;	/* single wake pool; lets verifier DCE multi-LLC */
const volatile u8 cake_tog_probe = 0;		/* placement census and hold diagnostics */
const volatile u8 cake_one_word = 1;		/* every present CPU ID is below 64 */
const volatile u8 steal_order_live = 0;		/* precomputed steal rows populated */
const volatile u8 cake_cap_tiers = 0;		/* > 0 on hybrid big/little hosts */
const volatile u8 cake_cpuperf_active = 0;	/* 1 only under schedutil + cpuperf kfunc */
const volatile u32 cake_probe_depth = CAKE_NEIGHBOUR_PROBE_DEPTH;
const volatile u32 cake_smt_shift = CPU_WORD_BITS; /* uniform SMT offset; 64 walks map */
const volatile u32 nr_cpu_span = 0;		/* possible CPU ID span scanned */
const volatile u32 nr_cpu_online3 = 0;		/* 3x online CPUs across the host */
const volatile u32 nr_online_cores = 0;		/* physical cores with an online CPU */
const volatile u32 cake_home_cap = 1;		/* Tier-1 fixed-home cap (25% of gaming tier) */
const volatile u32 cake_home_limit = 1;		/* heavy saturation cutoff (50% of gaming tier) */
const volatile u32 cake_home_sat_lim = 1;	/* logical saturation threshold for heavy_only */
const volatile u32 cake_claim_tries = CLAIM_TRIES_MIN;
const volatile u32 nr_steal_cpus = 0;		/* populated entries per steal row */
const volatile u32 nr_llcs = 1;
const volatile u32 cake_deep_idle_mask = 0;	/* cpuidle states past cake_deep_idle_ns (C3+) */
const volatile u32 cake_c2_idle_mask = 0;	/* cpuidle states past 4 us (C2+C3) when != deep */
const volatile u32 cake_rank_tiers = 0;		/* distinct core-performance tiers */
const volatile u64 cake_tick_ns = 0;		/* coarse tick period; 0 reads ktime */
const volatile u64 cake_watchdog_half_jiffies = 0; /* precomputed half-watchdog jiffies */
const volatile u64 cake_handoff_max_ns = 1464;	/* migration break-even horizon */
const volatile u64 cake_slice_floor_ns = 1472;	/* minimum tag-aligned slice grant */
const volatile u64 cake_deep_idle_ns = 64000;	/* C-state exit cutoff for deep idle (C3+) */
const volatile u64 cake_seat_burst_ns = SEAT_BURST_MIN_NS;
const volatile u64 cake_seat_burst_inv = ~0ULL / SEAT_BURST_MIN_NS; /* mul overflow cap */
const volatile u64 cake_smt_left = 0;
const volatile u64 cake_smt_right = 0;
const volatile u64 cake_wake_hop_ns = 0;	/* probe p99 tick-due window; 0: off */
const volatile u64 cake_cap_word = 0;		/* high-capacity CPU mask on hybrid */
const volatile u64 cake_online_word = 0;	/* online CPU mask on one-word hosts */
const volatile u64 cake_llc_pref_word = 0;	/* preferred LLC mask; 0: all eligible */
const volatile u64 cake_home_tier_word = 0;	/* gaming-tier logical mask for census rollover */
const volatile u64 cpu_perf_known = 0;
const volatile u16 cake_llc_rot[MAX_LLCS] = {};	/* packed (mask << 8) | base per LLC */
const volatile u16 cake_cap_e_rot = 0;		/* packed (mask << 8) | base for hybrid E-cores */
/* Capacity scale (1..1024) per CPU for hybrid vtime normalization; 1024 on homogeneous hosts. */
const volatile u16 cpu_cap_scale[CPU_WORD_BITS] = {};
/* Dense LLC index per CPU (0 on a one-LLC host). */
const volatile u8 cpu_llc_id[MAX_CPUS];
/* NUMA node per CPU and dense LLC for local DSQ allocation (-1 = NUMA_NO_NODE). */
const volatile s32 cpu_numa_node[MAX_CPUS];
const volatile s32 llc_numa_node[MAX_LLCS];

/* Tag-aligned compute-hog slice taper indexed by min(pool_pending, 7); quiet (0) = 750 us. */
static const u64 cake_hog_cap_ns[8] = {
	(750 * NSEC_PER_USEC) & ~(u64)CAKE_SLICE_TAG_MASK,
	(600 * NSEC_PER_USEC) & ~(u64)CAKE_SLICE_TAG_MASK,
	(500 * NSEC_PER_USEC) & ~(u64)CAKE_SLICE_TAG_MASK,
	(450 * NSEC_PER_USEC) & ~(u64)CAKE_SLICE_TAG_MASK,
	(400 * NSEC_PER_USEC) & ~(u64)CAKE_SLICE_TAG_MASK,
	(375 * NSEC_PER_USEC) & ~(u64)CAKE_SLICE_TAG_MASK,
	(375 * NSEC_PER_USEC) & ~(u64)CAKE_SLICE_TAG_MASK,
	(375 * NSEC_PER_USEC) & ~(u64)CAKE_SLICE_TAG_MASK,
};

static const u8 cake_debruijn32[32] = {
	 0,  1, 28,  2, 29, 14, 24,  3, 30, 22, 20, 15, 25, 17,  4,  8,
	31, 27, 13, 23, 21, 19, 16,  7, 26, 12, 18,  6, 11,  5, 10,  9,
};

static __always_inline u32 cake_ctz64(u64 word)
{
	if (cake_native_ctz)
		/* Nonzero CPU masks retain the verifier's 0..63 bound. */
		return (u32)bpf_ctz64(word) & 63;
	if (nr_cpu_span && nr_cpu_span <= 32) {
		u32 x = (u32)word;

		return cake_debruijn32[((x & (0U - x)) * 0x077CB531U) >> 27];
	}
	return (u32)__builtin_ctzll(word);
}

static __always_inline u32 cake_popcnt64(u64 word)
{
	if (cake_native_popcnt)
		return (u32)bpf_popcnt64(word);
	return (u32)__builtin_popcountll(word);
}

/* Cold popcnt for infrequent 100 ms home sampling (avoids 4x SWAR inline bloat in stopping). */
static __noinline u32 cake_popcnt64_cold(u64 word)
{
	return cake_popcnt64(word);
}

/* max(@d, 0) for a wrapped vtime difference; barrier stops LLVM re-lowering smax to a branch. */
static __always_inline u64 cake_delta_clamp(u64 d)
{
	s64 neg = (s64)d >> 63;

	barrier_var(neg);
	return d & ~(u64)neg;
}

/* Branchless (primary ? primary : fallback); both barriers stop LLVM lowering back to a branch. */
static __always_inline u64 cake_select_nz(u64 primary, u64 fallback)
{
	u64 neg = -primary;
	s64 nz;

	barrier_var(neg);
	nz = (s64)(primary | neg) >> 63;
	barrier_var(nz);
	return primary | (fallback & ~(u64)nz);
}

/* Branchless min/max for values proven < 2^63 (difference fits signed 64-bit without overflow). */
static __always_inline u64 cake_min_s63(u64 a, u64 b)
{
	s64 d = (s64)(a - b);
	s64 neg = d >> 63;

	barrier_var(neg);
	return b + ((u64)d & (u64)neg);
}

static __always_inline u64 cake_max_s63(u64 a, u64 b)
{
	s64 d = (s64)(a - b);
	s64 pos = ~(d >> 63);

	barrier_var(pos);
	return b + ((u64)d & (u64)pos);
}

#define CAKE_K8(b) (b), (b) + 1, (b) + 2, (b) + 3, (b) + 4, (b) + 5, (b) + 6, (b) + 7
#define CAKE_K64(b) CAKE_K8(b), CAKE_K8((b) + 8), CAKE_K8((b) + 16), CAKE_K8((b) + 24), \
		    CAKE_K8((b) + 32), CAKE_K8((b) + 40), CAKE_K8((b) + 48), CAKE_K8((b) + 56)
/* Constant map-key identity table: eliminates stack &key stores across map lookups. */
static const u32 cake_map_keys[256] = {
	CAKE_K64(0), CAKE_K64(64), CAKE_K64(128), CAKE_K64(192),
};
#undef CAKE_K64
#undef CAKE_K8
_Static_assert(CAKE_STAT_NR <= 256 && CPU_WORD_BITS <= 256,
	       "rodata map key table covers every stat and seat-lock index");

#include "wake-signals.bpf.h"

/* Paired reciprocal weight and precomputed vtime lead cap on one 16-byte entry per nice level. */
struct cake_weight_entry {
	u64 recip;
	u64 cap;
};

#define CAKE_VCAP_RAW(r) (((u64)(SLICE_NS + TICK_MAX_NS) * (u64)(r)) >> RECIP_SHIFT)
#define CAKE_VCAP_HI(c) ((c) < (u64)CAKE_VTIME_CAP_MAX_NS ? (c) : (u64)CAKE_VTIME_CAP_MAX_NS)
#define CAKE_W(r) { (r), CAKE_VCAP_HI(CAKE_VCAP_RAW(r)) > (u64)FRONTIER_GRAIN_NS ? \
			 CAKE_VCAP_HI(CAKE_VCAP_RAW(r)) : (u64)FRONTIER_GRAIN_NS }

/* (1024 << 20) / sched_prio_to_weight[i], nice -20..+19; SCHED_IDLE at IDLE_RECIP_INDEX. */
const struct cake_weight_entry cake_weight_tbl[RECIP_TABLE_SIZE]
	__attribute__((aligned(64), weak)) = {
	CAKE_W(    12097), CAKE_W(    14964), CAKE_W(    19009), CAKE_W(    23204), CAKE_W(    29587),
	CAKE_W(    36830), CAKE_W(    46174), CAKE_W(    57404), CAKE_W(    71827), CAKE_W(    90109),
	CAKE_W(   112457), CAKE_W(   140911), CAKE_W(   176023), CAKE_W(   218952), CAKE_W(   274895),
	CAKE_W(   344037), CAKE_W(   429324), CAKE_W(   539297), CAKE_W(   677012), CAKE_W(   840831),
	CAKE_W(  1048576), CAKE_W(  1309441), CAKE_W(  1639300), CAKE_W(  2041334), CAKE_W(  2538396),
	CAKE_W(  3205199), CAKE_W(  3947580), CAKE_W(  4994148), CAKE_W(  6242685), CAKE_W(  7837531),
	CAKE_W(  9761289), CAKE_W( 12341860), CAKE_W( 15339168), CAKE_W( 19173961), CAKE_W( 23860929),
	CAKE_W( 29826161), CAKE_W( 37025580), CAKE_W( 46684427), CAKE_W( 59652323), CAKE_W( 71582788),
	/* SCHED_IDLE raw weight 3, then padding [41..63] at nice +19. */
	CAKE_W(357913941), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788),
	CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788),
	CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788),
	CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788),
	CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788), CAKE_W( 71582788),
};
#undef CAKE_W
#undef CAKE_VCAP_HI
#undef CAKE_VCAP_RAW

/* Every other thread of a CPU's core, on page 0 with cake_weight_tbl. */
const volatile u64 cake_core_mates[CPU_WORD_BITS] __attribute__((aligned(64))) = {};

/* The CPUs sharing each CPU's LLC; all ones on a one-LLC host or an unreadable topology. */
const volatile u64 cpu_llc_word[MAX_CPUS] = {};
const volatile u64 cpu_tier_word[CPU_WORD_BITS] = {};

/* Read-mostly hot .bss scalars grouped on one 64-byte line ahead of write-heavy slots. */
u64 cpu_irq_hot_cores __attribute__((aligned(64))) = 0;
static u8 cake_home_crowded __attribute__((used)) = 0;
static u8 cake_home_heavy_only __attribute__((used)) = 0;
u64 cpu_irq_hot_words[QMASK_WORDS] __attribute__((aligned(64))) = {};

/* Hot state: 128-byte isolated slots so two words never share a line or prefetcher pair. */
struct cake_slot {
	u64 word;
	u64 pad[STATE_SLOT_WORDS - 1];
};
_Static_assert(sizeof(struct cake_slot) == STATE_SLOT_BYTES,
	       "cake_slot must preserve cache-isolation stride");

/* Per-LLC C2/C3 idle masks (128 B/LLC -> 0 cross-CCD RFOs in tp_btf/cpu_idle). */
struct cake_cstate_slot {
	u64 c2;
	u64 deep;
	u64 pad[STATE_SLOT_WORDS - 2];
};
_Static_assert(sizeof(struct cake_cstate_slot) == STATE_SLOT_BYTES,
	       "cake_cstate_slot must preserve cache-isolation stride");
static struct cake_cstate_slot cake_llc_cstate[MAX_LLCS]
	__attribute__((used, aligned(STATE_SLOT_BYTES))) = {};

/* One-word hosts: per-LLC claimable idle words (128 B/LLC -> 0 cross-CCD RFOs). */
static struct cake_slot cake_own_idle[MAX_LLCS]
	__attribute__((used, aligned(STATE_SLOT_BYTES))) = {};

/* More than one wake pool; rodata, so a one-LLC host's verifier removes each foreign-pool call. */
static __always_inline bool cake_multi_llc(void)
{
	return !cake_single_llc && nr_llcs > 1;
}

static __always_inline u32 cake_llc_of(s32 cpu)
{
	if (!cake_multi_llc())
		return 0;
	return (u32)cpu_llc_id[(u32)cpu & (MAX_CPUS - 1)] & (MAX_LLCS - 1);
}

/* Per-LLC stage-seat reservation bitmasks (128 B/LLC -> 0 cross-CCD RFOs). */
static struct cake_slot cake_seat_words[MAX_LLCS]
	__attribute__((used, aligned(STATE_SLOT_BYTES))) = {};
static u64 cake_home_cores __attribute__((used, aligned(STATE_SLOT_BYTES))) = 0;

/* Small fixed hot tables live before 128 KiB [MAX_CPUS] arrays to keep DTLB span tight. */
#define HOME_TGID_SLOTS 64
_Static_assert((HOME_SLOTS & (HOME_SLOTS - 1)) == 0,
	       "HOME_SLOTS must remain a power of two");
_Static_assert((HOME_TGID_SLOTS & (HOME_TGID_SLOTS - 1)) == 0,
	       "HOME_TGID_SLOTS must remain a power of two");
static u32 cake_seat_holders[SEAT_HOLDER_SLOTS]
	__attribute__((used, aligned(STATE_SLOT_BYTES))) = {};
static u64 cake_home_seen[CPU_WORD_BITS] __attribute__((used, aligned(64))) = {};
static u32 cake_home_tgid[CPU_WORD_BITS] __attribute__((used, aligned(64))) = {};
static u32 cake_home_tgid_cnt[HOME_TGID_SLOTS] __attribute__((used, aligned(64))) = {};
static u64 cake_home_val[CPU_WORD_BITS]
	__attribute__((used, aligned(STATE_SLOT_BYTES))) = {};
static u64 cake_home[HOME_SLOTS]
	__attribute__((used, aligned(STATE_SLOT_BYTES))) = {};

/* A seat: the CPU a stage thread blocked on, held for its return; apart from the dirty run slot. */
struct cake_seat_slot {
	u64 pid;	/* owner persists for retake after running clears the seat bit */
	u64 seq;	/* acquisition generation disambiguates retirement after PID reuse */
	u64 held;	/* this CPU's bit of cake_seat_words: one-CPU tests read their own line */
	u64 pad[STATE_SLOT_WORDS - 3];
};
static struct cake_seat_slot cake_seat[CPU_WORD_BITS]
	__attribute__((used, aligned(STATE_SLOT_BYTES))) = {};
_Static_assert(sizeof(struct cake_seat_slot) == STATE_SLOT_BYTES,
	       "cake_seat_slot must preserve cache-isolation stride");

/* on_cpu went from int to u8; an unsigned local int lets CO-RE narrow the load on either kernel. */
struct task_struct___cake_on_cpu {
	u32 on_cpu;
} __attribute__((preserve_access_index));

static __always_inline u32 cake_on_cpu_size(void)
{
	struct task_struct___cake_on_cpu *task = NULL;

	if (bpf_core_field_exists(task->on_cpu))
		return bpf_core_field_size(task->on_cpu);
	return 0;
}

static __always_inline bool cake_task_on_cpu(struct task_struct *p)
{
	struct task_struct___cake_on_cpu *task = (void *)p;
	u32 size = cake_on_cpu_size();

	if (size == sizeof(u8) || size == sizeof(u32))
		return task->on_cpu != 0;
	/* Unknown layout: retain the idle kick rather than assume continuation. */
	return false;
}

/* Startup diagnostics, populated once from the actual CO-RE/kfunc choices. */
u32 cake_compat_on_cpu_size;
bool cake_compat_cpu_curr_kfunc;

_Static_assert((MAX_CPUS & (MAX_CPUS - 1)) == 0,
	       "MAX_CPUS must remain a power of two");
_Static_assert((RECIP_TABLE_SIZE & (RECIP_TABLE_SIZE - 1)) == 0,
	       "reciprocal table must remain mask-indexable");
_Static_assert(STEAL_SPAN <= MAX_CPUS,
	       "steal matrix span must fit Cake MAX_CPUS");

char _license[] SEC("license") = "GPL";

UEI_DEFINE(uei);

/* SCX_* enumerators as load-time immediates, not rodata loads; must follow every scx header. */
#undef SCX_DSQ_LOCAL
#undef SCX_DSQ_LOCAL_ON
#undef SCX_ENQ_WAKEUP
#undef SCX_ENQ_IMMED
#undef SCX_ENQ_PREEMPT_LAZY
#undef SCX_KICK_IDLE
#undef SCX_KICK_PREEMPT
#undef SCX_KICK_PREEMPT_LAZY
#undef SCX_CPUPERF_ONE
#undef SCX_TASK_QUEUED
#undef SCX_WAKE_SYNC
#define CAKE_DSQ_LOCAL    bpf_core_enum_value(enum scx_dsq_id_flags, SCX_DSQ_LOCAL)
#define CAKE_DSQ_LOCAL_ON bpf_core_enum_value(enum scx_dsq_id_flags, SCX_DSQ_LOCAL_ON)
#define CAKE_ENQ_WAKEUP   ((u32)bpf_core_enum_value(enum scx_enq_flags,    SCX_ENQ_WAKEUP))
/* The CO-RE enum builtin cannot fold these 64-bit enumerators: their scx ABI values. */
#define CAKE_ENQ_PREEMPT  ((u64)1 << 32)
#define CAKE_ENQ_PREEMPT_LAZY \
	(bpf_core_enum_value_exists(enum scx_enq_flags, SCX_ENQ_PREEMPT_LAZY) ? \
	 ((u64)1 << 35) : CAKE_ENQ_PREEMPT)
#define CAKE_ENQ_REENQ    ((u64)1 << 40)
/* An idle claim can lose its CPU before insertion: IMMED returns it via enqueue; 0 if absent. */
#define CAKE_CORE_ENUM_OR_ZERO(__type, __ent)					\
({										\
	u64 __ret = 0;								\
	if (bpf_core_enum_value_exists(__type, __ent))				\
		__ret = bpf_core_enum_value(__type, __ent);			\
	__ret;									\
})
#define CAKE_ENQ_IMMED    CAKE_CORE_ENUM_OR_ZERO(enum scx_enq_flags, SCX_ENQ_IMMED)
#define CAKE_KICK_IDLE    ((u32)bpf_core_enum_value(enum scx_kick_flags,   SCX_KICK_IDLE))
#define CAKE_KICK_PREEMPT ((u32)bpf_core_enum_value(enum scx_kick_flags,   SCX_KICK_PREEMPT))
#define CAKE_KICK_PREEMPT_LAZY \
	(bpf_core_enum_value_exists(enum scx_kick_flags, SCX_KICK_PREEMPT_LAZY) ? \
	 (u32)bpf_core_enum_value(enum scx_kick_flags, SCX_KICK_PREEMPT_LAZY) : \
	 CAKE_KICK_PREEMPT)
#define CAKE_CPUPERF_ONE  1024U
#define CAKE_TASK_QUEUED  ((u32)bpf_core_enum_value(enum scx_ent_flags,    SCX_TASK_QUEUED))
/* IMMED on a local DSQ: core re-enqueues the task when a higher class preempts it; 0 if absent. */
#define CAKE_TASK_IMMED   SCX_TASK_IMMED
/* Linux 7.3+ (bit 12) / 7.4+ (bit 28) re-enqueue reason via CO-RE; 0 on older kernels. */
#define CAKE_TASK_REENQ_MASK \
	CAKE_CORE_ENUM_OR_ZERO(enum scx_ent_flags, SCX_TASK_REENQ_REASON_MASK)
#define CAKE_TASK_REENQ_IMMED \
	CAKE_CORE_ENUM_OR_ZERO(enum scx_ent_flags, SCX_TASK_REENQ_IMMED)
#define CAKE_TASK_REENQ_PREEMPTED \
	CAKE_CORE_ENUM_OR_ZERO(enum scx_ent_flags, SCX_TASK_REENQ_PREEMPTED)
#define CAKE_WAKE_SYNC    ((u32)bpf_core_enum_value(enum scx_wake_flags,   SCX_WAKE_SYNC))
#define CAKE_WAKE_TTWU    ((u32)bpf_core_enum_value(enum scx_wake_flags,   SCX_WAKE_TTWU))
#define CAKE_PICK_IDLE_CORE \
	((u32)bpf_core_enum_value(enum scx_pick_idle_cpu_flags, SCX_PICK_IDLE_CORE))

/* PROBE census (enum cake_stat): per-CPU map, plain increment on this CPU's copy. */
struct {
	__uint(type, BPF_MAP_TYPE_PERCPU_ARRAY);
	__uint(max_entries, CAKE_STAT_NR);
	__type(key, u32);
	__type(value, u64);
} cake_stats SEC(".maps");

/* PROBE gates-reached census, one slot per CPU; never inline in select_cpu: it spilled prev_cpu. */
u64 cake_tried[MAX_CPUS][STATE_SLOT_WORDS] __attribute__((aligned(STATE_SLOT_BYTES)));
_Static_assert((int)CAKE_TRIED_NR <= (int)STATE_SLOT_WORDS, "one slot per CPU holds the gates");

/* Plain increment: interrupts off on @cpu, except the retake: only the seat's holder gets there. */
static __always_inline void cake_tried_inc(u32 cpu, u32 idx)
{
	if (unlikely(cake_tog_probe)) {
		barrier_var(cpu);
		cake_tried[cpu & (MAX_CPUS - 1)][idx & (CAKE_TRIED_NR - 1)]++;
	}
}

static __always_inline void cake_stat_bump(u32 idx)
{
	u64 *v = bpf_map_lookup_elem(&cake_stats, &cake_map_keys[idx & 255]);

	if (v)
		(*v)++;
}

/* Cold: a hot probe site is one rodata test and a call the verifier removes with the toggle off. */
__noinline s32 cake_stat_inc_cold(u32 idx)
{
	cake_stat_bump(idx);
	return 0;
}

static __always_inline void cake_stat_add_bump(u32 idx, u64 add)
{
	u64 *v = bpf_map_lookup_elem(&cake_stats, &cake_map_keys[idx & 255]);

	if (v)
		*v += add;
}

__noinline s32 cake_stat_add_cold(u32 idx, u64 add)
{
	cake_stat_add_bump(idx, add);
	return 0;
}

/* Two counts from one toggle test; no call: a ninth frame under ops.enqueue fails older verifiers. */
__noinline s32 cake_stat_inc2_cold(u32 idx, u32 site)
{
	cake_stat_bump(idx);
	cake_stat_bump(site);
	return 0;
}

static __always_inline void cake_stat_inc(u32 idx)
{
	if (unlikely(cake_tog_probe))
		cake_stat_inc_cold(idx);
}

static __always_inline void cake_stat_inc2(u32 idx, u32 site)
{
	if (unlikely(cake_tog_probe))
		cake_stat_inc2_cold(idx, site);
}

_Static_assert(CAKE_SITE_TACIW_FIXED - CAKE_SITE_TACIW_HOME ==
	       CAKE_SITE_TACI_FIXED - CAKE_SITE_TACI_HOME,
	       "claim wins mirror claim sites one for one");

/* PROBE site timing, summed per CPU; the call is in both arms so no clock crosses it when hot. */
#define CAKE_TIMED_COLD(site, expr) ({						\
	u64 __t0 = bpf_ktime_get_ns();						\
	typeof(expr) __r = (expr);						\
	cake_stat_add_cold((site), bpf_ktime_get_ns() - __t0);			\
	__r; })
#define CAKE_TIMED(site, expr) ({						\
	typeof(expr) __r;							\
	if (unlikely(cake_tog_probe))						\
		__r = CAKE_TIMED_COLD(site, expr);				\
	else									\
		__r = (expr);							\
	__r; })
#define CAKE_TIMED_VOID_COLD(site, stmt) do {					\
	u64 __t0 = bpf_ktime_get_ns();						\
	stmt;									\
	cake_stat_add_cold((site), bpf_ktime_get_ns() - __t0);			\
} while (0)
#define CAKE_TIMED_VOID(site, stmt) do {					\
	if (unlikely(cake_tog_probe))						\
		CAKE_TIMED_VOID_COLD(site, stmt);				\
	else									\
		stmt;								\
} while (0)

/* Fully ordered RMW: LOCK on x86; elsewhere the fetching form, which clang < 20 drops if unread. */
#ifdef __TARGET_ARCH_x86
#define CAKE_RMW_FULL(op, ptr, val) __atomic_fetch_##op(ptr, val, __ATOMIC_RELAXED)
#define CAKE_LOAD_ACQ(ptr) READ_ONCE(*(ptr))
#else
#define CAKE_RMW_FULL(op, ptr, val) ({						\
	typeof(*(ptr)) __rmw = __atomic_fetch_##op(ptr, val, __ATOMIC_SEQ_CST);	\
	barrier_var(__rmw);							\
})
#define CAKE_LOAD_ACQ(ptr) __atomic_load_n(ptr, __ATOMIC_ACQUIRE)
#endif

/* A hot-added id past the word has no bit, until the hotplug restart reloads cake as wide. */
static __always_inline u64 cake_own_bit(s32 cpu)
{
	return (u32)cpu < CPU_WORD_BITS ? 1ULL << cpu : 0;
}

/* Claim @cpu in its LLC's cake_own_idle; bounded CAS exits at once if @bit is already clear. */
__noinline bool cake_claim_cpu(s32 cpu)
{
	u64 *w;
	u64 bit, cur;
	u32 tries;

	if (!cake_one_word)
		return scx_bpf_test_and_clear_cpu_idle(cpu);
	bit = cake_own_bit(cpu);
	w = &cake_own_idle[cake_llc_of(cpu)].word;
	cur = CAKE_LOAD_ACQ(w);
#pragma clang loop unroll(disable)
	for (tries = 0; tries < 16 && (cur & bit); tries++) {
		u64 prev = __sync_val_compare_and_swap(w, cur, cur ^ bit);

		if (likely(prev == cur))
			return true;
		cur = prev;
	}
	return false;
}

/* PROBE site census wrappers, cold like the counters; one count each under --toggle probe=1. */
static __noinline bool cake_taci_probe(s32 cpu, u32 site)
{
	bool won = CAKE_TIMED_COLD(CAKE_SITE_T_TACI, cake_claim_cpu(cpu));

	cake_stat_inc2_cold(CAKE_SITE_TACI, site);
	if (won)
		cake_stat_inc2_cold(CAKE_SITE_TACI_WIN,
				    site + (CAKE_SITE_TACIW_HOME - CAKE_SITE_TACI_HOME));
	return won;
}

static __always_inline bool cake_taci(s32 cpu, u32 site)
{
	if (unlikely(cake_tog_probe))
		return cake_taci_probe(cpu, site);
	return cake_claim_cpu(cpu);
}

/* The rq clock, comparable only within this family; it orders per CPU, so readers clamp deltas. */
static __always_inline u64 cake_now_rq(u32 site)
{
	cake_stat_inc2(CAKE_SITE_KT, site);
	return scx_bpf_now();
}

/* Local rq clock when fresh (ops.dispatch); not for ops.running, which may fire remotely. */
static __always_inline u64 cake_this_rq_clock(u32 site)
{
	struct rq *rq;
	u64 clock;

	if (!bpf_core_field_exists(struct rq, scx.clock))
		return cake_now_rq(site);
	cake_stat_inc2(CAKE_SITE_KT, site);
	rq = bpf_this_cpu_ptr(&runqueues);
	clock = rq ? rq->scx.clock : 0;
	return clock ? clock : scx_bpf_now();
}

static __noinline s32 cake_pick_idle_probe(const struct cpumask *m, u64 flags)
{
	cake_stat_inc_cold(CAKE_SITE_PICK_IDLE);
	return CAKE_TIMED_COLD(CAKE_SITE_T_PICK, scx_bpf_pick_idle_cpu(m, flags));
}

static __always_inline s32 cake_pick_idle(const struct cpumask *m, u64 flags)
{
	if (unlikely(cake_tog_probe))
		return cake_pick_idle_probe(m, flags);
	return scx_bpf_pick_idle_cpu(m, flags);
}

static __noinline void cake_kick_probe(s32 cpu, u64 flags)
{
	cake_stat_inc_cold(CAKE_SITE_KICK);
	CAKE_TIMED_VOID_COLD(CAKE_SITE_T_KICK, scx_bpf_kick_cpu(cpu, flags));
}

static __always_inline void cake_kick(s32 cpu, u64 flags)
{
	if (unlikely(cake_tog_probe)) {
		cake_kick_probe(cpu, flags);
		return;
	}
	scx_bpf_kick_cpu(cpu, flags);
}

__noinline s32 cake_nrq_probe(u64 dsq_id)
{
	u64 t0 = bpf_ktime_get_ns();
	s32 r = scx_bpf_dsq_nr_queued(dsq_id);

	cake_stat_bump(CAKE_SITE_NRQ);
	cake_stat_add_bump(CAKE_SITE_T_NRQ, bpf_ktime_get_ns() - t0);
	return r;
}

static __always_inline s32 cake_nrq(u64 dsq_id)
{
	if (unlikely(cake_tog_probe))
		return cake_nrq_probe(dsq_id);
	return scx_bpf_dsq_nr_queued(dsq_id);
}

/* PROBE (hold attribution): tag every placement with its queue kind. */
static __noinline void cake_probe_place(struct task_struct *p, u64 dsq_id,
					u64 enq_flags, s32 target_cpu);

/* Kfunc bindings: same-shape compat arms stay inline, where the verifier prunes them. */
static __noinline bool cake_dsq_insert_vtime_probe(struct task_struct *p, u64 dsq_slice,
						   u64 enq_flags)
{
	cake_stat_inc_cold(CAKE_SITE_DSQ_INSERT);
	cake_probe_place(p, dsq_slice & 0xffffULL, enq_flags, -1);
	return CAKE_TIMED_COLD(CAKE_SITE_T_INSERT,
			       scx_bpf_dsq_insert_vtime(p, dsq_slice & 0xffffULL,
							dsq_slice >> 16,
							p->scx.dsq_vtime, enq_flags));
}

/* compat's wrapper packs its arguments into a struct on the stack. */
static __noinline bool cake_dsq_insert_vtime(struct task_struct *p, u64 dsq_id,
					     u64 slice, u64 vtime, u64 enq_flags)
{
	/* Guarded here: the verifier removes the call, not only its body. */
	if (unlikely(cake_tog_probe)) {
		p->scx.dsq_vtime = vtime;
		return cake_dsq_insert_vtime_probe(p, (slice << 16) | (dsq_id & 0xffffULL),
						   enq_flags);
	}
	return scx_bpf_dsq_insert_vtime(p, dsq_id, slice, vtime, enq_flags);
}

static __noinline bool cake_dsq_insert_probe(struct task_struct *p, u64 dsq_id,
					     u64 enq_flags)
{
	cake_stat_inc_cold(CAKE_SITE_DSQ_INSERT);
	cake_probe_place(p, dsq_id, enq_flags, -1);
	return CAKE_TIMED_COLD(CAKE_SITE_T_INSERT,
			       scx_bpf_dsq_insert(p, dsq_id, p->scx.slice, enq_flags));
}

/* Out-of-line direct insert: deduplicates probe checks and kfunc setup across all callers. */
static __noinline bool cake_dsq_insert(struct task_struct *p, u64 dsq_id,
				       u64 slice, u64 enq_flags)
{
	if (unlikely(cake_tog_probe)) {
		p->scx.slice = slice;
		return cake_dsq_insert_probe(p, dsq_id, enq_flags);
	}
	return scx_bpf_dsq_insert(p, dsq_id, slice, enq_flags);
}

/* select_cpu direct insert: unconditional SCX_DSQ_LOCAL; probe=1 keeps target_cpu attribution. */
static __noinline bool cake_dsq_insert_select(struct task_struct *p, s32 target_cpu,
					      u64 slice, u64 enq_flags)
{
	if (unlikely(cake_tog_probe)) {
		cake_stat_inc_cold(CAKE_SITE_DSQ_INSERT);
		cake_probe_place(p, CAKE_DSQ_LOCAL, enq_flags, target_cpu);
		return CAKE_TIMED_COLD(CAKE_SITE_T_INSERT,
				       scx_bpf_dsq_insert(p, CAKE_DSQ_LOCAL, slice, enq_flags));
	}
	return scx_bpf_dsq_insert(p, CAKE_DSQ_LOCAL, slice, enq_flags);
}

__noinline s32 cake_move_deep(u64 dsq_id, s32 cpu);

static __always_inline bool cake_move_local(u64 dsq_id, s32 cpu, s32 depth)
{
	if (depth <= 0)
		return false;
	if (depth >= CAKE_DSQ_SCAN_DEPTH)
		return cake_move_deep(dsq_id, cpu);
	return scx_bpf_dsq_move_to_local(dsq_id, 0);
}

/* Out-of-line move wrapper: eliminates 7 duplicate inline expansions in cake_dispatch. */
__noinline bool cake_move_to_local(u64 dsq_id, s32 cpu, s32 depth)
{
	if (unlikely(cake_tog_probe)) {
		cake_stat_inc_cold(CAKE_SITE_MOVE_LOCAL);
		return CAKE_TIMED_COLD(CAKE_SITE_T_MOVE, cake_move_local(dsq_id, cpu, depth));
	}
	return cake_move_local(dsq_id, cpu, depth);
}

/* Occupant of @cpu, racy as the kfunc. flatten: LLVM outlines an inline seen twice into a call. */
static __noinline __attribute__((flatten)) struct task_struct *cake_cpu_curr(s32 cpu)
{
	if (unlikely(cake_tog_probe)) {
		cake_stat_inc_cold(CAKE_SITE_CPU_CURR);
		return CAKE_TIMED_COLD(CAKE_SITE_T_CPU_CURR, __COMPAT_scx_bpf_cpu_curr(cpu));
	}
	return __COMPAT_scx_bpf_cpu_curr(cpu);
}

/* Local-DSQ depth. */
static __always_inline u64 cake_local_nr(s32 cpu)
{
	return cake_nrq(CAKE_DSQ_LOCAL_ON | (u32)cpu);
}

/* Direct this-CPU local_dsq.nr read when unprobed; skips the kfunc authority check. */
static __always_inline u64 cake_local_nr_self(s32 cpu, bool same_cpu)
{
	if (!unlikely(cake_tog_probe) && same_cpu &&
	    bpf_core_field_exists(struct rq, scx.local_dsq.nr))
		return ((struct rq *)bpf_this_cpu_ptr(&runqueues))->scx.local_dsq.nr;
	return cake_local_nr(cpu);
}

/* Barrier keeps CAKE_DSQ_LOCAL_ON constant materialization after smp_processor_id call. */
static __always_inline u64 cake_local_nr_cpu(s32 cpu)
{
	u32 me = bpf_get_smp_processor_id();

	barrier_var(cpu);
	return cake_local_nr_self(cpu, cpu == (s32)me);
}

/* compat's fallback before 7.1 keeps an iterator on the stack. */
static __noinline struct task_struct *cake_dsq_peek(u64 dsq_id)
{
	return __COMPAT_scx_bpf_dsq_peek(dsq_id);
}

/* Direct field write: scx_bpf_task_set_slice() runs an authority check cake never needs. */
static __always_inline void cake_set_slice(struct task_struct *p, u64 slice)
{
	p->scx.slice = slice;
}

/* SCHED_* are uapi macros, not a BTF enum, so CO-RE has nothing to hook. */
#ifndef SCHED_FIFO
#define SCHED_FIFO 1
#endif
#ifndef SCHED_RR
#define SCHED_RR   2
#endif
#ifndef SCHED_BATCH
#define SCHED_BATCH 3
#endif
#ifndef SCHED_IDLE
#define SCHED_IDLE 5
#endif
#ifndef SCHED_DEADLINE
#define SCHED_DEADLINE 6
#endif

struct cake_frontier_slot {
	u64 word;	/* F: the global vtime frontier */
	u64 stamp;	/* rq clock of F's last store: the rate band's base */
	u64 pad[STATE_SLOT_WORDS - 2];
};
_Static_assert(sizeof(struct cake_frontier_slot) == STATE_SLOT_BYTES,
	       "cake_frontier_slot must keep the slot stride");

struct cake_llc_slot {
	u64 counts;	/* hi32: pending tokens (proof); lo32: unserved credits (interlock) */
	u64 mark;
	u64 served;
	u64 pad[STATE_SLOT_WORDS - 3];
};
_Static_assert(sizeof(struct cake_llc_slot) == STATE_SLOT_BYTES,
	       "cake_llc_slot must keep the slot stride");

struct cake_run_slot {
	/* Line 0 (64 B): every hot running/stopping/occupant/grant field on one cache line. */
	u64 stamp;
	/* x86 TSO, barrier() only: write stamp, vtime, cidx, pid; read vtime, pid, stamp. */
	u64 pid;	/* the stamp's owner, 0 off-CPU */
	u64 vtime;	/* occupant dsq_vtime stamped in ops.running for lockless frontier sweep */
	/* The slice ops.running granted, by its stamp so a remote reader needs one line. */
	u64 grant;
	u64 sum;
	u64 frontier;	/* F as ops.running left it: the charge ceiling's base */
	u32 yielded;	/* ops.yield gave slice up: prevents keep_running() refilling prev */
	u32 cidx;	/* occupant recip_weight index */
	/* Holder placed behind a stranger, whose re-enqueue reads this and takes the pool. */
	u32 retake;
	u32 pend_spin;
	/* Line 1 (64 B): thief-read qgen (isolated from Line 0) + PROBE-only fields. */
	u64 qgen;	/* bumped on per-CPU DSQ enqueue; guards thief smask clears */
	u64 out_sum;
	u64 out_nvcsw;
	u64 out_slice;
	u64 out_immed;
	u64 release;
	u32 last_perf;	/* last scx_bpf_cpuperf_set level (schedutil-only transition guard) */
	u32 qmarked;	/* owner-private DSQ non-empty flag (0 atomics, rq_lock serialized) */
	u64 pad_probe;
};

/* Mean burst: runtime per voluntary switch, exact to the nanosecond. */
static __always_inline u64 cake_burst_ns(const struct task_struct *p)
{
	return p->se.sum_exec_runtime / (p->nvcsw | 1);
}

/* Burst under handoff window (4x when whole core exists, 2x under saturation): warm L1/L2 beats migration. */
static __always_inline bool cake_subhandoff_on(const struct task_struct *p, bool core_sat)
{
	u64 n = p->nvcsw | 1;
	u64 ho = core_sat ? (cake_handoff_max_ns << 1) : (cake_handoff_max_ns << 2);

	return !((ho | n) >> 32) && p->se.sum_exec_runtime < ho * n;
}

/* Stage class: cross-multiply while the product fits; past that no u64 runtime reaches it. */
static __always_inline bool cake_stage_from(u64 runtime, u64 n)
{
	return n <= cake_seat_burst_inv && runtime >= cake_seat_burst_ns * n;
}

static __always_inline bool cake_stage(const struct task_struct *p)
{
	return cake_stage_from(p->se.sum_exec_runtime, p->nvcsw | 1);
}

/* Compute hog: nice >= 0 with mean burst >= 1.5 ms (CAKE_GRANT_CAP_NS), overflow-safe. */
static __always_inline bool cake_is_hog(const struct task_struct *p)
{
	u64 n = p->nvcsw | 1;

	return p->static_prio >= 120 && !(n >> 40) &&
	       p->se.sum_exec_runtime >= n * (u64)CAKE_GRANT_CAP_NS;
}

/* Interactive task: nice <= 0 non-batch/idle with mean burst < 750 us (SLICE_NS >> 2). */
static __always_inline bool cake_is_interactive(const struct task_struct *p)
{
	u64 n = p->nvcsw | 1;

	return p->policy != SCHED_BATCH && p->policy != SCHED_IDLE &&
	       p->static_prio <= 120 && !(n >> 40) &&
	       p->se.sum_exec_runtime < n * ((u64)SLICE_NS >> 2);
}

static __always_inline u64 cake_enq_preempt_vs(const struct task_struct *p,
					       const struct task_struct *curr)
{
	if (p->static_prio <= 120 ||
	    (curr && (p->static_prio < curr->static_prio || cake_is_hog(curr))))
		return CAKE_ENQ_PREEMPT;
	return CAKE_ENQ_PREEMPT_LAZY;
}

static __always_inline u64 cake_kick_preempt_flag(const struct task_struct *p)
{
	return p->static_prio > 120 ?
	       (u64)CAKE_KICK_PREEMPT_LAZY : (u64)CAKE_KICK_PREEMPT;
}

/* High word of the 128-bit @x * @y, from 32-bit limbs. */
static __noinline u64 cake_mul_hi(u64 x, u64 y)
{
	u64 xl = (u32)x, xh = x >> 32, yl = (u32)y, yh = y >> 32;
	u64 lh = xl * yh, hl = xh * yl, mid;

	/* Opaque cross terms: LLVM folds the limbs into a 128-bit multiply, a libcall BPF lacks. */
	barrier_var(lh);
	barrier_var(hl);
	mid = ((xl * yl) >> 32) + (u32)lh + (u32)hl;
	return xh * yh + (lh >> 32) + (hl >> 32) + (mid >> 32);
}

/* Cold: the exact 128-bit compare. */
static __noinline bool cake_cross_gt_wide(u64 a, u64 n, u64 b, u64 m)
{
	u64 lo_gt = (a * n) > (b * m);
	u64 ha, hb;

	barrier_var(lo_gt);
	ha = cake_mul_hi(a, n);
	hb = cake_mul_hi(b, m);
	if (ha == hb)
		return lo_gt != 0;
	barrier_var(ha);
	return ha > hb;
}

/* @a * @n > @b * @m; a long-lived busy thread's products pass u64: those take the wide form. */
static __always_inline bool cake_cross_gt(u64 a, u64 n, u64 b, u64 m)
{
	if (likely(!((a | b | n | m) >> 32)))
		return a * n > b * m;
	return cake_cross_gt_wide(a, n, b, m);
}

/* Waits longer than it runs? Mean wait vs mean burst, cross-multiplied; not a tuning. */
static __noinline bool cake_starved(const struct task_struct *p)
{
	u64 wait = p->sched_info.run_delay >> CAKE_RATIO_SHIFT;
	u64 run = p->se.sum_exec_runtime >> CAKE_RATIO_SHIFT;

	if (!run)
		return false;
	return cake_cross_gt(wait, p->nvcsw | 1, run, p->sched_info.pcount | 1);
}

/* Cold 1-arg wide starvation-turn check so caller keeps zero ratio temps live across the call. */
static __noinline bool cake_starved_turn_wide(const struct task_struct *p __arg_trusted)
{
	u64 runtime = p->se.sum_exec_runtime;
	u64 run = runtime >> CAKE_RATIO_SHIFT;
	u64 wait = p->sched_info.run_delay >> CAKE_RATIO_SHIFT;

	return cake_cross_gt_wide(wait, p->nvcsw | 1, run << 1, p->sched_info.pcount | 1);
}

/* Waits longer than its own slice? cake_starved has no dead zone; relocation pays past one turn. */
static __always_inline bool cake_starved_turn(const struct task_struct *p)
{
	u64 wait = p->sched_info.run_delay >> CAKE_RATIO_SHIFT;
	u64 run = p->se.sum_exec_runtime >> CAKE_RATIO_SHIFT;
	u64 n, m;

	if (!run)
		return false;
	n = p->nvcsw | 1;
	m = p->sched_info.pcount | 1;
	if (likely(!((wait | (run << 1) | n | m) >> 32)))
		return wait * n > (run << 1) * m;
	return cake_starved_turn_wide(p);
}

_Static_assert(sizeof(struct cake_run_slot) == STATE_SLOT_BYTES,
	       "cake_run_slot must preserve cache-isolation stride");
_Static_assert(__builtin_offsetof(struct cake_run_slot, qgen) == 64,
	       "hot run_slot fields must fit in first 64-byte cache line");

struct cake_state {
	/* Global vtime frontier: raised by ops.running within a wall-rate band. */
	struct cake_frontier_slot frontier;
	/* "DSQ[i] may be stealable" for thieves: cleared on last-task steal, healed by owner. */
	u64 smask[QMASK_WORDS] __attribute__((aligned(STATE_SLOT_BYTES)));
	/* One line per pool: a both-empty dispatch reads token, mark and serve stamp together. */
	struct cake_llc_slot pool[MAX_LLCS];
	/* Run accounting: stamp read remotely; sum owner-only, stopping reads no clock. */
	struct cake_run_slot run[MAX_CPUS];
	/* One pool offer for a claimed idle CPU's next dispatch: source pool + 1; 0 none. */
	struct cake_slot remote_pool[CPU_WORD_BITS];
};

_Static_assert(sizeof(((struct cake_state *)0)->smask) <= STATE_SLOT_BYTES,
	       "smask must fit one cache-isolation slot");

static struct cake_state cake __attribute__((used, aligned(STATE_SLOT_BYTES))) = {};

/* The retake's occupant read and gate count; its own frame: inline, the count spills prev_cpu. */
static __noinline struct task_struct *cake_cpu_curr_retake(s32 cpu)
{
	cake_tried_inc((u32)cpu, CAKE_TRIED_RETAKE);
	return cake_cpu_curr(cpu);
}

static __always_inline void cake_smark_set(u32 cpu)
{
	u64 bit;
	u32 wi;

	cpu &= MAX_CPUS - 1;
	bit = 1ULL << cpu;
	wi = cake_one_word ? 0 : (cpu >> 6);
	if (!(READ_ONCE(cake.smask[wi]) & bit))
		__atomic_fetch_or(&cake.smask[wi], bit, __ATOMIC_RELAXED);
}

static __always_inline void cake_smark_clear(u32 cpu)
{
	u64 bit;
	u32 wi;

	cpu &= MAX_CPUS - 1;
	bit = 1ULL << cpu;
	wi = cake_one_word ? 0 : (cpu >> 6);
	if (READ_ONCE(cake.smask[wi]) & bit)
		__atomic_fetch_and(&cake.smask[wi], ~bit, __ATOMIC_RELAXED);
}

static __always_inline bool cake_smark_test(u32 cpu)
{
	u32 wi;

	cpu &= MAX_CPUS - 1;
	wi = cake_one_word ? 0 : (cpu >> 6);
	return READ_ONCE(cake.smask[wi]) & (1ULL << cpu);
}

/* Outlined probe path so hot inline qmark updates keep zero timer spills. */
static __noinline void cake_qmark_set_probe(u32 cpu, bool stealable)
{
	if (!cake.run[cpu].qmarked) {
		cake_stat_inc_cold(CAKE_SITE_QMARK_SET);
		WRITE_ONCE(cake.run[cpu].qmarked, 1);
	} else {
		cake_stat_inc_cold(CAKE_SITE_QMARK_SET_SKIP);
	}
	if (stealable)
		cake_smark_set(cpu);
}

static __noinline void cake_qmark_clear_probe(u32 cpu)
{
	if (cake.run[cpu].qmarked) {
		cake_stat_inc_cold(CAKE_SITE_QMARK_CLR);
		WRITE_ONCE(cake.run[cpu].qmarked, 0);
	} else {
		cake_stat_inc_cold(CAKE_SITE_QMARK_CLR_SKIP);
	}
	cake_smark_clear(cpu);
}

/* Owner-serialized under rq_lock: local qmarked write (0 atomics); smask gated by @stealable. */
static __always_inline void cake_qmark_mark(u32 cpu, bool stealable)
{
	cpu &= MAX_CPUS - 1;
	WRITE_ONCE(cake.run[cpu].qgen, cake.run[cpu].qgen + 1);
	barrier();
	if (unlikely(cake_tog_probe)) {
		cake_qmark_set_probe(cpu, stealable);
		return;
	}
	if (!cake.run[cpu].qmarked)
		WRITE_ONCE(cake.run[cpu].qmarked, 1);
	if (stealable)
		cake_smark_set(cpu);
}

static __always_inline void cake_qmark_clear(u32 cpu)
{
	cpu &= MAX_CPUS - 1;
	if (unlikely(cake_tog_probe)) {
		cake_qmark_clear_probe(cpu);
		return;
	}
	if (cake.run[cpu].qmarked)
		WRITE_ONCE(cake.run[cpu].qmarked, 0);
	cake_smark_clear(cpu);
}

static __always_inline bool cake_qmark_test(u32 cpu)
{
	return READ_ONCE(cake.run[cpu & (MAX_CPUS - 1)].qmarked) != 0;
}

/* Republish from a peek. __noinline: inline, LLVM hoists the address over it and spills cpu. */
static __noinline void cake_qmark_publish(u32 cpu, bool queued)
{
	if (queued)
		cake_qmark_mark(cpu, true);
	else
		cake_qmark_clear(cpu);
}

/* Foreign rescue skips pools with a clear mark: set after the insert (cake_wake_mark_retire). */
static __always_inline void cake_wake_mark_set(u32 llc)
{
	u32 l = llc & (MAX_LLCS - 1);

	if (!cake_multi_llc() || CAKE_LOAD_ACQ(&cake.pool[l].mark))
		return;
	if (!__atomic_exchange_n(&cake.pool[l].mark, 1, __ATOMIC_SEQ_CST))
		cake_stat_inc(CAKE_SITE_WAKE_MARK_ST);
}

static __always_inline void cake_pool_pending_inc(u32 llc)
{
	struct cake_llc_slot *ps = &cake.pool[llc & (MAX_LLCS - 1)];

	/* Before the idle word read: the barrier pairs with cake_own_idle_set's. */
	CAKE_RMW_FULL(add, &ps->counts, CAKE_POOL_PEND_ONE | 1ULL);
}

/* Contended claim retry: out-of-line so hot dispatch frames carry no CAS loop. */
static __noinline bool cake_pool_claim_slow(u64 *w, u64 c)
{
	u32 tries;

	for (tries = 0; tries < 15; tries++) {
		u64 prev;

		if (!(u32)c)
			return false;
		prev = __sync_val_compare_and_swap(w, c, c - 1);
		if (prev == c)
			return true;
		c = prev;
	}
	return false;
}

/* Claim an insert before the move: CAS on the packed word never borrows from pending. */
__noinline bool cake_pool_claim(u32 llc)
{
	u64 *w = &cake.pool[llc & (MAX_LLCS - 1)].counts;
	u64 c = READ_ONCE(*w);
	u64 prev;

	if (unlikely(!(u32)c))
		return false;
	prev = __sync_val_compare_and_swap(w, c, c - 1);
	if (likely(prev == c))
		return true;
	return cake_pool_claim_slow(w, prev);
}

static __noinline bool cake_wake_starved(u32 llc);

/* Bounded recovery: drain a visible pool task only past the 24 ms starvation wall. */
static __noinline bool cake_pool_serve_recover(u64 pool, s32 cpu, s32 depth)
{
	return cake_wake_starved((u32)(pool - LLC_WAKE_DSQ_BASE)) &&
	       cake_move_to_local(pool, cpu, depth);
}

/* Restore the claimed credit and republish the multi-LLC rescue mark on a lost move. */
static __noinline bool cake_pool_serve_rollback(u32 llc)
{
	CAKE_RMW_FULL(add, &cake.pool[llc & (MAX_LLCS - 1)].counts, 1ULL);
	cake_wake_mark_set(llc);
	return false;
}

static __always_inline bool cake_pool_serve_claimed(bool claimed, u32 llc,
						    s32 cpu, s32 depth)
{
	u64 pool = LLC_WAKE_DSQ_BASE + (llc & (MAX_LLCS - 1));

	if (unlikely(!claimed))
		return unlikely(depth > 0) && cake_pool_serve_recover(pool, cpu, depth);
	if (cake_move_to_local(pool, cpu, depth))
		return true;
	return cake_pool_serve_rollback(llc);
}

/* A claimed serve; a move that takes nothing gives the claim back. */
static __always_inline bool cake_pool_serve(u64 pool, u32 llc, s32 cpu, s32 depth)
{
	if (unlikely(!cake_pool_claim(llc)))
		return unlikely(depth > 0) && cake_pool_serve_recover(pool, cpu, depth);
	if (cake_move_to_local(pool, cpu, depth))
		return true;
	return cake_pool_serve_rollback(llc);
}

/* Rare heal when unserved exceeds pending: clamp lo32 to max(pending, 0), keep hi32. */
static __noinline u64 cake_pool_unserved_heal(struct cake_llc_slot *ps, u64 c)
{
	s32 pend = (s32)(c >> CAKE_POOL_PEND_SHIFT);
	u32 keep = pend > 0 ? (u32)pend : 0;
	u64 target = (c & ~(u64)CAKE_POOL_UNSERVED_MASK) | keep;
	u64 prev = __sync_val_compare_and_swap(&ps->counts, c, target);

	if (prev == c) {
		cake_stat_inc(CAKE_SITE_PEND_HEAL);
		return keep;
	}
	return (u32)prev;
}

/* Inserts in flight; zero-credit fast path is one 64-bit load and 32-bit zero test. */
static __always_inline u32 cake_pool_unserved(u32 llc)
{
	struct cake_llc_slot *ps = &cake.pool[llc & (MAX_LLCS - 1)];
	u64 c = CAKE_LOAD_ACQ(&ps->counts);
	u32 u = (u32)c;
	s32 pend;

	if (likely(!u))
		return 0;
	pend = (s32)(c >> CAKE_POOL_PEND_SHIFT);
	if (unlikely(pend <= 0 || u > (u32)pend))
		return (u32)cake_pool_unserved_heal(ps, c);
	return u;
}

static __always_inline void cake_pool_pending_dec(u32 llc)
{
	__atomic_fetch_sub(&cake.pool[llc & (MAX_LLCS - 1)].counts,
			   CAKE_POOL_PEND_ONE, __ATOMIC_RELAXED);
}

/* The low bits are a fast hint for the token held in task storage. */
static __always_inline u64 cake_pool_tag(u64 slice, u32 llc)
{
	return (slice & ~(u64)CAKE_POOL_TAG_MASK) | ((llc & (MAX_LLCS - 1)) + 1);
}

_Static_assert(!(CAKE_FLAT_SLICE_NS & CAKE_SLICE_TAG_MASK) &&
	       !(CAKE_POOL_TAG_MASK & CAKE_HORIZON_TAG) &&
	       (CAKE_POOL_TAG_MASK | CAKE_HORIZON_TAG) == CAKE_SLICE_TAG_MASK,
	       "flat slice must leave tag bits clear and pool/horizon tags must be disjoint");

static __always_inline s32 cake_pool_pending_nr(u32 llc)
{
	u64 c = READ_ONCE(cake.pool[llc & (MAX_LLCS - 1)].counts);

	return (s32)((s64)c >> CAKE_POOL_PEND_SHIFT);
}

static __always_inline bool cake_pool_pending(u32 llc)
{
	return cake_pool_pending_nr(llc) > 0;
}

/* Loader-filled SMT map; -1 means the CPU has no online sibling. */
const volatile s32 cpu_sibling[MAX_CPUS];

/* Out-of-line irregular SMT sibling expansion; global so callers verify it once. */
__noinline u64 cake_smt_expand_walk(u64 seats)
{
	u64 cores = seats;
	u32 i;

	for (i = 0; i < CPU_WORD_BITS && seats; i++) {
		u32 c = cake_ctz64(seats);

		barrier_var(c);
		cores |= cake_core_mates[c & (CPU_WORD_BITS - 1)];
		seats &= seats - 1;
	}
	return cores;
}

/* Expand a CPU set through the SMT map: a preference, never a reservation. */
static __always_inline u64 cake_smt_expand(u64 seats)
{
	u32 shift = cake_smt_shift;

	/* Skip loads/shifts when empty or no-SMT; identity on empty set. */
	if (!seats || !shift)
		return seats;
	if (shift < CPU_WORD_BITS) {
		u64 left = cake_smt_left, right = cake_smt_right;

		return seats | ((seats & left) << shift) | ((seats & right) >> shift);
	}
	return cake_smt_expand_walk(seats);
}

/* Event-driven chronic IRQ sink state; swept by one global non-pinned 250 ms timer. */
u64 cpu_irq_hot_count;
u64 cake_irq_win_jiffies;

extern const struct kernel_cpustat kernel_cpustat __ksym __weak;

struct cake_irq_timer {
	struct bpf_timer timer;
};

struct {
	__uint(type, BPF_MAP_TYPE_ARRAY);
	__type(key, u32);
	__type(value, struct cake_irq_timer);
	__uint(max_entries, 1);
} cake_irq_timers SEC(".maps");

enum {
	CAKE_IRQ_WIN_MIN_NS	= 250 * NSEC_PER_MSEC,
	CAKE_IRQ_RECHECK_NS	= 250 * NSEC_PER_MSEC,
	CAKE_IRQ_ON_SHIFT	= 5,	/* > 1/32 (~3.12 %) IRQ+softirq share flags a sink */
	CAKE_IRQ_OFF_SHIFT	= 6,	/* <= 1/64 (~1.56 %) clears it */
};

/* Cold per-CPU 4 Hz kernel_cpustat sample state (swept by global timer only). */
struct cake_irq_slot {
	u64 irq_ns;
	u64 sample_jiffies;
};
u8 cake_irq_timers_ready = 0;
struct cake_irq_slot cake_irq_live[MAX_CPUS] __attribute__((aligned(64))) = {};

static __always_inline bool cake_cpu_irq_hot(u32 c)
{
	return cpu_irq_hot_words[(c & (MAX_CPUS - 1)) >> 6] & (1ULL << (c & 63));
}

/* Reconcile the one-word core mask from hot_words[0] until the source word settles. */
static __always_inline void cake_irq_hot_cores_sync(void)
{
	u32 pass;

	for (pass = 0; pass < 8; pass++) {
		u64 w = READ_ONCE(cpu_irq_hot_words[0]);
		u64 cores = cake_smt_expand(w);

		__atomic_exchange_n(&cpu_irq_hot_cores, cores, __ATOMIC_SEQ_CST);
		if (READ_ONCE(cpu_irq_hot_words[0]) == w)
			break;
	}
}

static __noinline s32 cake_irq_hot_set_wide(u32 c, u32 hot)
{
	u32 wi = (c >> 6) & (QMASK_WORDS - 1);
	u64 bit = 1ULL << (c & 63);
	u32 tries;

	barrier_var(wi);
	wi &= QMASK_WORDS - 1;
	if (hot) {
		u64 prev;

		if (READ_ONCE(cpu_irq_hot_words[wi]) & bit)
			return 1;
		if (nr_cpu_online3) {
			u64 cnt = READ_ONCE(cpu_irq_hot_count);
			bool reserved = false;

			for (tries = 0; tries < 8; tries++) {
				u64 seen;

				if ((cnt + 1) * 6 >= nr_cpu_online3)
					return 0;
				seen = __sync_val_compare_and_swap(&cpu_irq_hot_count,
								   cnt, cnt + 1);
				if (seen == cnt) {
					reserved = true;
					break;
				}
				cnt = seen;
			}
			if (!reserved)
				return 0;
		}
		prev = __atomic_fetch_or(&cpu_irq_hot_words[wi], bit, __ATOMIC_SEQ_CST);
		if ((prev & bit) && nr_cpu_online3)
			__atomic_fetch_sub(&cpu_irq_hot_count, 1, __ATOMIC_RELAXED);
		return 1;
	}
	{
		u64 prev = __atomic_fetch_and(&cpu_irq_hot_words[wi], ~bit, __ATOMIC_SEQ_CST);

		if ((prev & bit) && nr_cpu_online3)
			__atomic_fetch_sub(&cpu_irq_hot_count, 1, __ATOMIC_RELAXED);
		return 0;
	}
}

/* Global cold subprogram: returns 1 if @c is hot after update, 0 if clear or capped. */
__noinline s32 cake_irq_hot_set(u32 c, u32 hot)
{
	/* Separate from c < CPU_WORD_BITS so verifier DCEs the wide-host path on one-word hosts. */
	if (cake_one_word) {
		/* Pack c (0..5), hot!=0 (bit 6), need_sync (bit 7), tries (8..15) into ch. */
		u32 ch = (c & 63) | ((u32)(hot != 0) << 6);
		u64 cur;

		if (c >= CPU_WORD_BITS)
			return 0;
		cur = READ_ONCE(cpu_irq_hot_words[0]);
		barrier_var(ch);
		for (; ((ch >> 8) & 0xff) < 8; ch += 1U << 8) {
			u64 bit = 1ULL << (ch & 63);
			u64 next = (ch & 64U) ? (cur | bit) : (cur & ~bit);
			u64 seen;

			if (next == cur) {
				if ((ch & 64U) && !(READ_ONCE(cpu_irq_hot_cores) & bit))
					ch |= 128U;
				goto one_word_done;
			}
			barrier_var(ch);
			/* Strict minority of physical cores: expanded hot mask < 1/2 online CPUs. */
			if ((ch & 64U) && nr_cpu_online3 &&
			    cake_popcnt64(cake_smt_expand(next)) * 6 >= nr_cpu_online3)
				return 0;
			seen = __sync_val_compare_and_swap(&cpu_irq_hot_words[0], cur, next);
			if (seen == cur) {
				ch |= 128U;
				goto one_word_done;
			}
			cur = seen;
		}
		return 0;
one_word_done:
		if (ch & 128U)
			cake_irq_hot_cores_sync();
		return (s32)((ch >> 6) & 1U);
	}
	return cake_irq_hot_set_wide(c, hot);
}

/* Global non-pinned 250 ms sweep over kernel_cpustat; keeps irq_leave/softirq_leave ~78 B. */
static int cake_irq_timer_cb(void *map, u32 *key, struct cake_irq_timer *it)
{
	u64 j;
	int i;

	if (!READ_ONCE(cake_irq_timers_ready) || !bpf_ksym_exists(&kernel_cpustat) ||
	    !cake_irq_win_jiffies || !cake_tick_ns)
		return 0;
	j = bpf_jiffies64();
	bpf_for(i, 0, MAX_CPUS) {
		u32 c = (u32)i;
		struct cake_irq_slot *slot;
		const struct kernel_cpustat *kcs;
		u64 last, prev_ns, cur, win;
		s64 dj;

		if (c >= nr_cpu_span)
			break;
		kcs = bpf_per_cpu_ptr(&kernel_cpustat, c);
		if (!kcs)
			continue;
		cur = kcs->cpustat[CPUTIME_IRQ] + kcs->cpustat[CPUTIME_SOFTIRQ];
		slot = &cake_irq_live[c & (MAX_CPUS - 1)];
		last = READ_ONCE(slot->sample_jiffies);
		prev_ns = slot->irq_ns;
		slot->sample_jiffies = j;
		slot->irq_ns = cur;
		win = cake_irq_win_jiffies;
		dj = (s64)(j - last);
		if (last && (u64)dj - 1 < 32ULL * win && cur >= prev_ns) {
			u64 delta = cur - prev_ns;
			bool was_hot = cake_cpu_irq_hot(c);
			u32 shift = CAKE_IRQ_ON_SHIFT + (u32)was_hot;
			bool hot;

			_Static_assert(CAKE_IRQ_OFF_SHIFT == CAKE_IRQ_ON_SHIFT + 1,
				       "IRQ off shift must equal on shift + 1");
			hot = delta > (((u64)dj * cake_tick_ns) >> shift);
			if (hot)
				cake_irq_hot_set(c, 1);
			else if (was_hot)
				cake_irq_hot_set(c, 0);
		}
	}
	if (READ_ONCE(cake_irq_timers_ready)) {
		struct cake_irq_timer *t =
			bpf_map_lookup_elem(&cake_irq_timers, &cake_map_keys[0]);

		if (t)
			bpf_timer_start(&t->timer, CAKE_IRQ_RECHECK_NS, 0);
	}
	return 0;
}

/* Bad wake target: chronically loud IRQ sink (4 Hz kernel_cpustat + kernel signals). */
static __always_inline bool cake_cpu_irq_bad(s32 cpu)
{
	u32 c = (u32)cpu & (MAX_CPUS - 1);

	return cpu >= 0 && (cake_cpu_irq_hot(c) || cake_signal_irq_hot(c));
}

/* Three times the online CPU count of each CPU's LLC. */
const volatile u32 cpu_llc_online3[MAX_CPUS];
/* One-word host: affinity is one load of the task's own mask word. */
static __always_inline bool cake_allowed(const struct task_struct *p, s32 cpu)
{
	if (cake_one_word && (u32)cpu < CPU_WORD_BITS)
		return (p->cpus_ptr->bits[0] >> (u32)cpu) & 1;
	return bpf_cpumask_test_cpu(cpu, p->cpus_ptr);
}

/* Out-of-line affinity check for loops where inline cake_one_word LICM hoists a 5th reg. */
static __noinline bool cake_allowed_fn(const struct task_struct *p __arg_trusted, s32 cpu)
{
	return cake_allowed(p, cpu);
}

/* runnable_at is an unsigned long in kernel jiffies, including on 32-bit kernels. */
static __always_inline bool cake_head_delayed(u64 runnable_at)
{
	u64 limit = cake_watchdog_half_jiffies;
	u64 elapsed;

	if (!limit)
		return false;
	elapsed = bpf_jiffies64() - runnable_at;
	if (bpf_core_field_size(((struct task_struct *)0)->scx.runnable_at) == 4)
		return (s32)elapsed >= (s32)limit;
	return (s64)elapsed >= (s64)limit;
}

/* Verify the bounded walk once, independently of the steal ring's CPU loop. */
__noinline s32 cake_move_deep(u64 dsq_id, s32 cpu)
{
	struct task_struct *p;
	/* Pack head pid (32..63), scanned (24..31), dsq_id (12..23), cpu (0..11) in one reg. */
	u64 cs = ((dsq_id & 0xfffULL) << 12) | ((u64)(u32)cpu & 0xfffULL);
	u64 did;

	barrier_var(cs);
	bpf_for_each(scx_dsq, p, dsq_id, 0) {
		s32 c = (s32)(cs & 0xfffULL);

		if (cake_allowed_fn(p, c) &&
		    (c == (s32)p->thread_info.cpu || !is_migration_disabled(p))) {
			if (scx_bpf_dsq_move(BPF_FOR_EACH_ITER, p,
					     CAKE_DSQ_LOCAL_ON | (u32)(cs & 0xfffULL), 0))
				return true;
		}
		if (!((cs >> 24) & 0xffULL))
			cs |= (u64)(u32)p->pid << 32;
		cs += 1ULL << 24;
		barrier_var(cs);
		if (((cs >> 24) & 0xffULL) == CAKE_DSQ_SCAN_MAX)
			break;
	}

	if (((cs >> 24) & 0xffULL) != CAKE_DSQ_SCAN_MAX || !cake_watchdog_half_jiffies)
		return false;
	did = (cs >> 12) & 0xfffULL;
	/* The owner may have drained the head while we examined the prefix. */
	p = cake_dsq_peek(did);
	if (p && (u32)p->pid == (u32)(cs >> 32) && cake_head_delayed(p->scx.runnable_at) &&
	    cake_nrq((cs >> 12) & 0xfffULL) >= CAKE_DSQ_SCAN_DEPTH)
		cake_bpf_exit(0, "deep DSQ %llu: CPU %d cannot serve prefix, head pid %d",
			      (cs >> 12) & 0xfffULL, (s32)(cs & 0xfffULL),
			      (s32)(u32)(cs >> 32));
	return false;
}

/* Loader-sorted: same CCD, same cache tier, then the rest; live only with multiple CCDs in span. */
const volatile u16 cpu_steal_order[STEAL_SPAN * STEAL_SPAN];
/* Physical domain identity survives pool collapse, for every CPU; 0xffff: topology unknown. */
const volatile u16 cpu_llc_domain[MAX_CPUS];

static __always_inline u64 cake_pool_dsq(u32 llc)
{
	return (u64)LLC_WAKE_DSQ_BASE + (llc & (MAX_LLCS - 1));
}

/* Physical locality, independent of the pool layout. */
static __always_inline bool cake_cross_llc(s32 from, s32 to)
{
	u32 a = (u32)from, b = (u32)to;
	u16 da, db;

	if (a >= MAX_CPUS || b >= MAX_CPUS)
		return false;
	/* LLVM may merge the bounds into (a | b), which the verifier cannot carry back. */
	barrier_var(a);
	barrier_var(b);
	da = cpu_llc_domain[a & (MAX_CPUS - 1)];
	db = cpu_llc_domain[b & (MAX_CPUS - 1)];
	return da != 0xffff && db != 0xffff && da != db;
}

/* PROBE: count a cross-die placement at @site; called only under the toggle. */
static __noinline void cake_probe_x(u32 site, s32 from, s32 to)
{
	if (cake_cross_llc(from, to))
		cake_stat_inc(site);
}

#define CAKE_RECIP_RUNTIME_FAST_MAX (~0ULL / (u64)MAX_RECIP_WEIGHT)

/* Cold: only a runtime past CAKE_RECIP_RUNTIME_FAST_MAX reaches the split. */
static __noinline u64 cake_scale_vtime_slow(u64 base, u64 runtime, u64 reciprocal)
{
	return base + (runtime >> RECIP_SHIFT) * reciprocal +
	       ((runtime & RECIP_MASK) * reciprocal >> RECIP_SHIFT);
}

/* @base + @runtime scaled by the reciprocal; @base folds in so it need not live across the call. */
static __always_inline u64 cake_scale_vtime_add(u64 base, u64 runtime, u32 idx)
{
	u64 reciprocal = cake_weight_tbl[idx & RECIP_INDEX_MASK].recip;

	/* Every ordinary slice fits the single multiply. */
	if (runtime <= CAKE_RECIP_RUNTIME_FAST_MAX)
		return base + ((runtime * reciprocal) >> RECIP_SHIFT);

	return cake_scale_vtime_slow(base, runtime, reciprocal);
}

/* min(@v, @hi) for vtimes, branchless and wrap-safe. */
static __always_inline u64 cake_vtime_ceil(u64 v, u64 hi)
{
	return hi - cake_delta_clamp(hi - v);
}

_Static_assert(((u64)SLICE_NS + TICK_MAX_NS) * (u64)MAX_RECIP_WEIGHT < (~0ULL >> 1),
	       "the cap product fits u64");

/* Preserve the exact 40-level nice table while honoring SCHED_IDLE weight 3. */
static __always_inline u32 cake_recip_index(const struct task_struct *p)
{
	if (p->policy == SCHED_IDLE)
		return IDLE_RECIP_INDEX;
	return (u32)(p->static_prio - STATIC_PRIO_BASE);
}

/* Capacity-normalize elapsed run time on hybrid CPUs; 0 insns on homogeneous hosts. */
static __always_inline u64 cake_scale_cap(u64 dt, u32 cpu)
{
	if (cake_cap_tiers && cpu < CPU_WORD_BITS)
		dt = (dt * cpu_cap_scale[cpu & (CPU_WORD_BITS - 1)]) >> 10;
	return dt;
}

/* @curr's live vtime on @tcpu, 0 if none; @ran_out is wall run so far; @has_now skips clock read. */
static __always_inline u64 cake_occupant_live_of(struct task_struct *curr, s32 tcpu,
						 u64 now, bool has_now, u64 *ran_out)
{
	struct cake_run_slot *rs = &cake.run[(u32)tcpu & (MAX_CPUS - 1)];
	u64 cv, ran, stamp;
	u32 cidx;

	if (!curr)
		return 0;
	/* Not on the ext runqueue (RT, DL, idle, SCHED_FIFO with a stale dsq_vtime): no victim. */
	if (!((u32)curr->scx.flags & CAKE_TASK_QUEUED))
		return 0;
	cv = curr->scx.dsq_vtime;
	if (!cv)
		return 0;
	/* Writers' reverse: owner match proves vtime uncharged, stamp new; a tear under-prices. */
	barrier();
	if (rs->pid != (u64)(u32)curr->pid)
		return 0;
	barrier();	/* owner before stamp */
	cidx = cake_recip_index(curr);

	stamp = rs->stamp;
	ran = cake_delta_clamp((has_now ? now : cake_now_rq(CAKE_SITE_KT_OCCUPANT)) - stamp);
	*ran_out = ran;
	return cake_scale_vtime_add(cv, cake_scale_cap(ran, (u32)tcpu), cidx);
}

/* The pinned-wake form: applies the burst shield in its own frame so caller needs no &cran slot. */
static __noinline u64 cake_occupant_live_pinned(struct task_struct *p __arg_trusted, s32 tcpu)
{
	struct cake_run_slot *rs = &cake.run[(u32)tcpu & (MAX_CPUS - 1)];
	struct task_struct *curr = cake_cpu_curr(tcpu);
	u64 cv, stamp, ran, clive;
	u32 tc;

	if (!curr || !((u32)curr->scx.flags & CAKE_TASK_QUEUED))
		return 0;
	cv = curr->scx.dsq_vtime;
	if (!cv)
		return 0;
	barrier();
	if (rs->pid != (u64)(u32)curr->pid)
		return 0;
	barrier();
	tc = ((u32)tcpu & 0xffffU) | (cake_recip_index(curr) << 16);
	stamp = rs->stamp;
	barrier_var(tc);
	ran = cake_delta_clamp(cake_now_rq(CAKE_SITE_KT_OCCUPANT) - stamp);
	/* Shield a freshly scheduled occupant up to min(187.5us, wakee mean burst) via IMUL. */
	if (ran < ((u64)SLICE_NS >> PREEMPT_PROTECT_SHIFT)) {
		u64 n = p->nvcsw | 1;

		if (n <= (~0ULL / ((u64)SLICE_NS >> PREEMPT_PROTECT_SHIFT)) &&
		    (ran + 1) * n <= p->se.sum_exec_runtime)
			return 0;
	}
	clive = cake_scale_vtime_add(cv, cake_scale_cap(ran, tc & 0xffffU), tc >> 16);
	return clive;
}

/* Busy share samples per census; heavy saturation turns Tier-1 homes off. */
static u64 cake_home_census_t;
static u64 cake_home_owners;
static u64 cake_home_nice;
static u64 cake_home_heavy;
static u32 cake_home_heavy_census;
static u32 cake_home_census;
static u32 cake_home_busy_acc;
static u8 cake_home_win_n;

static __always_inline s32 cake_home_cpu(const struct task_struct *p)
{
	u64 v = cake_home[(u32)p->pid & (HOME_SLOTS - 1)];

	return (v >> 8) == (u64)(u32)p->pid ? (s32)(v & 0xff) - 1 : -1;
}

/* Wide hosts: idle mask addresses, for a one-load hot read. Own section: a kptr's map cannot be mmapped. */
static struct cpumask __kptr_untrusted *cake_mask_cpu SEC(".data.masks");
static struct cpumask __kptr_untrusted *cake_mask_smt SEC(".data.masks");

/* Single-LLC claimable idle word: touches only this LLC's 128 B slot (0 cross-CCD traffic). */
static __always_inline u64 cake_idle_word_llc(u32 llc)
{
	return CAKE_LOAD_ACQ(&cake_own_idle[llc & (MAX_LLCS - 1)].word);
}

/* Out-of-line multi-LLC idle-word union so single-LLC callers never unroll 16 loads. */
static __noinline u64 cake_idle_word_multi(void)
{
	u64 all = 0;
	u32 i;

#pragma clang loop unroll(disable)
	for (i = 0; i < MAX_LLCS; i++) {
		if (i >= nr_llcs)
			break;
		all |= CAKE_LOAD_ACQ(&cake_own_idle[i].word);
	}
	return all;
}

/* The claimable set across all LLCs: one load on single-LLC, union helper on multi-LLC. */
static __always_inline u64 cake_idle_word(void)
{
	struct cpumask *m;

	if (cake_one_word) {
		if (!cake_multi_llc())
			return CAKE_LOAD_ACQ(&cake_own_idle[0].word);
		return cake_idle_word_multi();
	}
	m = cake_mask_cpu;
	if (likely(m))
		return m->bits[0];
	return 0;
}

/* Irregular SMT numbering, or more than two threads a core: each idle thread asks its core. */
static __noinline u64 cake_own_cores_walk(u64 w)
{
	u64 rest = w, cores = w;
	u32 i;

	for (i = 0; i < CPU_WORD_BITS && rest; i++) {
		u64 c = cake_ctz64(rest);

		barrier_var(c);	/* keep the mask on the load's register */
		if (cake_core_mates[c & 63] & ~w)
			cores &= ~(1ULL << (c & 63));
		rest &= rest - 1;
	}
	return cores;
}

/* Whole idle cores of @w: a thread whose sibling is idle, or one with no sibling. */
static __always_inline u64 cake_own_cores(u64 w)
{
	u32 shift = cake_smt_shift;

	if (!shift)
		return w;
	if (shift < CPU_WORD_BITS) {
		u64 left = cake_smt_left, right = cake_smt_right;

		return w & (((w & left) << shift) | ((w & right) >> shift) |
			    ~(left | right));
	}
	return cake_own_cores_walk(w);
}

/* Whole idle cores from claimable bits: prevents simultaneous-claim SMT collisions. */
static __always_inline u64 cake_core_word(void)
{
	struct cpumask *m;

	if (cake_one_word)
		return cake_own_cores(cake_idle_word());
	m = cake_mask_smt;
	if (likely(m))
		return m->bits[0];
	return 0;
}

/* Wide-host home test: the sibling's occupant, so it misses an undispatched claim. */
static __always_inline bool cake_core_contended(s32 cpu)
{
	s32 sib = cpu_sibling[(u32)cpu & (MAX_CPUS - 1)];
	struct task_struct *curr;

	cake_stat_inc(CAKE_SITE_CORE_CONTENDED);
	if (sib < 0)
		return false;

	curr = cake_cpu_curr(sib);
	return curr && curr->pid;
}

static __always_inline u64 cake_deep_word_llc(u32 llc)
{
	if (!cake_deep_idle_mask)
		return 0;
	return READ_ONCE(cake_llc_cstate[cake_multi_llc() ? (llc & (MAX_LLCS - 1)) : 0].deep);
}

static __always_inline u64 cake_c2_word_llc(u32 llc)
{
	if (!cake_c2_idle_mask)
		return 0;
	return READ_ONCE(cake_llc_cstate[cake_multi_llc() ? (llc & (MAX_LLCS - 1)) : 0].c2);
}

static __always_inline u64 cake_seat_word_llc(u32 llc)
{
	return READ_ONCE(cake_seat_words[cake_multi_llc() ? (llc & (MAX_LLCS - 1)) : 0].word);
}

static __noinline u64 cake_seat_word_multi(void)
{
	u64 all = 0;
	u32 i;

#pragma clang loop unroll(disable)
	for (i = 0; i < MAX_LLCS; i++) {
		if (i >= nr_llcs)
			break;
		all |= READ_ONCE(cake_seat_words[i].word);
	}
	return all;
}

static __always_inline u64 cake_seat_word_all(void)
{
	if (!cake_multi_llc())
		return READ_ONCE(cake_seat_words[0].word);
	return cake_seat_word_multi();
}

/* Isolated per-CPU deep-idle state (128 B/CPU); keeps cpu_idle off cake_irq_live's pair. */
static struct cake_slot cake_idle_deep[CPU_WORD_BITS]
	__attribute__((aligned(STATE_SLOT_BYTES)));

/* One-word hosts with C2/C3 cpuidle states: entry state index, PWR_EVENT_EXIT on exit. */
SEC("tp_btf/cpu_idle")
int BPF_PROG(cake_cpu_idle, u32 state, u32 cpu_id)
{
	u32 c = cpu_id & (MAX_CPUS - 1);
	struct cake_cstate_slot *cs;
	u64 bit, prev;

	if (c >= CPU_WORD_BITS)
		return 0;
	barrier_var(c);
	c &= CPU_WORD_BITS - 1;
	prev = cake_idle_deep[c].word;
	cs = &cake_llc_cstate[cake_llc_of((s32)c)];
	bit = 1ULL << c;
	if (state == (u32)-1) {
		if (prev) {
			cake_idle_deep[c].word = 0;
			if (cake_c2_idle_mask && (prev & 1ULL) && (READ_ONCE(cs->c2) & bit))
				__atomic_fetch_and(&cs->c2, ~bit, __ATOMIC_RELAXED);
			if (cake_deep_idle_mask && (prev & 2ULL) && (READ_ONCE(cs->deep) & bit))
				__atomic_fetch_and(&cs->deep, ~bit, __ATOMIC_RELAXED);
		}
	} else if (state < CAKE_IDLE_STATES) {
		u64 next = ((u64)((cake_c2_idle_mask >> state) & 1U)) |
			   ((u64)((cake_deep_idle_mask >> state) & 1U) << 1);

		if (next != prev) {
			cake_idle_deep[c].word = next;
			if (cake_c2_idle_mask && ((next ^ prev) & 1ULL)) {
				if (next & 1ULL) {
					if (!(READ_ONCE(cs->c2) & bit))
						__atomic_fetch_or(&cs->c2, bit, __ATOMIC_RELAXED);
				} else if (READ_ONCE(cs->c2) & bit) {
					__atomic_fetch_and(&cs->c2, ~bit, __ATOMIC_RELAXED);
				}
			}
			if (cake_deep_idle_mask && ((next ^ prev) & 2ULL)) {
				if (next & 2ULL) {
					if (!(READ_ONCE(cs->deep) & bit))
						__atomic_fetch_or(&cs->deep, bit, __ATOMIC_RELAXED);
				} else if (READ_ONCE(cs->deep) & bit) {
					__atomic_fetch_and(&cs->deep, ~bit, __ATOMIC_RELAXED);
				}
			}
		}
	}
	return 0;
}

/* Not rodata: a one-bit tier the verifier can read splits every claim try per core. */
u64 cpu_perf_tier[CPU_WORD_BITS] SEC(".data.cake_ranks");

static __always_inline u64 cake_rank_tier(u64 w)
{
	u32 tiers = cake_rank_tiers;
	u32 i;

	if (tiers <= 1 || (w & ~cpu_perf_known))
		return w;
	for (i = 0; i < CPU_WORD_BITS; i++) {
		u64 best;

		if (i >= tiers)
			break;
		best = w & cpu_perf_tier[i];
		if (best)
			return best;
	}
	return w; /* newly online/unranked CPUs remain usable */
}

/* Serializes owner and reservation-bit transitions on this CPU; no helpers under the lock. */
struct cake_seat_lock {
	struct bpf_spin_lock lock;
	u8 pad[STATE_SLOT_BYTES - sizeof(struct bpf_spin_lock)];
};
struct {
	__uint(type, BPF_MAP_TYPE_ARRAY);
	__uint(max_entries, CPU_WORD_BITS);
	__type(key, u32);
	__type(value, struct cake_seat_lock);
} cake_seat_locks SEC(".maps");

enum { CAKE_SEAT_RELEASE, CAKE_SEAT_RUN, CAKE_SEAT_HOLD };

/* The mask follows the barrier, on the scaled register, or the verifier bounds it by MAX_CPUS. */
static __always_inline u64 cake_seat_pid(u32 cpu)
{
	u64 c = cpu;	/* a u32 here costs a zero-extend pair */

	barrier_var(c);
	return cake_seat[c & 63].pid;
}

/* Is @p the task the seat record of @cpu names? */
static __always_inline bool cake_seat_owner(u32 cpu, const struct task_struct *p)
{
	return cake_seat_pid(cpu) == (u64)(u32)p->pid;
}

/* Is @cpu a held seat? The CPU's own slot line, not the shared word every stage switch rewrites. */
static __always_inline bool cake_seat_held(u32 cpu)
{
	u64 c = cpu;

	barrier_var(c);	/* keep the mask on the load's register */
	return cake_seat[c & 63].held != 0;
}

/* Word RMWs relaxed: lock-prefixed or/and on per-LLC slot, screened by READ_ONCE. */
static __noinline u64 cake_seat_update(u32 ca, u32 pid)
{
	u32 cpu = ca & 0xffU;
	struct cake_seat_lock *lock;
	struct cake_seat_slot *ss;
	u64 cp, seq;

	if (!cake_one_word || cpu >= CPU_WORD_BITS)
		return 0;
	/* No lock on RUN: HOLD and RUN hold rq(cpu); RELEASE uses cake_seat_retire. */
	if ((ca >> 8) == CAKE_SEAT_RUN) {
		u64 c = cpu;
		u64 *sw, bit;

		barrier_var(c);	/* keep the mask on the store's register */
		c &= 63;
		cake_seat[c].held = 0;
		sw = &cake_seat_words[cake_llc_of((s32)c)].word;
		bit = 1ULL << c;
		if (READ_ONCE(*sw) & bit)
			__atomic_fetch_and(sw, ~bit, __ATOMIC_RELAXED);
		return 0;
	}
	cp = ((u64)pid << 32) | (cpu & 63U);
	barrier_var(cp);
	lock = bpf_map_lookup_elem(&cake_seat_locks, &cake_map_keys[(u32)cp & 63U]);
	if (!lock)
		return 0;
	bpf_spin_lock(&lock->lock);
	{
		u64 c = (u32)cp & 63U;
		u64 *sw, bit;

		barrier_var(c);	/* keep the bound on the index register past bpf_spin_lock */
		c &= 63;
		ss = &cake_seat[c];
		seq = ++ss->seq;
		ss->pid = (u32)(cp >> 32);
		ss->held = 1;
		sw = &cake_seat_words[cake_llc_of((s32)c)].word;
		bit = 1ULL << c;
		if (!(READ_ONCE(*sw) & bit))
			__atomic_fetch_or(sw, bit, __ATOMIC_RELAXED);
	}
	bpf_spin_unlock(&lock->lock);
	return seq;
}

/* Is @cpu a seat held by a task other than @p? Counts the leak at @site. */
static __always_inline bool cake_seat_blocks(s32 cpu, const struct task_struct *p,
					     u32 site)
{
	u32 c = (u32)cpu & (MAX_CPUS - 1);

	if (c >= CPU_WORD_BITS || !cake_seat_held(c) ||
	    cake_seat_owner(c, p))
		return false;
	cake_stat_inc(site);
	/* A rodata read, not a constant: folds the same, but a constant adds select_cpu spills. */
	return cake_one_word != 0;
}
/* Wide hosts: actual idle occupancy, never claim availability; the serial gate counts it. */
static u64 cake_idle_words[QMASK_WORDS] __attribute__((aligned(STATE_SLOT_BYTES)));
/* PROBE scratch: the pool head this CPU is about to take is from another die. */
static u8 cake_probe_pool_x[MAX_CPUS] __attribute__((aligned(STATE_SLOT_BYTES)));

/* Chronic IRQ preference on cores; keep the set when every choice is noisy. */
static __always_inline u64 cake_prefer_irq_clean(u64 word, u64 noisy)
{
	return cake_select_nz(word & ~noisy, word);
}

/* Every SMT thread of @cpu's physical core: one home or claim covers the whole core. */
static __always_inline u64 cake_home_core_bit(u32 cpu)
{
	u64 c = cpu;

	barrier_var(c);
	c &= CPU_WORD_BITS - 1;
	return (1ULL << c) | cake_core_mates[c];
}

/* Pack dense LLC id (bits 8..11) + rotation seed (bits 0..7); bit 12: prefer shallow idle. */
#define CAKE_ROT_DEEP (1U << 12)

static __always_inline u32 cake_rot_info(u32 llc, u32 seed)
{
	return ((llc & (MAX_LLCS - 1)) << 8) | (seed & 0xff);
}

/* Cold choices: capacity, whole core, shallow C1/C2 tiebreak, seat, IRQ, rank, rotated pick. */
static __noinline s32 cake_pick_cold(u64 w, u64 cores, u64 seats, u64 irq_hot, u32 rot_info)
{
	u64 best, hi;
	u32 seed, rot, shift;

	/* Capacity before anything: an idle little core is always a whole core. */
	if (cake_cap_tiers)
		w = cake_select_nz(w & cake_cap_word, w);
	/* Whole core, clean seats/IRQ/homes, then C1 before C2 before C3. */
	best = cake_select_nz(w & cores, w);
	best = cake_select_nz(best & ~seats, best);
	best = cake_prefer_irq_clean(best, irq_hot);
	if (!cake_home_crowded) {
		best = cake_select_nz(best & ~cake_home_cores, best);
		best = cake_select_nz(best & ~READ_ONCE(cake_home_owners), best);
	}
	if (rot_info & CAKE_ROT_DEEP) {
		u32 cl = (rot_info >> 8) & (MAX_LLCS - 1);

		if (cake_c2_idle_mask)
			best = cake_select_nz(best & ~cake_c2_word_llc(cl), best);
		if (cake_deep_idle_mask)
			best = cake_select_nz(best & ~cake_deep_word_llc(cl), best);
	}
	best = cake_rank_tier(best);

	/* Leaf function (caller mixes caller_cpu into rot_info once): 0s/0f across all callers. */
	seed = rot_info & 0xff;
	if (cake_cap_tiers && !(best & cake_cap_word)) {
		u32 r = cake_cap_e_rot;

		rot = (r & 0xff) + (seed & (r >> 8));
	} else {
		u32 r;

		if (cake_multi_llc()) {
			u32 l = (rot_info >> 8) & (MAX_LLCS - 1);

			barrier_var(l);
			l &= MAX_LLCS - 1;
			r = cake_llc_rot[l];
		} else {
			r = cake_llc_rot[0];
		}
		rot = (r & 0xff) + (seed & (r >> 8));
		shift = cake_smt_shift;
		if (shift && shift < CPU_WORD_BITS) {
			u64 left = best & cake_smt_left;

			if (left)
				best = left;
			else
				rot += shift;
		}
	}
	hi = best & (~0ULL << (rot & 63));
	return (s32)cake_ctz64(cake_select_nz(hi, best));
}

/* Drop @c from @w and its whole physical core from @cores after a failed claim. */
static __always_inline void cake_claim_drop(u64 *w, u64 *cores, u32 c)
{
	*w &= ~(1ULL << c);
	*cores &= ~cake_home_core_bit(c);
}

#define CAKE_CLAIM_DEEP (1U << 31)
#define CAKE_CLAIM_SNAP (1U << 30)
#define CAKE_CLAIM_SITE_MASK (~(CAKE_CLAIM_DEEP | CAKE_CLAIM_SNAP))

/* Up to cake_claim_tries ranked picks from @w, each claimed or dropped; -1: every claim lost. */
__noinline s32 cake_claim_ranked(u64 w, u64 cores, u64 seats, u32 site_flags, u32 rot_info)
{
	/* Pack site_flags (hi 32b), hit (bit 28), rot_info (16..27), c (8..15), i (0..7). */
	u64 si = ((u64)site_flags << 32) | ((u64)(rot_info & 0xfff) << 16);

	if (w && ((u32)(si >> 32) & CAKE_CLAIM_SNAP)) {
		if (cake_one_word) {
			u64 live = cake_multi_llc() ? cake_idle_word() : cake_idle_word_llc(0);

			w &= live;
			if (!w)
				return -1;
			cores = cake_own_cores(live) & w;
		} else {
			cores = cake_core_word() & w;
		}
		seats = cake_smt_expand(cake_seat_word_all());
	}
	barrier_var(si);
	if (w) {
		u32 s = ((u32)(si >> 16) + bpf_get_smp_processor_id()) & 0xff;

		si = (si & ~0xff0000ULL) | ((u64)s << 16);
	}
	barrier_var(si);
	for (; (si & 0xff) < cake_claim_tries && w; ) {
		u32 sf = (u32)(si >> 32);
		u32 ri = ((u32)(si >> 16) & 0xfff) |
			 ((sf & CAKE_CLAIM_DEEP) ? CAKE_ROT_DEEP : 0);
		s32 c = cake_pick_cold(w, cores, seats, READ_ONCE(cpu_irq_hot_cores), ri);

		si = ((si + 1) & ~0xff00ULL) | (((u64)(u32)c & 0x3f) << 8);
		barrier_var(si);
		if (cake_taci(c, (u32)(si >> 32) & CAKE_CLAIM_SITE_MASK)) {
			si |= 1ULL << 28;
			break;
		}
		cake_claim_drop(&w, &cores, (u32)(si >> 8));
		if (cake_one_word && w) {
			u64 live = cake_multi_llc() ? cake_idle_word() : cake_idle_word_llc(0);

			w &= live;
			cores &= live;
		}
		barrier_var(si);
	}
	return (si & (1ULL << 28)) ? (s32)((si >> 8) & 0x3f) : -1;
}

/* PROBE: the queue a placement used; the first five index the PL, H3 and H10 census rows. */
enum cake_place_kind {
	CAKE_PLACE_LOCAL,	/* select_cpu direct, own CPU */
	CAKE_PLACE_LOCAL_ON,	/* LOCAL_ON another CPU */
	CAKE_PLACE_CPUQ_WAKE,	/* a wake into a per-CPU DSQ */
	CAKE_PLACE_CPUQ_CONT,	/* a continuation into a per-CPU DSQ */
	CAKE_PLACE_POOL,	/* an LLC wake pool */
	CAKE_PLACE_SELF,	/* LOCAL_ON to the calling CPU */
	CAKE_PLACE_HOME_BUSY,	/* a home claim on a CPU that runs a task */
};
_Static_assert(CAKE_STAT_PL_GLOBAL - CAKE_STAT_PL_LOCAL == CAKE_PLACE_POOL &&
	       CAKE_STAT_H3_GLOBAL - CAKE_STAT_H3_LOCAL == CAKE_PLACE_POOL &&
	       CAKE_STAT_H10_GLOBAL - CAKE_STAT_H10_LOCAL == CAKE_PLACE_POOL,
	       "census rows follow cake_place_kind");

/* PROBE hold attribution -- not for scoring. */
struct cake_probe_tag {
	u64 place_ns;
	u32 kind;
	u32 target;		/* dsq id low bits (cpu) */
	u32 caller;		/* placing CPU */
	u32 waker_pid;
	u64 seats, core_free, idle_word;
};

/* PROBE black box: the placement context of the last waits > 10 ms. */
struct cake_bb_rec {
	u64 wait_ns, place_ns, seats, core_free, idle_word;
	u32 pid, kind, target, caller, waker_pid, ran_on;
	char comm[16];
};
struct cake_bb_rec cake_blackbox[4];
u32 cake_blackbox_n;

struct {
	__uint(type, BPF_MAP_TYPE_TASK_STORAGE);
	__uint(map_flags, BPF_F_NO_PREALLOC);
	__type(key, int);
	__type(value, struct cake_probe_tag);
} cake_probe_tags SEC(".maps");

/* Slot-aligned: unaligned it false-shared cake_seat_words' line under probe=1. */
static u32 cake_probe_busy_flag[MAX_CPUS] __attribute__((aligned(STATE_SLOT_BYTES)));

static __noinline void cake_probe_place(struct task_struct *p, u64 dsq_id,
					u64 enq_flags, s32 target_cpu)
{
	struct cake_probe_tag *t;
	u32 target = target_cpu >= 0 ?
		     ((u32)target_cpu & (MAX_CPUS - 1)) :
		     ((u32)dsq_id & (MAX_CPUS - 1));
	u32 kind, info, me;

	if (!(dsq_id & CAKE_DSQ_LOCAL_ON) && dsq_id >= (u64)LLC_WAKE_DSQ_BASE &&
	    dsq_id < (u64)LLC_WAKE_DSQ_BASE + MAX_LLCS)
		info = CAKE_PLACE_POOL;
	else if ((dsq_id & CAKE_DSQ_LOCAL_ON) ||
		 (dsq_id == CAKE_DSQ_LOCAL && target_cpu >= 0))
		info = CAKE_PLACE_LOCAL_ON | (1U << 15);
	else if (dsq_id == CAKE_DSQ_LOCAL)
		info = CAKE_PLACE_LOCAL;
	else
		info = ((u32)enq_flags & CAKE_ENQ_WAKEUP) ?
		       CAKE_PLACE_CPUQ_WAKE : CAKE_PLACE_CPUQ_CONT;
	info |= target << 16;
	barrier_var(info);
	t = bpf_task_storage_get(&cake_probe_tags, p, 0, 0);
	if (!t)
		return;
	me = bpf_get_smp_processor_id() & (MAX_CPUS - 1);
	t->target = info >> 16;
	t->caller = me;
	kind = info & 0xffU;
	if ((info & (1U << 15)) && (info >> 16) == me)
		kind = CAKE_PLACE_SELF;
	if (cake_probe_busy_flag[me]) {
		kind = CAKE_PLACE_HOME_BUSY;
		cake_probe_busy_flag[me] = 0;
	}
	t->kind = kind;
	info = kind;
	barrier_var(info);
	cake_stat_bump(CAKE_SITE_KT);
	cake_stat_bump(CAKE_SITE_KT_PROBE);
	t->place_ns = scx_bpf_now();
	{
		struct task_struct *w = bpf_get_current_task_btf();

		t->waker_pid = w ? (u32)w->pid : 0;
	}
	{
		u64 idle_w = cake_idle_word();

		t->seats = cake_seat_word_all();
		t->core_free = cake_one_word ? cake_own_cores(idle_w) : cake_core_word();
		t->idle_word = idle_w;
	}
	if (info == CAKE_PLACE_HOME_BUSY)
		return;
	cake_stat_bump(info == CAKE_PLACE_SELF ? CAKE_STAT_PL_SELF : CAKE_STAT_PL_LOCAL + info);
}

/* Grant @hc still holds on @tcpu: CAKE_GRANT_VACANT if mid-switch or torn, else what is left. */
#define CAKE_GRANT_VACANT (~0ULL)

static __always_inline u64 cake_grant_left(struct task_struct *hc, s32 tcpu)
{
	struct cake_run_slot *rs = &cake.run[(u32)tcpu & (MAX_CPUS - 1)];
	u64 ran;

	if (rs->pid != (u64)(u32)hc->pid)
		return CAKE_GRANT_VACANT;
	barrier();	/* owner before stamp */
	ran = cake_delta_clamp(cake_now_rq(CAKE_SITE_KT_OCCUPANT) - rs->stamp);
	return cake_delta_clamp(rs->grant - ran);
}

/* PROBE: the occupant's remaining grant, in tick bands, behind a pooled wake. */
static __noinline void cake_probe_grant(struct task_struct *hc, s32 tcpu)
{
	u64 rem = cake_grant_left(hc, tcpu);

	if (rem == CAKE_GRANT_VACANT)
		cake_stat_inc_cold(CAKE_SITE_GRANT_VACANT);
	else if (!rem)
		cake_stat_inc_cold(CAKE_SITE_GRANT_EXPIRED);
	else
		cake_stat_inc_cold(cake_tick_ns && rem < cake_tick_ns ?
				   CAKE_SITE_GRANT_LT_TICK : CAKE_SITE_GRANT_GE_TICK);
}

/* PROBE (hold attribution): charge the placement-to-run wait to its queue kind; log long waits. */
static __noinline void cake_probe_run(struct task_struct *p)
{
	/* Running's clock, from the slot it stamped before this call. */
	u64 now = cake.run[(u32)p->thread_info.cpu & (MAX_CPUS - 1)].stamp;
	struct cake_probe_tag *t;
	u64 wait;

	t = bpf_task_storage_get(&cake_probe_tags, p, 0, 0);
	if (!t || !t->place_ns)
		return;
	wait = time_delta(now, t->place_ns);
	if (wait > 10 * NSEC_PER_MSEC) {
		/* Not relaxed: LLVM 20 to 23 drop the fetch of a relaxed add. */
		u32 i = __sync_fetch_and_add(&cake_blackbox_n, 1) & 3;
		struct cake_bb_rec *b = &cake_blackbox[i];

		b->wait_ns = wait; b->place_ns = t->place_ns; b->seats = t->seats;
		b->core_free = t->core_free;
		b->idle_word = t->idle_word; b->pid = (u32)p->pid; b->kind = t->kind;
		b->target = t->target; b->caller = t->caller; b->waker_pid = t->waker_pid;
		b->ran_on = (u32)p->thread_info.cpu;
		__builtin_memcpy(b->comm, p->comm, 16);
	}
	t->place_ns = 0;
	if (wait > 300 * NSEC_PER_USEC)
		cake_stat_bump(t->kind == CAKE_PLACE_HOME_BUSY ? CAKE_STAT_H3_HOME_BUSY :
			       t->kind == CAKE_PLACE_SELF ? CAKE_STAT_H3_SELF :
			       CAKE_STAT_H3_LOCAL + (t->kind & 7));
	if (wait > 1000 * NSEC_PER_USEC && t->kind != CAKE_PLACE_HOME_BUSY)
		cake_stat_bump(t->kind == CAKE_PLACE_SELF ? CAKE_STAT_H10_SELF :
			       CAKE_STAT_H10_LOCAL + (t->kind & 7));
}

/* Task storage follows the task across kernel refills of its slice. */
struct cake_groove {
	u16 seat_cpu; /* owned CPU + 1, including retained retake identity */
	u16 pool_tag; /* LLC + 1 while this task owns a pending token */
	u32 seat_pid; /* identity used at acquisition; nonleader exec changes pid */
	u64 seat_seq; /* release only this acquisition, including after PID reuse */
	u64 win_t;    /* share window start */
	u64 win_exec; /* sum_exec_runtime at the window start */
};

_Static_assert((SEAT_HOLDER_SLOTS & (SEAT_HOLDER_SLOTS - 1)) == 0,
	       "the holder census indexes by a pid mask");

static __always_inline u32 *cake_seat_holder(u32 pid)
{
	return &cake_seat_holders[pid & (SEAT_HOLDER_SLOTS - 1)];
}

/* A task's callbacks serialize its storage; seat replacement elsewhere is not, hence the lock. */
static __noinline void cake_seat_retire(struct cake_groove *gr, u32 pid,
					u32 keep_cpu_plus_one)
{
	struct cake_seat_lock *lock;
	struct cake_seat_slot *ss;
	u32 c, spid;
	u64 bit;

	if (!cake_one_word || !gr || !gr->seat_cpu ||
	    (gr->seat_cpu == keep_cpu_plus_one && gr->seat_pid == pid))
		return;
	c = (u32)gr->seat_cpu - 1;
	if (c < CPU_WORD_BITS) {
		lock = bpf_map_lookup_elem(&cake_seat_locks, &cake_map_keys[c & 63]);
		if (lock) {
			u64 *sw;

			bpf_spin_lock(&lock->lock);
			barrier_var(c);
			c &= 63;
			ss = &cake_seat[c];
			if (ss->pid == gr->seat_pid && ss->seq == gr->seat_seq) {
				if (ss->held) {
					bit = 1ULL << c;
					sw = &cake_seat_words[cake_llc_of((s32)c)].word;
					ss->held = 0;
					if (READ_ONCE(*sw) & bit)
						__atomic_fetch_and(sw, ~bit, __ATOMIC_RELAXED);
				}
				ss->pid = 0;
			}
			bpf_spin_unlock(&lock->lock);
		}
	}
	spid = gr->seat_pid;
	gr->seat_cpu = 0;
	__sync_fetch_and_sub(cake_seat_holder(spid), 1);
}

/* Clear, then recheck depth or unserved so a deferred enqueue stays visible to rescue. */
__noinline s32 cake_wake_mark_retire(u32 llc)
{
	u32 l = llc & (MAX_LLCS - 1);

	if (!cake.pool[l].mark || cake_pool_unserved(l))
		return 0;
	__atomic_exchange_n(&cake.pool[l].mark, 0, __ATOMIC_SEQ_CST);
	if (cake_nrq(cake_pool_dsq(l)) || cake_pool_unserved(l))
		cake_wake_mark_set(l);
	return 0;
}

struct {
	__uint(type, BPF_MAP_TYPE_TASK_STORAGE);
	__uint(map_flags, BPF_F_NO_PREALLOC);
	__type(key, int);
	__type(value, struct cake_groove);
} cake_grooves SEC(".maps");

static __noinline struct cake_groove *cake_groove_of_probe(struct task_struct *p)
{
	cake_stat_inc_cold(CAKE_SITE_TASK_STORAGE);
	return CAKE_TIMED_COLD(CAKE_SITE_T_TASK_STORAGE,
			       bpf_task_storage_get(&cake_grooves, p, 0, 0));
}

/* Lookup only: a create allocates, and the allocator may wake a kworker under the rq lock. */
static __always_inline struct cake_groove *cake_groove_of(struct task_struct *p)
{
	if (unlikely(cake_tog_probe))
		return cake_groove_of_probe(p);
	return bpf_task_storage_get(&cake_grooves, p, 0, 0);
}

static __always_inline void cake_pool_retire(struct task_struct *p, struct cake_groove *gr)
{
	u32 tag = gr ? gr->pool_tag : 0;

	if (!tag)
		return;
	gr->pool_tag = 0;
	cake_pool_pending_dec(tag - 1);
	if ((p->scx.slice & CAKE_POOL_TAG_MASK) == tag)
		p->scx.slice &= ~(u64)CAKE_POOL_TAG_MASK;
}

static __noinline void cake_pool_retire_task(struct task_struct *p)
{
	cake_pool_retire(p, bpf_task_storage_get(&cake_grooves, p, 0, 0));
}

static __always_inline void cake_pool_seen(struct task_struct *p)
{
	if (p->scx.slice & CAKE_POOL_TAG_MASK)
		cake_pool_retire_task(p);
}

/* Remove one-shot +1.5 ms hog horizon bias before vtime is read, charged, or advanced. */
static __always_inline void cake_horizon_unbias(struct task_struct *p)
{
	u64 s = p->scx.slice;

	if (unlikely(s & CAKE_HORIZON_TAG)) {
		p->scx.slice = s & ~(u64)CAKE_HORIZON_TAG;
		p->scx.dsq_vtime -= CAKE_HOG_HORIZON_NS;
	}
}

/* Publish the token before an idle CPU can observe the insert. */
static __noinline void cake_pool_insert(struct task_struct *p, s32 tcpu,
					u64 slice, u64 vt, u64 flags)
{
	struct cake_groove *gr;
	u32 llc = cake_multi_llc() ? cake_llc_of(tcpu) : 0;
	u32 tag;

	slice = cake_pool_tag(slice, llc);
	barrier_var(slice);
	gr = cake_groove_of(p);
	if (!gr) {
		cake_dsq_insert(p, SCX_DSQ_GLOBAL,
				slice & ~(u64)CAKE_SLICE_TAG_MASK, flags);
		return;
	}
	if (gr->pool_tag)
		cake_pool_retire(p, gr);
	tag = (u32)(slice & CAKE_POOL_TAG_MASK);
	llc = (tag - 1) & (MAX_LLCS - 1);
	gr->pool_tag = (u16)tag;
	cake_pool_pending_inc(llc);
	cake_dsq_insert_vtime(p, cake_pool_dsq(llc), slice, vt, flags);
	cake_wake_mark_set(llc);
}

__noinline u64 cake_task_slice(struct task_struct *p __arg_trusted);
__noinline s32 cake_pick_idle_clean(struct task_struct *p __arg_trusted);
static __always_inline s32 cake_claim_free(u64 free, u32 rot_info);

/* Drop @cpu's home if @val still owns it. */
static __noinline void cake_home_drop(u32 cpu, u64 val)
{
	u32 c = cpu & (CPU_WORD_BITS - 1);
	u64 cbit;

	if (!val || !__sync_bool_compare_and_swap(&cake_home_val[c], val, 0))
		return;
	__sync_bool_compare_and_swap(&cake_home[(val >> 8) & (HOME_SLOTS - 1)], val, 0);
	if (cake_multi_llc()) {
		u32 tgid = READ_ONCE(cake_home_tgid[c]);
		u64 mb = cake_home_core_bit(c);
		u32 cm = c;

		if (tgid)
			__sync_fetch_and_sub(
				&cake_home_tgid_cnt[((tgid * 2654435761U) >> 26) &
						    (HOME_TGID_SLOTS - 1)],
				1);
		barrier_var(cm);
		for (; (cm >> 8) < 4 && mb; cm += 1U << 8) {
			u32 mc = cake_ctz64(mb) & (CPU_WORD_BITS - 1);

			WRITE_ONCE(cake_home_tgid[mc], 0);
			mb &= mb - 1;
		}
		c = cm & (CPU_WORD_BITS - 1);
	}
	cbit = 1ULL << c;
	if (READ_ONCE(cake_home_nice) & cbit)
		__atomic_fetch_and(&cake_home_nice, ~cbit, __ATOMIC_RELAXED);
	if (READ_ONCE(cake_home_heavy) & cbit)
		__atomic_fetch_and(&cake_home_heavy, ~cbit, __ATOMIC_RELAXED);
	__atomic_fetch_and(&cake_home_owners, ~cbit, __ATOMIC_RELAXED);
	__atomic_fetch_and(&cake_home_cores, ~cake_home_core_bit(c), __ATOMIC_RELAXED);
}

static __always_inline bool cake_is_home_tgid(const struct task_struct *p)
{
	u32 slot = (((u32)p->tgid * 2654435761U) >> 26) & (HOME_TGID_SLOTS - 1);

	return READ_ONCE(cake_home_tgid_cnt[slot]) != 0;
}

/* Primary owner CPU stays exclusive; SMT siblings share only with same-tgid nice<=0 peers. */
static __noinline bool cake_home_blocks_cold(const struct task_struct *p __arg_trusted, s32 cpu)
{
	u64 bit = cake_own_bit(cpu);

	if ((READ_ONCE(cake_home_owners) & bit) || p->static_prio > 120)
		return true;
	return (u32)p->tgid != READ_ONCE(cake_home_tgid[(u32)cpu & (CPU_WORD_BITS - 1)]);
}

static __always_inline bool cake_home_blocks_task(const struct task_struct *p, s32 cpu)
{
	if (!(READ_ONCE(cake_home_cores) & cake_own_bit(cpu)))
		return false;
	/* Single-LLC shares one L3 across all cores: keep primary home cores 100% SMT-exclusive. */
	if (!cake_multi_llc())
		return true;
	return cake_home_blocks_cold(p, cpu);
}

/* Reclaim primary home slots whose owners stopped sampling past HOME_STALE_NS. */
__noinline s32 cake_home_reclaim_stale(u64 now)
{
	u64 mask = READ_ONCE(cake_home_owners);
	u32 i;

	for (i = 0; i < CPU_WORD_BITS && mask; i++) {
		u32 sc = cake_ctz64(mask);
		u64 old;

		barrier_var(sc);
		sc &= CPU_WORD_BITS - 1;
		old = READ_ONCE(cake_home_val[sc]);
		if (old && now - cake_home_seen[sc] > HOME_STALE_NS)
			cake_home_drop(sc, old);
		mask &= mask - 1;
	}
	return 0;
}

/* Higher-tier anchors (nice < 0, then >=25% heavy stages) reclaim lower-tier home slots. */
__noinline s32 cake_home_evict_lower(u32 cap, bool nice_hi)
{
	u64 keep = READ_ONCE(cake_home_nice) | (nice_hi ? 0 : READ_ONCE(cake_home_heavy));
	u64 evict = READ_ONCE(cake_home_owners) & ~keep;
	u32 i;

	for (i = 0; i < CPU_WORD_BITS && evict; i++) {
		u32 sc = cake_ctz64(evict);

		if (cake_popcnt64_cold(READ_ONCE(cake_home_owners)) < cap)
			break;
		barrier_var(sc);
		sc &= CPU_WORD_BITS - 1;
		cake_home_drop(sc, READ_ONCE(cake_home_val[sc]));
		evict &= evict - 1;
	}
	return 0;
}

/* Drop the home @p owns, if any. */
static __always_inline void cake_home_leave(const struct task_struct *p)
{
	s32 h = cake_home_cpu(p);

	if (h >= 0)
		cake_home_drop((u32)h, ((u64)(u32)p->pid << 8) | (u32)(h + 1));
}

/* Current fixed-home cap: Tier-1 cap under nice<=0 saturation, 50% gaming tier in Quiet/nice+19. */
static __always_inline u32 cake_home_cur_cap(void)
{
	if (READ_ONCE(cake_home_heavy_only))
		return cake_home_cap ? cake_home_cap : 1;
	return cake_home_limit ? cake_home_limit : 1;
}

/* Cold 4 Hz census tick: accumulate gaming-tier occupancy across 4 x 250 ms windows. */
__noinline s32 cake_home_census_tick(u64 now)
{
	u32 heavy_limit = cake_home_limit ? cake_home_limit : 1;
	u64 m = cake_home_tier_word ? cake_home_tier_word : cake_online_word;
	u32 sat_lim = cake_home_sat_lim ? cake_home_sat_lim : HOME_CENSUS_WINDOWS;
	u32 nb = 0, acc, i;
	u8 win, crowded, heavy_only;

	cake_home_census_t = now;
	if (cake_multi_llc() && !cake_llc_pref_word) {
		u64 own_m = READ_ONCE(cake_home_owners);

		if (own_m)
			m = cpu_llc_word[cake_ctz64(own_m) & (MAX_CPUS - 1)] & cake_online_word;
	}
#pragma clang loop unroll(disable)
	for (i = 0; i < CPU_WORD_BITS; i++) {
		struct cake_run_slot *rs;
		u32 pid, neg;

		if (!(m & (1ULL << i)))
			continue;
		rs = &cake.run[i & (MAX_CPUS - 1)];
		pid = (u32)READ_ONCE(rs->pid);
		neg = 0U - pid;
		/* Keep branchless in BPF bytecode: a branch here causes 2^N verifier blowup. */
		barrier_var(neg);
		nb += (pid | neg) >> 31;
	}
	acc = cake_home_busy_acc + nb;
	win = cake_home_win_n + 1;
	if (win < HOME_CENSUS_WINDOWS) {
		cake_home_busy_acc = acc;
		cake_home_win_n = win;
		return 0;
	}
	crowded = cake_home_heavy_census > HOME_CENSUS_WINDOWS * heavy_limit;
	heavy_only = (acc >= sat_lim) ||
		     (cake_home_census > HOME_CENSUS_WINDOWS * (heavy_limit << 1));
	if (cake_home_crowded != crowded)
		WRITE_ONCE(cake_home_crowded, crowded);
	if (cake_home_heavy_only != heavy_only)
		WRITE_ONCE(cake_home_heavy_only, heavy_only);
	cake_home_busy_acc = 0;
	cake_home_win_n = 0;
	cake_home_heavy_census = 0;
	cake_home_census = 0;
	return 0;
}

/* Outlined fixed-home publication after candidate CPU @ch[8..13] is selected. */
static __noinline void cake_home_commit(struct task_struct *p __arg_trusted, u32 ch)
{
	struct cake_groove *gr;
	u64 bit, val;
	u32 c = (ch >> 8) & (CPU_WORD_BITS - 1);

	if (READ_ONCE(cpu_irq_hot_cores) & (1ULL << c))
		return;
	bit = cake_home_core_bit(c);
	if (__atomic_fetch_or(&cake_home_cores, bit, __ATOMIC_RELAXED) & bit)
		return;
	val = ((u64)(u32)p->pid << 8) | (c + 1);
	if (!__sync_bool_compare_and_swap(&cake_home[(u32)p->pid & (HOME_SLOTS - 1)], 0, val)) {
		__atomic_fetch_and(&cake_home_cores, ~bit, __ATOMIC_RELAXED);
		return;
	}
	if (cake_multi_llc()) {
		u64 mb = bit;
		u32 tgid;

		barrier_var(ch);
		for (; (ch >> 16) < 4 && mb; ch += 1U << 16) {
			u32 mc = cake_ctz64(mb) & (CPU_WORD_BITS - 1);

			WRITE_ONCE(cake_home_tgid[mc], (u32)p->tgid);
			mb &= mb - 1;
		}
		tgid = (u32)p->tgid;
		if (tgid)
			__sync_fetch_and_add(
				&cake_home_tgid_cnt[((tgid * 2654435761U) >> 26) &
						    (HOME_TGID_SLOTS - 1)],
				1);
	}
	barrier_var(ch);
	gr = cake_groove_of(p);
	c = (ch >> 8) & (CPU_WORD_BITS - 1);
	cake_home_seen[c] = gr ? gr->win_t : 0;
	__atomic_fetch_or(&cake_home_owners, 1ULL << c, __ATOMIC_RELAXED);
	if (ch & 1U)
		__atomic_fetch_or(&cake_home_nice, 1ULL << c, __ATOMIC_RELAXED);
	if (ch & 2U)
		__atomic_fetch_or(&cake_home_heavy, 1ULL << c, __ATOMIC_RELAXED);
	val = ((u64)(u32)p->pid << 8) | (c + 1);
	barrier();
	WRITE_ONCE(cake_home_val[c], val);
	/* Drop any prior stage seat so fixed-home blocks skip task-storage and seat locks. */
	cake_seat_retire(gr, (u32)p->pid, 0);
}

/* Outlined new fixed-home acquisition so cake_home_sample stays 0/0 spills. */
static __noinline void cake_home_acquire(struct task_struct *p __arg_trusted,
					 u64 now, u32 hflags)
{
	u64 pref, free, best;
	u32 c;

	if (!(hflags & 8U) || READ_ONCE(cake_home_crowded) || p->nr_cpus_allowed == 1)
		return;
	if (cake_popcnt64_cold(READ_ONCE(cake_home_owners)) >= cake_home_cur_cap()) {
		cake_home_reclaim_stale(now);
		if (hflags & 3U)
			cake_home_evict_lower(cake_home_cur_cap(), (bool)(hflags & 1U));
		if (cake_popcnt64_cold(READ_ONCE(cake_home_owners)) >= cake_home_cur_cap())
			return;
	}
	pref = cake_llc_pref_word;
	if (!pref && cake_multi_llc()) {
		u64 own_m = READ_ONCE(cake_home_owners);

		if (own_m)
			pref = cpu_llc_word[cake_ctz64(own_m) & (MAX_CPUS - 1)];
	}
	free = p->cpus_ptr->bits[0] & ~cake_home_cores & ~READ_ONCE(cpu_irq_hot_cores);
	if (!free) {
		cake_home_reclaim_stale(now);
		pref = cake_llc_pref_word;
		if (!pref && cake_multi_llc()) {
			u64 own_m = READ_ONCE(cake_home_owners);

			if (own_m)
				pref = cpu_llc_word[cake_ctz64(own_m) & (MAX_CPUS - 1)];
		}
		free = p->cpus_ptr->bits[0] & ~cake_home_cores & ~READ_ONCE(cpu_irq_hot_cores);
		if (!free)
			return;
	}
	if (cake_cap_tiers && (free & cake_cap_word))
		free &= cake_cap_word;
	if (pref && (free & pref))
		free &= pref;
	if (free & ~cake_smt_right)
		free &= ~cake_smt_right;
	best = cake_rank_tier(free);
	if (!best)
		return;
	c = p->thread_info.cpu & (CPU_WORD_BITS - 1);
	if (!(best & (1ULL << c))) {
		u64 own = best & cake_home_core_bit(c);

		c = cake_ctz64(own ? own : best) & (CPU_WORD_BITS - 1);
	}
	hflags = (hflags & 0xffU) | (c << 8);
	barrier_var(hflags);
	if (cake_cpu_irq_bad((s32)((hflags >> 8) & 63U)))
		return;
	cake_home_commit(p, hflags);
}

/* Leaf window classifier for fixed-home sampling; 0 calls so all 10 regs stay spill-free. */
static __noinline u32 cake_home_classify(const struct task_struct *p,
					 struct cake_groove *gr, u64 now)
{
	u64 el = now - gr->win_t;
	u64 se, ran, n;
	u32 hf = 0x100U;
	bool eligible, below_on, heavy_only, is_heavy;

	if (el < HOME_WINDOW_NS)
		return 0;
	se = p->se.sum_exec_runtime;
	ran = se - gr->win_exec;
	gr->win_t = now;
	gr->win_exec = se;
	eligible = (p->static_prio <= 120 && p->policy != SCHED_BATCH &&
		    p->policy != SCHED_IDLE);
	below_on = (ran * HOME_ON_DIV < el);
	/* Count active nice<=0 non-batch/idle tasks before pure_hog exclusion. */
	if (eligible && !below_on)
		cake_home_census++;
	n = p->nvcsw | 1ULL;
	if (!eligible || (!(n >> 40) && se >= n * (u64)SLICE_NS))
		return hf | 32U;
	if (p->static_prio < 120)
		hf |= 1U;
	if (below_on)
		hf |= 4U;
	heavy_only = READ_ONCE(cake_home_heavy_only);
	is_heavy = (ran * HOME_HEAVY_ON_DEN >= el * HOME_HEAVY_ON_NUM);
	if (is_heavy)
		hf |= 2U;
	if (heavy_only ? is_heavy : !below_on)
		hf |= 8U;
	if (heavy_only ? (ran * HOME_HEAVY_OFF_DEN < el * HOME_HEAVY_OFF_NUM) :
			 (ran * HOME_OFF_DIV < el))
		hf |= 16U;
	return hf;
}

/* Share sample at a block: claim this CPU as home when busy, give it up when not. */
static __noinline void cake_home_sample(struct task_struct *p __arg_trusted)
{
	struct cake_groove *gr = cake_groove_of(p);
	u64 now;
	u32 hflags;
	s32 h;

	if (!gr)
		return;
	now = bpf_ktime_get_ns();
	hflags = cake_home_classify(p, gr, now);
	if (!hflags)
		return;
	if (unlikely(now - cake_home_census_t > HOME_WINDOW_NS))
		cake_home_census_tick(now);
	/*
	 * Deprioritized, batch/idle, and continuous compute hogs (>=3 ms mean burst)
	 * never earn fixed homes or trip cake_home_crowded.
	 */
	if (hflags & 32U) {
		cake_home_leave(p);
		return;
	}
	if (hflags & 8U)
		cake_home_heavy_census++;
	h = cake_home_cpu(p);
	if (h >= 0) {
		u32 hf = (hflags & 31U) | (((u32)h & (CPU_WORD_BITS - 1)) << 8);
		bool over;

		barrier_var(hf);
		over = !(hf & 1U) &&
		       cake_popcnt64_cold(READ_ONCE(cake_home_owners)) >
		       cake_home_cur_cap();
		if ((hf & 16U) || over || READ_ONCE(cake_home_crowded) ||
		    !((p->cpus_ptr->bits[0] >> ((hf >> 8) & 63U)) & 1ULL) ||
		    (READ_ONCE(cpu_irq_hot_cores) & (1ULL << ((hf >> 8) & 63U)))) {
			u32 hc = (hf >> 8) & (CPU_WORD_BITS - 1);

			cake_home_drop(hc, ((u64)(u32)p->pid << 8) | (hc + 1));
		} else {
			u32 hc = (hf >> 8) & (CPU_WORD_BITS - 1);
			u64 hbit = 1ULL << hc;

			cake_home_seen[hc] = now;
			if ((hf & 2U) && !(READ_ONCE(cake_home_heavy) & hbit))
				__atomic_fetch_or(&cake_home_heavy, hbit, __ATOMIC_RELAXED);
			else if ((hf & 4U) && (READ_ONCE(cake_home_heavy) & hbit))
				__atomic_fetch_and(&cake_home_heavy, ~hbit, __ATOMIC_RELAXED);
		}
		return;
	}
	cake_home_acquire(p, now, hflags & 31U);
}

/* A wakee's wait behind a fresh occupant, capped by its own slice. */
static __always_inline u64 cake_wake_protect(u32 protect_shift, u64 slice)
{
	return cake_min_s63(slice, (u64)SLICE_NS >> protect_shift);
}

/* PROBE: the gate refusing a microsecond successor; outlined so wake_preempt stays spill-free. */
static __noinline void cake_probe_wp_attempt(struct task_struct *p)
{
	u64 se = p->se.sum_exec_runtime;
	u64 n = p->nvcsw | 1;

	cake_stat_inc_cold(CAKE_STAT_WP_ATTEMPT);
	if (!((4096 | n) >> 32) && se < 4096 * n)
		cake_stat_inc_cold(CAKE_STAT_WP_TINY);
	if (!((65536 | n) >> 32) && se < 65536 * n)
		cake_stat_inc_cold(CAKE_STAT_WP_SMALL);
}

/* Pack tcpu and protect (<= SLICE_NS < 2^22) into one u64 arg so wake_preempt fits in 4 regs. */
static __always_inline u64 cake_pack_wp_arg(s32 tcpu, u64 protect)
{
	return ((u64)(u32)tcpu << 32) | (u32)protect;
}

/* The occupant yields past @protect if @p beats its LIVE vtime (dsq_vtime lags until stopping). */
static __noinline bool cake_wake_preempt(struct task_struct *p, struct task_struct *curr,
					 u64 tcpu_protect, u64 now)
{
	u64 ran = 0;
	u64 live, protect;
	s32 tcpu;
	bool beats;

	/* Background batch/idle policies never chop an active task (matches EEVDF). */
	if (unlikely(p->policy == SCHED_BATCH || p->policy == SCHED_IDLE))
		return false;
	/* Compute hogs never preempt interactive occupants (< 750 us). */
	if (curr && cake_is_hog(p) && cake_is_interactive(curr))
		return false;
	if (unlikely(cake_tog_probe))
		cake_probe_wp_attempt(p);

	/* Keep tcpu_protect in one register across cake_scale_vtime_slow. */
	barrier_var(tcpu_protect);
	live = cake_occupant_live_of(curr, (s32)(tcpu_protect >> 32), now, true, &ran);
	if (!live)
		return false;
	barrier_var(tcpu_protect);
	protect = (u64)(u32)tcpu_protect;
	/* Asymmetric hog-victim preemption: cap hog protect at ~47 us and mirror +1.5 ms horizon. */
	if (curr && cake_is_hog(curr) && cake_is_interactive(p)) {
		u64 hprot = (u64)SLICE_NS >> 6;

		if (protect > hprot)
			protect = hprot;
		live += CAKE_HOG_HORIZON_NS;
	}
	if (ran < protect) {
		cake_stat_inc(CAKE_STAT_WP_PROTECT);
		return false;
	}
	/* Shield non-hog nice<=0 occupants from lower-priority nice>0 chops within probe protect. */
	if (curr && curr->static_prio <= 120 && p->static_prio > 120 &&
	    !cake_is_hog(curr) && ran < ((u64)SLICE_NS >> PROBE_PROTECT_SHIFT)) {
		cake_stat_inc(CAKE_STAT_WP_PROTECT);
		return false;
	}
	tcpu = (s32)(tcpu_protect >> 32);
	/* Compute vtime comparison before cake_starved(p) so live and p die before the call. */
	beats = time_before(p->scx.dsq_vtime, live);
	/* Shield elevated-nice frame/audio threads from lower-priority worker chops. */
	if (curr && curr->static_prio < 120 && p->static_prio > curr->static_prio &&
	    ran < ((u64)SLICE_NS >> PROBE_PROTECT_SHIFT)) {
		u64 tb = ((u64)(u32)tcpu << 32) | (u64)beats;

		barrier_var(tb);
		if (!cake_starved(p)) {
			cake_stat_inc(CAKE_STAT_WP_PROTECT);
			return false;
		}
		tcpu = (s32)(tb >> 32);
		beats = (bool)(tb & 1);
	}
	if (!beats) {
		cake_stat_inc(CAKE_STAT_WP_VTIME);
		return false;
	}

	/* Never preempt a starved occupant; tested last so rejections stay cheap. */
	if (curr && cake_starved(curr)) {
		cake_stat_inc(CAKE_STAT_WP_STARVED);
		return false;
	}
	/* Never evict a stage on its own seat, or a home owner within probe protection. */
	if (curr && (u32)tcpu < CPU_WORD_BITS && cake_seat_owner((u32)tcpu, curr)) {
		cake_stat_inc(CAKE_SITE_SEAT_IMMUNE);
		return false;
	}
	if (curr && !cake_home_crowded &&
	    ran < ((u64)SLICE_NS >> PROBE_PROTECT_SHIFT) &&
	    cake_home_cpu(curr) == tcpu) {
		cake_stat_inc(CAKE_SITE_SEAT_IMMUNE);
		return false;
	}
	/*
	 * Never stack wakees FIFO onto a non-empty local_dsq (covers both home and neighbor
	 * probes). Checked last when every other local is dead so wake_preempt stays 0/0 spills.
	 */
	if (cake_local_nr_cpu(tcpu))
		return false;

	cake_stat_inc(CAKE_STAT_WP_FIRED);
	return true;
}

/* Cold multi-LLC stage re-home outlined so single-LLC cake_claim_warm stays lean. */
static __noinline s32 cake_claim_warm_pref(u64 pc, u32 rot_info)
{
	s32 c = cake_pick_cold(pc, pc,
			       cake_smt_expand(cake_seat_word_llc((rot_info >> 8) & (MAX_LLCS - 1))),
			       READ_ONCE(cpu_irq_hot_cores), rot_info);

	return cake_taci(c, CAKE_SITE_TACI_WARM) ? c : -1;
}

/* Multi-LLC target resolution: >=0 claimed preferred die, <0 encodes -(s32)(target_prev + 1). */
static __noinline s32 cake_claim_warm_multi(struct task_struct *p __arg_trusted)
{
	u32 waker = bpf_get_smp_processor_id() & (MAX_CPUS - 1);
	bool crowded = READ_ONCE(cake_home_crowded);
	bool stage = cake_stage(p);
	bool home_app = !crowded && p->static_prio <= 120 && cake_is_home_tgid(p);
	u32 tprev = (u32)p->thread_info.cpu & (MAX_CPUS - 1);
	u64 mask = p->cpus_ptr->bits[0];
	/* Pack prev (48..63), pid+waker (40..47), flags (32..34), waker (16..31), tprev (0..15). */
	u64 st = (u64)tprev | ((u64)waker << 16) |
		 ((u64)crowded << 32) | ((u64)stage << 33) | ((u64)home_app << 34) |
		 ((u64)(((u32)p->pid + waker) & 0xffU) << 40);
	u64 pref = cake_llc_pref_word;
	u32 prev;

	barrier_var(st);
	if (!pref && (st & (1ULL << 34))) {
		u64 own_m = READ_ONCE(cake_home_owners);

		if (own_m)
			pref = cpu_llc_word[cake_ctz64(own_m) & (MAX_CPUS - 1)];
	}
	prev = ((st & (1ULL << 33)) || ((st & (1ULL << 34)) && pref)) ?
	       (u32)(st & 0xffffULL) : (u32)((st >> 16) & 0xffffULL);
	st |= (u64)prev << 48;
	barrier_var(st);
	if ((st & (3ULL << 33)) && pref && !(cpu_llc_word[(st >> 48) & (MAX_CPUS - 1)] & pref)) {
		u32 pllc = cake_llc_of((s32)cake_ctz64(pref));
		u64 pw = cake_idle_word_llc(pllc) & pref & mask;
		u64 pc;

		st = (st & ~(0xfULL << 36)) | ((u64)(pllc & 0xfU) << 36);
		barrier_var(st);
		pc = pw ? (cake_own_cores(pw) & pw) : 0;
		if (!(st & ((1ULL << 34) | (1ULL << 32))))
			pc &= ~READ_ONCE(cake_home_cores);
		if (pc) {
			u32 rot = cake_rot_info((u32)((st >> 36) & 0xfU),
						(u32)((st >> 40) & 0xffU)) | CAKE_ROT_DEEP;
			s32 c = cake_claim_warm_pref(pc, rot);

			if (c >= 0)
				return c;
		}
	}
	prev = (u32)(st >> 48) & (MAX_CPUS - 1);
	if (!(cake_idle_word_llc(cake_llc_of((s32)prev)) & mask & cpu_llc_word[prev]))
		prev = (prev == (u32)(st & 0xffffULL)) ?
		       (u32)((st >> 16) & 0xffffULL) : (u32)(st & 0xffffULL);
	return -(s32)(prev + 1);
}

/* Narrow hosts: claim an idle core (@idle_w is caller's LLC snapshot), then a thread; -1: pool. */
__noinline s32 cake_claim_warm(struct task_struct *p __arg_trusted, u64 idle_w)
{
	u64 w, cores, seats, preferred;
	u32 prev, pp;

	if (!cake_one_word)
		return -1;
	if (cake_multi_llc()) {
		s32 mrc = cake_claim_warm_multi(p);

		if (mrc >= 0)
			return mrc;
		prev = (u32)(-mrc - 1) & (MAX_CPUS - 1);
		idle_w = cake_idle_word_llc(cake_llc_of((s32)prev));
	} else {
		prev = (u32)p->thread_info.cpu & (MAX_CPUS - 1);
	}
	if (!idle_w)
		return -1;
	/* Compute cores while only p and idle_w are live (keeps call-path spill-free). */
	cores = cake_own_cores(idle_w);
	barrier_var(prev);
	prev &= MAX_CPUS - 1;
	w = idle_w & p->cpus_ptr->bits[0] & cpu_llc_word[prev];
	if (!w)
		return -1;
	cores &= w;
	seats = cake_seat_word_llc(cake_llc_of((s32)prev));
	pp = (prev & 0x7fffU) | (cake_rot_info(cake_llc_of((s32)prev), (u32)p->pid) << 16);
	if (prev < CPU_WORD_BITS && cake_seat_owner(prev, p)) {
		seats &= ~(1ULL << prev);
		pp |= 0x8000U;
	}
	barrier_var(pp);
	seats = cake_smt_expand(seats);
	/* Whole core, clean seats/IRQ/homes, then C1 before C2 before C3. */
	{
		u64 base = cake_cap_tiers ? cake_select_nz(w & cake_cap_word, w) : w;

		preferred = cake_select_nz(base & cores, base);
	}
	preferred = cake_select_nz(preferred & ~seats, preferred);
	preferred = cake_prefer_irq_clean(preferred, READ_ONCE(cpu_irq_hot_cores));
	if (!cake_home_crowded) {
		preferred = cake_select_nz(preferred & ~cake_home_cores, preferred);
		preferred = cake_select_nz(preferred & ~READ_ONCE(cake_home_owners), preferred);
	}
	if (cake_c2_idle_mask)
		preferred = cake_select_nz(preferred & ~cake_c2_word_llc((pp >> 24) & (MAX_LLCS - 1)),
					   preferred);
	if (cake_deep_idle_mask)
		preferred = cake_select_nz(preferred & ~cake_deep_word_llc((pp >> 24) & (MAX_LLCS - 1)),
					   preferred);
	/* Late per-LLC refresh shrinks stale-bitmap window right before taci_groove/warm. */
	{
		u64 fresh = cake_idle_word_llc(cake_llc_of((s32)(pp & 0x7fffU)));

		w &= fresh;
		cores &= fresh;
		preferred &= fresh;
	}
	/* The task's own whole core first when preferred: never groove-claim a busy SMT sibling. */
	prev = pp & 0x7fffU;
	if (prev < CPU_WORD_BITS && (preferred & cores & (1ULL << prev))) {
		cake_claim_drop(&w, &cores, prev);
		if (cake_taci((s32)prev, CAKE_SITE_TACI_GROOVE))
			return (s32)prev;
	}
	if (!w)
		return -1;
	seats = cake_seat_word_llc((pp >> 24) & (MAX_LLCS - 1));
	if (pp & 0x8000U)
		seats &= ~(1ULL << (pp & 0x3fU));
	seats = cake_smt_expand(seats);
	/* Every bit of @w lies in @prev's LLC: pass pre-packed rot_info without ctz64. */
	return cake_claim_ranked(w, cores, seats, CAKE_SITE_TACI_WARM | CAKE_CLAIM_DEEP,
				 pp >> 16);
}

/* Compute-hog slice taper under LLC pool load; protects nice<0, fixed homes & seated stages. */
static __noinline u64 cake_hog_cap(const struct task_struct *p __arg_trusted)
{
	u32 cpu = (u32)p->thread_info.cpu;

	if (p->static_prio >= 120 &&
	    !(cake_one_word && !cake_home_crowded && cake_home_cpu(p) >= 0) &&
	    !(cake_one_word && cpu < CPU_WORD_BITS && cake_seat_owner(cpu, p))) {
		u32 llc = cake_llc_of((s32)cpu);
		s32 pend = cake_pool_pending_nr(llc);

		if (pend > 0)
			return cake_hog_cap_ns[pend > 7 ? 7 : (u32)pend];
	}
	return cake_hog_cap_ns[0];
}

/* Three quarters of the unused slice, as two shifts. */
#define CAKE_SLEEPER_DOSE(unused) (((unused) >> 1) + ((unused) >> 2))	/* 3/4 */

static __always_inline u64 cake_sleeper_dose(u64 unused)
{
	return CAKE_SLEEPER_DOSE(unused);
}

/* Half the watchdog bounds the key window; the rest is drain, tick, clock skew and RT hold. */
#define CAKE_KEY_BUDGET_NS ((u64)WATCHDOG_TIMEOUT_MS * NSEC_PER_MSEC / 2)
/* Keys a wait crosses: cap max, the sleeper floor, own/pool hysteresis (cake_dispatch), grain. */
#define CAKE_FLOOR_WINDOW_NS (CAKE_VTIME_CAP_MAX_NS + 2 * (u64)SLICE_NS +		\
			      CAKE_SLEEPER_DOSE((u64)SLICE_NS) + FRONTIER_GRAIN_NS)
_Static_assert((CAKE_FLOOR_WINDOW_NS << RATE_FLOOR_SHIFT) <= CAKE_KEY_BUDGET_NS,
	       "the floor crosses the key window within its watchdog share");
_Static_assert((CAKE_FLOOR_WINDOW_NS << (RATE_FLOOR_SHIFT + 1)) > CAKE_KEY_BUDGET_NS,
	       "RATE_FLOOR_SHIFT is the largest shift that fits");

#define CAKE_RAMP_SHIFT 4U
#define CAKE_RAMP_MAX (1U << CAKE_RAMP_SHIFT)
#define CAKE_INTERACTIVE_NS ((u64)SLICE_NS >> PROBE_PROTECT_SHIFT)

_Static_assert((CAKE_INTERACTIVE_NS << 1) == (u64)CAKE_GRANT_CAP_NS,
	       "hog ramp spans [SLICE_NS >> PROBE_PROTECT_SHIFT .. CAKE_GRANT_CAP_NS]");
_Static_assert((CAKE_EXEC_SLICE_FLOOR_NS & (CAKE_EXEC_SLICE_FLOOR_NS - 1)) == 0 &&
	       !(CAKE_EXEC_SLICE_FLOOR_NS & CAKE_SLICE_TAG_MASK) &&
	       CAKE_EXEC_SLICE_FLOOR_NS < CAKE_GRANT_CAP_NS,
	       "execution slice floor must be a tag-aligned power of two below grant cap");

/* Branchless 4-bit shift-subtract fraction of (num / den) in 1..15 for 0 < num < den < 2^62. */
static __always_inline u32 cake_frac_q16(u64 num, u64 den)
{
	u64 step = den >> 1;
	s64 m;
	u32 q, nz;

	m = ~((s64)(num - step) >> 63);
	barrier_var(m);
	num -= step & (u64)m;
	q = 8U & (u32)m;

	step >>= 1;
	m = ~((s64)(num - step) >> 63);
	barrier_var(m);
	num -= step & (u64)m;
	q |= 4U & (u32)m;

	step >>= 1;
	m = ~((s64)(num - step) >> 63);
	barrier_var(m);
	num -= step & (u64)m;
	q |= 2U & (u32)m;

	step >>= 1;
	m = ~((s64)(num - step) >> 63);
	barrier_var(m);
	q |= 1U & (u32)m;

	nz = (u32)((s32)(q - 1U) >> 31) & 1U;
	barrier_var(nz);
	return q | nz;
}

/* Zero-DIV sleeper credit depth: 3/4 of (SLICE_NS - burst) via 16-step shift-subtract. */
static __always_inline u64 cake_sleeper_depth_nodiv(u64 runtime, u64 n)
{
	u64 cap;
	u32 q;

	if (unlikely(n >> 40)) {
		runtime >>= 24;
		n = (n >> 24) ? (n >> 24) : 1;
	}
	cap = n * (u64)SLICE_NS;
	if (!runtime)
		return cake_sleeper_dose(SLICE_NS);
	if (runtime >= cap)
		return 0;
	q = cake_frac_q16(runtime, cap);
	return cake_sleeper_dose((u64)SLICE_NS - (((u64)q * (u64)SLICE_NS) >> CAKE_RAMP_SHIFT));
}

/* Cold 128-bit starvation ratio and sleeper floor when 32-bit products overflow u64 (0 DIV). */
static __noinline u64 cake_admit_starved_depth(struct task_struct *p __arg_trusted)
{
	u64 runtime = p->se.sum_exec_runtime;
	u64 n = p->nvcsw ? p->nvcsw : 1;
	u64 wait = p->sched_info.run_delay >> CAKE_RATIO_SHIFT;
	u64 run = runtime >> CAKE_RATIO_SHIFT;
	u64 m = p->sched_info.pcount ? p->sched_info.pcount : 1;

	if (!cake_cross_gt_wide(wait, n, run, m))
		return 0;
	return cake_sleeper_depth_nodiv(runtime, n);
}

/* Monotonic 0..16 hog ramp across mean burst [SLICE_NS>>2 .. CAKE_GRANT_CAP_NS]; 0 DIV. */
__noinline u32 cake_hog_ramp_ns(u64 rt, u64 nvcsw)
{
	u64 n = nvcsw ? nvcsw : 1;
	u64 lo;

	if (unlikely(n >> 40))
		return 0;
	lo = n * CAKE_INTERACTIVE_NS;
	if (rt <= lo)
		return 0;
	if (rt >= (lo << 1))
		return CAKE_RAMP_MAX;
	return cake_frac_q16(rt - lo, lo);
}

static __always_inline u32 cake_hog_ramp_q16(const struct task_struct *p)
{
	return cake_hog_ramp_ns(p->se.sum_exec_runtime, p->nvcsw);
}

/* Monotonic non-increasing slice grant: CAKE_GRANT_CAP_NS tapering into cake_hog_cap (0 tent, 0 DIV). */
static __always_inline u64 cake_slice_monotonic(const struct task_struct *p)
{
	u64 hi = (u64)CAKE_GRANT_CAP_NS & ~(u64)CAKE_SLICE_TAG_MASK;
	u32 q = cake_hog_ramp_q16(p);
	u64 lo;

	if (!q)
		return hi;
	lo = cake_hog_cap(p);
	if (q >= CAKE_RAMP_MAX || hi <= lo)
		return lo;
	return (hi - (((u64)q * (hi - lo)) >> CAKE_RAMP_SHIFT)) & ~(u64)CAKE_SLICE_TAG_MASK;
}

__noinline u64 cake_task_slice(struct task_struct *p __arg_trusted)
{
	return cake_slice_monotonic(p);
}

/* Decoupled wakeup preemption-wait budget (2 * burst in [slice_floor .. SLICE_NS>>2]); 0 DIV. */
__noinline u64 cake_protect_budget(struct task_struct *p __arg_trusted)
{
	u64 cap = (u64)SLICE_NS >> PROBE_PROTECT_SHIFT;
	u64 floor = cake_max_s63(cake_slice_floor_ns, CAKE_SLICE_TAG_MASK + 1);
	u64 n = p->nvcsw ? p->nvcsw : 1;
	u64 rt, hi_rt, want;
	u32 q;

	if (unlikely(n >> 40))
		return floor;
	rt = p->se.sum_exec_runtime;
	if (rt <= n * (floor >> 1))
		return floor;
	hi_rt = n * (cap >> 1);
	if (rt >= hi_rt)
		return cap;
	q = cake_frac_q16(rt, hi_rt);
	want = ((u64)q * cap) >> CAKE_RAMP_SHIFT;
	return cake_max_s63(want, floor);
}

/* Admission vtime key; deeper floor starved-only: ungated, a worker beats a stage. */
static __always_inline u64 cake_admit_vtime_body(struct task_struct *p, bool maybe_starved)
{
	u64 depth = 0, lo;

	if (maybe_starved) {
		u64 runtime = p->se.sum_exec_runtime;
		u64 run = runtime >> CAKE_RATIO_SHIFT;

		if (run) {
			u64 n = p->nvcsw ? p->nvcsw : 1;
			u64 wait = p->sched_info.run_delay >> CAKE_RATIO_SHIFT;
			u64 m = p->sched_info.pcount ? p->sched_info.pcount : 1;

			if (unlikely((wait | run | n | m) >> 32))
				depth = cake_admit_starved_depth(p);
			else if (unlikely(wait * n > run * m))
				depth = cake_sleeper_depth_nodiv(runtime, n);
		}
	}
	lo = cake.frontier.word - SLICE_NS - depth;
	return lo + cake_delta_clamp(p->scx.dsq_vtime - lo);
}

/* Outlined vtime-only admission for cake_wake_admit (keeps wake_admit's caller lean). */
__noinline u64 cake_admit_vtime(struct task_struct *p __arg_trusted, bool maybe_starved)
{
	return cake_admit_vtime_body(p, maybe_starved);
}

/* Dedicated direct vtime admission + monotonic slice in one frame (0 DIV, 0 jiffies read). */
__noinline u64 cake_admit_direct_fn(struct task_struct *p __arg_trusted,
				    bool maybe_starved)
{
	p->scx.dsq_vtime = cake_admit_vtime_body(p, maybe_starved);
	return cake_slice_monotonic(p);
}

/* The undecided wake: key beside the decoupled protect budget; insert stamps cake_task_slice. */
static __always_inline u64 cake_wake_admit(struct task_struct *p, u64 *vt)
{
	*vt = cake_admit_vtime(p, true);
	return cake_protect_budget(p);
}

/* dsq_insert() takes no vtime: stamp and compute slice in one subprog call. */
static __always_inline u64 cake_admit_direct(struct task_struct *p, bool maybe_starved)
{
	return cake_admit_direct_fn(p, maybe_starved);
}

/* Key-only admission for flat-slice kthreads: 0 DIV, unified with admit_vtime_body. */
static __noinline void cake_admit_kthread(struct task_struct *p __arg_trusted)
{
	p->scx.dsq_vtime = cake_admit_vtime_body(p, true);
}

/* Shared direct placement: deduplicates admit_direct + dsq_insert_select across select_cpu. */
static __noinline s32 cake_select_place(struct task_struct *p __arg_trusted,
					s32 c, u64 flags, bool maybe_starved)
{
	cake_dsq_insert_select(p, c, cake_admit_direct(p, maybe_starved), flags);
	return c;
}

/* Affinity-changed fallback: pick an allowed online CPU; otherwise enqueue routes the wake. */
static __noinline s32 cake_select_undecided(struct task_struct *p __arg_trusted,
					    s32 prev_cpu)
{
	if (cake_one_word && !cake_allowed(p, prev_cpu)) {
		u64 allowed = p->cpus_ptr->bits[0] & cake_online_word;

		if (allowed) {
			if (cake_cap_tiers)
				allowed = cake_select_nz(allowed & cake_cap_word, allowed);
			return (s32)cake_ctz64(cake_rank_tier(allowed));
		}
	}
	return prev_cpu;
}

/* Cold fixed-home C3 redirect: claim a shallow-idle whole core in home's LLC if available. */
static __noinline s32 cake_fixed_home_c3_redirect(struct task_struct *p __arg_trusted,
						  s32 home, u64 idle_w)
{
	u64 deep = cake_deep_word_llc(cake_llc_of(home));
	u64 cand, shallow;
	u32 rot;

	if (!(deep & cake_own_bit(home)))
		return -1;
	cand = idle_w & ~deep & p->cpus_ptr->bits[0] &
	       cpu_llc_word[(u32)home & (MAX_CPUS - 1)];
	if (cake_cap_tiers && (cake_cap_word & cake_own_bit(home)))
		cand &= cake_cap_word;
	if (!cand)
		return -1;
	rot = cake_rot_info(cake_llc_of(home), (u32)p->pid);
	barrier_var(rot);
	shallow = cand & cake_own_cores(idle_w);
	if (!shallow)
		return -1;
	return cake_claim_ranked(shallow, shallow, 0,
				 CAKE_SITE_TACI_WARM | CAKE_CLAIM_DEEP | CAKE_CLAIM_SNAP,
				 rot);
}

/* Cold fixed-home placement outlined so cake_select_cpu keeps home flags out of its frame. */
__noinline s32 cake_select_fixed_home(struct task_struct *p __arg_trusted,
				      s32 home, s32 prev_cpu)
{
	u64 flags = 0;
	u64 grant, home_min;
	s32 c = home;

	if ((u32)home >= MAX_CPUS)
		return prev_cpu;

	if (cake_one_word) {
		u64 idle_w = cake_idle_word_llc(cake_llc_of(home));

		if (idle_w & cake_own_bit(home)) {
			if (cake_deep_idle_mask) {
				s32 sc = cake_fixed_home_c3_redirect(p, home, idle_w);

				if (sc >= 0) {
					c = sc;
					flags = CAKE_ENQ_IMMED;
					goto place_home;
				}
			}
			if (cake_taci(home, CAKE_SITE_TACI_FIXED)) {
				flags = CAKE_ENQ_IMMED;
				goto place_home;
			}
		}
	} else if (cake_taci(home, CAKE_SITE_TACI_FIXED)) {
		flags = CAKE_ENQ_IMMED;
		goto place_home;
	}
	{
		struct task_struct *hc = cake_cpu_curr_retake(home);

		if (hc && hc != p && !(hc->flags & PF_IDLE) &&
		    (!((u32)hc->scx.flags & CAKE_TASK_QUEUED) || hc->nr_cpus_allowed == 1)) {
			/* A higher class may already have drained the local DSQ. */
			u64 free = cake_idle_word() & p->cpus_ptr->bits[0] &
				   ~(1ULL << (u32)home);
			u64 near = free & cpu_llc_word[(u32)home & (MAX_CPUS - 1)];
			u64 pick = cake_select_nz(near, free);
			u32 pllc = (cake_multi_llc() && pick) ?
				   cake_llc_of((s32)cake_ctz64(pick)) : 0;

			if (!pick ||
			    (c = cake_claim_free(pick, cake_rot_info(pllc, (u32)p->pid))) < 0)
				return cake_allowed(p, prev_cpu) ? prev_cpu : home;
			return cake_select_place(p, c, CAKE_ENQ_IMMED, true);
		}

		/*
		 * A lost claim under the idle task: place at local head with PREEMPT,
		 * keeping retake=0 on idle races; any non-idle occupant gets retake=1
		 * so ops.enqueue reroutes it off the fixed home instead of trapping it
		 * on the home core's continuation DSQ.
		 */
		if (!hc || (hc != p && (hc->nr_cpus_allowed > 1 || (hc->flags & PF_IDLE)))) {
			if (!hc || !(hc->flags & PF_IDLE))
				cake.run[(u32)home & (MAX_CPUS - 1)].retake = 1;
			flags = CAKE_ENQ_PREEMPT;
		}
	}
place_home:
	grant = cake_admit_direct(p, true);
	home_min = ((u64)SLICE_NS >> PROBE_PROTECT_SHIFT) & ~(u64)CAKE_SLICE_TAG_MASK;
	grant = cake_max_s63(grant, home_min);
	cake_dsq_insert_select(p, c, grant, flags);
	return c;
}

/* Cold stage seat retake check outlined from cake_select_cpu. */
static __noinline bool cake_select_seat_retake(struct task_struct *p __arg_trusted,
					       s32 prev_cpu)
{
	struct task_struct *hc;

	if ((u32)prev_cpu >= CPU_WORD_BITS ||
	    cake_seat_held((u32)prev_cpu) ||
	    !cake_seat_owner((u32)prev_cpu, p) ||
	    cake_cpu_irq_bad(prev_cpu) ||
	    !cake_allowed(p, prev_cpu))
		return false;
	hc = cake_cpu_curr_retake(prev_cpu);
	/* Retake needs eligibility, not a price: read one occupant; never stack onto local_dsq. */
	if (hc && ((u32)hc->scx.flags & CAKE_TASK_QUEUED) &&
	    hc->scx.dsq_vtime && hc != p && hc->nr_cpus_allowed > 1 &&
	    !cake_stage(hc) &&
	    (cake_home_crowded || cake_home_cpu(hc) != prev_cpu)) {
		if (cake_local_nr_cpu(prev_cpu))
			return false;
		cake.run[(u32)prev_cpu & (MAX_CPUS - 1)].retake = 1;
		/* ENQ_PREEMPT evicts under enqueue's rq lock; a kick locks it twice. */
		cake_stat_inc(CAKE_SITE_SEAT_RETAKE);
		return true;
	}
	return false;
}

/* PROBE: count a stage home-decline reason; completely DCE'd when probe=0 (0 stack spills). */
static __always_inline void cake_hd_inc(u64 ps, u32 stat)
{
	if (unlikely(cake_tog_probe) && ((u32)ps & (1U << 9)))
		cake_stat_inc_cold(stat);
}

/* PROBE: check if the claimed home CPU is actually running someone or has local queued work. */
static __noinline void cake_probe_home_win(s32 prev_cpu)
{
	struct task_struct *hc = cake_cpu_curr(prev_cpu);

	if (hc && hc->pid) {
		cake_stat_inc_cold(CAKE_STAT_HOME_BUSY);
		cake_probe_busy_flag[bpf_get_smp_processor_id() & (MAX_CPUS - 1)] = 1;
	}
	if (cake_nrq(CAKE_DSQ_LOCAL_ON | (u32)prev_cpu) > 0)
		cake_stat_inc_cold(CAKE_STAT_HOME_LOCALQ);
}

/* Multi-LLC preferred die: pull exiled game/stage threads back when a whole core opens. */
static __noinline bool cake_pref_llc_has_room(const struct task_struct *p __arg_trusted,
					      s32 pcpu, bool stage)
{
	u64 pref = cake_llc_pref_word;
	bool crowded, home_app;
	u64 pw, pc;

	if (p->static_prio > 120)
		return false;
	crowded = READ_ONCE(cake_home_crowded);
	home_app = !crowded && cake_is_home_tgid(p);
	if (!pref && home_app) {
		u64 own_m = READ_ONCE(cake_home_owners);

		if (own_m)
			pref = cpu_llc_word[cake_ctz64(own_m) & (MAX_CPUS - 1)];
	}
	if (!pref || (!stage && !home_app) ||
	    (cpu_llc_word[(u32)pcpu & (MAX_CPUS - 1)] & pref))
		return false;
	pw = cake_idle_word_llc(cake_llc_of((s32)cake_ctz64(pref))) &
	     pref & p->cpus_ptr->bits[0];
	pc = pw ? (cake_own_cores(pw) & pw) : 0;
	if (!pc)
		return false;
	return (home_app || crowded) ? true : (pc & ~READ_ONCE(cake_home_cores)) != 0;
}

/* Lazy C3 check: only touch cpus_ptr/cpu_llc_word when @pcpu is actually in C3 (~13%). */
static __always_inline bool cake_c3_has_shallow(const struct task_struct *p,
						s32 pcpu, u64 idle_w)
{
	u64 deep = cake_deep_word_llc(cake_llc_of(pcpu));
	u64 sh;

	if (!(deep & cake_own_bit(pcpu)))
		return false;
	sh = idle_w & ~deep & p->cpus_ptr->bits[0] &
	     cpu_llc_word[(u32)pcpu & (MAX_CPUS - 1)];
	if (cake_cap_tiers && (cake_cap_word & cake_own_bit(pcpu)))
		sh &= cake_cap_word;
	if (!sh)
		return false;
	return (sh & cake_own_cores(idle_w)) != 0;
}

#define CAKE_HOME_SKIP (1ULL << 63)
#define CAKE_HOME_DROP_IDLE (1ULL << 15)

/* Outlined warm-home validation: bit 63 clear = placed CPU; bit 63 set = skip + updated ps lo16. */
__noinline u64 cake_select_try_home(struct task_struct *p __arg_trusted,
				    u64 ps, u64 idle_w)
{
	if (cake_one_word && !(idle_w & cake_own_bit((s32)(ps >> 32)))) {
		cake_hd_inc(ps, CAKE_STAT_HD_NOTIDLE);
		return CAKE_HOME_SKIP | (ps & 0x7fffULL);
	}
	/* Return exiled game/stage threads from secondary CCDs when a whole core opens. */
	if (cake_multi_llc() &&
	    !(cake_llc_pref_word & cpu_llc_word[(u32)(ps >> 32) & (MAX_CPUS - 1)]) &&
	    (cake_llc_pref_word || READ_ONCE(cake_home_owners)) &&
	    cake_pref_llc_has_room(p, (s32)(ps >> 32), !!((u32)ps & (1U << 9))))
		return CAKE_HOME_SKIP | (ps & 0x7fffULL);
	/* Keep external non-owners off active homes while sharing SMT with same-tgid game workers. */
	if (cake_one_word && !READ_ONCE(cake_home_crowded) &&
	    cake_home_blocks_task(p, (s32)(ps >> 32)))
		return CAKE_HOME_SKIP | (ps & 0x7fffULL);
	if (((u32)ps & (1U << 8)) && !((u32)ps & (1U << 9)) &&
	    !(p->flags & PF_IO_WORKER)) {
		if (unlikely(cake_tog_probe))
			cake_seat_blocks((s32)(ps >> 32), p, CAKE_SITE_LEAK_HOME);
		return CAKE_HOME_SKIP | (ps & 0x7fffULL);
	}
	/* Busy siblings leave warm home unless SMT-saturated at nice <= 0. */
	if (cake_one_word) {
		u64 cores;
		u32 pcpu;

		cake_stat_inc(CAKE_SITE_CORE_CONTENDED);
		cores = cake_own_cores(idle_w);
		pcpu = (u32)(ps >> 32) & (CPU_WORD_BITS - 1);
		if (!(cores & (1ULL << pcpu))) {
			u64 tw, tier_mask;
			bool core_sat;

			barrier_var(pcpu);
			pcpu &= CPU_WORD_BITS - 1;
			tw = cpu_tier_word[pcpu];
			tier_mask = cake_select_nz(tw, cpu_llc_word[pcpu]);
			core_sat = !(cores & p->cpus_ptr->bits[0] & tier_mask);

			if (core_sat)
				ps |= 1U << 12;
			if ((!core_sat || p->static_prio > 120) &&
			    (((u32)ps & (1U << 9)) ||
			     !((p->flags & PF_IO_WORKER) ||
			       cake_subhandoff_on(p, core_sat)))) {
				if ((u32)ps & (1U << 9))
					cake_stat_inc(CAKE_STAT_HD_COREBUSY);
				return CAKE_HOME_SKIP | (ps & 0x7fffULL);
			}
		}
	}
	/* Another task's held seat is not this task's home. */
	if (cake_one_word && cake_seat_blocks((s32)(ps >> 32), p, CAKE_SITE_LEAK_HOME))
		return CAKE_HOME_SKIP | (ps & 0x7fffULL);
	if (unlikely(cake_tog_probe) && ((u32)ps & (1U << 9)))
		cake_stat_inc(CAKE_SITE_STAGE_PROBE);

	/* Single metric read: prove both !starved and !starved_turn on ~95% of wakes. */
	{
		u64 runtime = p->se.sum_exec_runtime;
		u64 run = runtime >> CAKE_RATIO_SHIFT;

		ps &= ~(1ULL << 10);
		if (run) {
			u64 n = p->nvcsw | 1;
			u64 wait = p->sched_info.run_delay >> CAKE_RATIO_SHIFT;
			u64 m = p->sched_info.pcount | 1;

			if (unlikely((wait | (run << 1) | n | m) >> 32)) {
				ps |= 1ULL << 10;
				barrier_var(ps);
				if (cake_starved_turn_wide(p))
					ps |= 1U << 13;
			} else {
				u64 wn = wait * n;
				u64 rm = run * m;

				if (unlikely(wn > rm)) {
					ps |= 1ULL << 10;
					if (wn > (rm << 1))
						ps |= 1U << 13;
				}
			}
		}
		barrier_var(ps);
		if (((u32)ps & (1U << 13)) && !((u32)ps & (1U << 12)) &&
		    !cake_subhandoff_on(p, false)) {
			cake_hd_inc(ps, CAKE_STAT_HD_STARVED);
		} else if (cake_cpu_irq_bad((s32)(ps >> 32))) {
			cake_hd_inc(ps, CAKE_STAT_HD_IRQ);
		} else if (!cake_allowed_fn(p, (s32)(ps >> 32))) {
			cake_hd_inc(ps, CAKE_STAT_HD_AFF);
		} else if (cake_one_word && cake_deep_idle_mask &&
			   cake_c3_has_shallow(p, (s32)(ps >> 32), idle_w)) {
			return CAKE_HOME_SKIP | (ps & 0x7fffULL);
		} else if (!cake_one_word && cake_core_contended((s32)(ps >> 32))) {
			cake_hd_inc(ps, CAKE_STAT_HD_CONTENDED);
		} else if (cake_taci((s32)(ps >> 32), CAKE_SITE_TACI_HOME)) {
			barrier_var(ps);
			if (unlikely(cake_tog_probe))
				cake_probe_home_win((s32)(ps >> 32));
			cake_stat_inc(CAKE_STAT_HOME);
			barrier_var(ps);
			return (u32)cake_select_place(p, (s32)(ps >> 32), CAKE_ENQ_IMMED,
						      !!((u32)ps & (1U << 10)));
		} else {
			cake_hd_inc(ps, CAKE_STAT_HD_NOTIDLE);
			return CAKE_HOME_SKIP | CAKE_HOME_DROP_IDLE | (ps & 0x7fffULL);
		}
	}
	return CAKE_HOME_SKIP | (ps & 0x7fffULL);
}

/* ops.select_cpu: claimed idle CPU, admitted busy home, or prev_cpu, which ops.enqueue pools. */
s32 BPF_STRUCT_OPS(cake_select_cpu, struct task_struct *p, s32 prev_cpu,
		   u64 wake_flags)
{
	/*
	 * Pack prev_cpu (hi 32b) + flags (lo 16b):
	 * bit 8: sync, bit 9: stage, bit 10: maybe_starved, bit 12: core_sat.
	 */
	u64 ps = ((u64)(u32)prev_cpu << 32) |
		 ((u32)!!((u32)wake_flags & CAKE_WAKE_SYNC) << 8) | (1U << 10);
	u64 idle_w = 0;
	s32 c, home;

	barrier_var(ps);
	(void)cake_signal_wake(p, (u32)wake_flags & CAKE_WAKE_TTWU);
	cake_stat_inc(CAKE_STAT_SELECT);

	/* Return to a fixed home first: keeps owners unhijacked without extra idle search. */
	home = cake_one_word && !cake_home_crowded ? cake_home_cpu(p) : -1;
	if (unlikely(home >= 0 && cake_allowed_fn(p, home))) {
		barrier_var(ps);
		return cake_select_fixed_home(p, home, (s32)((s64)ps >> 32));
	}

	if (cake_stage(p))
		ps |= 1U << 9;
	barrier_var(ps);

	/* Seat retake from a non-stage occupant; a bit still up: nothing ran, no occupant read. */
	if (unlikely(((u32)ps & (1U << 9)) &&
		     cake_select_seat_retake(p, (s32)((s64)ps >> 32)))) {
		barrier_var(ps);
		return cake_select_place(p, (s32)((s64)ps >> 32), CAKE_ENQ_PREEMPT, true);
	}

	/* One per-LLC idle snapshot for home test and warm claim; the atomic claim decides. */
	barrier_var(ps);
	if (cake_one_word)
		idle_w = cake_idle_word_llc((u32)(ps >> 32) < CPU_WORD_BITS ?
					    cake_llc_of((s32)(ps >> 32)) : 0);
	barrier_var(ps);
	if (cake_one_word ? (u32)(ps >> 32) < CPU_WORD_BITS : (s32)((s64)ps >> 32) >= 0) {
		u64 hrc = cake_select_try_home(p, ps, idle_w);

		if (!(hrc & CAKE_HOME_SKIP))
			return (s32)(u32)hrc;
		ps = (ps & ~0xffffULL) | (hrc & 0x7fffULL);
		barrier_var(ps);
		if (cake_one_word && (hrc & CAKE_HOME_DROP_IDLE))
			idle_w &= ~cake_own_bit((s32)(ps >> 32));
	}

	/* Claimed warm placement or the pool; nothing unclaimed below. */
	c = cake_claim_warm(p, idle_w);

	if (c < 0)
		return cake_select_undecided(p, (s32)((s64)ps >> 32));
	if (cake_tog_probe)
		cake_probe_x(CAKE_SITE_CLAIM_X, (s32)((s64)ps >> 32), c);
	return cake_select_place(p, c, CAKE_ENQ_IMMED, !!((u32)ps & (1U << 10)));
}

/* Single ranked pick from @w using live LLC whole-core, seat, IRQ and deep-idle words. */
static __noinline s32 cake_pick_one_cold(u64 w, u32 rot_info)
{
	u32 l = cake_multi_llc() ? ((rot_info >> 8) & (MAX_LLCS - 1)) : 0;
	u64 idle = cake_idle_word_llc(l);
	u64 cores, seats;

	w &= idle;
	if (!w)
		return -1;
	cores = cake_own_cores(idle) & w;
	seats = cake_smt_expand(cake_seat_word_llc(l));
	rot_info |= CAKE_ROT_DEEP;
	return cake_pick_cold(w, cores, seats, READ_ONCE(cpu_irq_hot_cores), rot_info);
}

/* Cold fallback past claim_tries on single-LLC: whole core first, shallow C1/C2 tiebreak. */
static __noinline s32 cake_pick_idle_any(struct task_struct *p __arg_trusted)
{
	u32 me = bpf_get_smp_processor_id();
	u64 idle = cake_idle_word_llc(0);
	u64 w = idle & p->cpus_ptr->bits[0];
	u64 cores, ic;

	if (!w)
		return -1;
	{
		u32 r = (cake_cap_tiers && !(w & cake_cap_word)) ?
			cake_cap_e_rot : cake_llc_rot[0];
		u32 seed = ((u32)p->pid + me) & 0xff;
		u32 rot = ((r & 0xff) + (seed & (r >> 8))) & 63;

		/* Pack i (32..63) + rot (24..31) + hit (16) + cpu (0..7) -> 3 callee-saved regs. */
		ic = (u64)rot << 24;
	}
	cores = cake_own_cores(idle) & w;
	barrier_var(ic);
	for (; (ic >> 32) < CPU_WORD_BITS && w; ic += (1ULL << 32)) {
		u64 base = cake_cap_tiers ? cake_select_nz(w & cake_cap_word, w) : w;
		u64 cand = cake_select_nz(base & cores, base);
		u64 hi;
		s32 cpu;

		if (cake_c2_idle_mask)
			cand = cake_select_nz(cand & ~cake_c2_word_llc(0), cand);
		if (cake_deep_idle_mask)
			cand = cake_select_nz(cand & ~cake_deep_word_llc(0), cand);

		barrier_var(ic);
		hi = cand & (~0ULL << ((u32)(ic >> 24) & 63));
		cpu = (s32)cake_ctz64(cake_select_nz(hi, cand));
		ic = (ic & ~0xffffULL) | ((u32)cpu & 0x3f);
		barrier_var(ic);
		if (cake_taci(cpu, CAKE_SITE_TACI_NOTIFY)) {
			ic |= 1ULL << 16;
			break;
		}
		cake_claim_drop(&w, &cores, (u32)ic & 0x3f);
		if (w) {
			u64 live = cake_idle_word_llc(0);

			w &= live;
			cores &= live;
		}
	}
	return (ic & (1ULL << 16)) ? (s32)(ic & 0x3f) : -1;
}

/* Multi-idle Pass-1 IRQ-clean try loop + Pass-2 ranked fallback (3 regs: w, ic, rejected). */
static __noinline s32 cake_pick_idle_multi(u64 w, u64 ic)
{
	u64 rejected = 0;

	barrier_var(ic);
	/* Chronic IRQ sinks rejected in Pass 1; Pass 2 still uses them over queueing. */
	for (; ((ic >> 32) & 0xffULL) < ((ic >> 40) & 0xffULL) && w; ic += (1ULL << 32)) {
		u32 rot = cake_rot_info((u32)((ic >> 16) & 0xfU),
					(u32)((ic >> 24) & 0xffU) +
					(u32)((ic >> 32) & 0xffU));
		s32 cpu = cake_pick_one_cold(w, rot);
		bool bad;

		if (cpu < 0) {
			w = 0;
			break;
		}
		w &= ~(1ULL << ((u32)cpu & 63));
		barrier_var(w);
		ic = (ic & ~0xffULL) | ((u32)cpu & 0x3f);
		barrier_var(ic);
		bad = cake_cpu_irq_bad((s32)((u32)ic & 0x3f));
		barrier_var(ic);
		if (bad) {
			rejected |= 1ULL << ((u32)ic & 0x3f);
			barrier_var(rejected);
			cake_stat_inc(CAKE_SITE_REJ_IRQ);
		} else if (cake_taci((s32)((u32)ic & 0x3f), CAKE_SITE_TACI_NOTIFY)) {
			barrier_var(ic);
			return (s32)((u32)ic & 0x3f);
		}
	}
	/* A preference: never strand work on a die left noisy, reserved or partial. */
	if (w | rejected)
		return cake_claim_ranked(w | rejected, 0, 0,
					 CAKE_SITE_TACI_NOTIFY | CAKE_CLAIM_DEEP |
					 CAKE_CLAIM_SNAP,
					 cake_rot_info((u32)((ic >> 16) & 0xfU),
						       (u32)((ic >> 48) & 0xffU)));
	return -1;
}

/* Idle pick retrying away from chronic IRQ sinks; a noisy CPU still beats queueing. */
__noinline s32 cake_pick_idle_clean(struct task_struct *p __arg_trusted)
{
	s32 cpu;

	if (cake_one_word) {
		u32 prev = (u32)p->thread_info.cpu & (MAX_CPUS - 1);
		u32 llc = cake_llc_of((s32)prev);
		u64 w = cake_idle_word_llc(llc) & p->cpus_ptr->bits[0] & cpu_llc_word[prev];

		/* An empty snapshot ends this search: no ranking or IRQ reads on it. */
		if (!w)
			return -1;
		/* Lone-idle fast path: claim directly without ranking or Pass 2. */
		if (!(w & (w - 1))) {
			cpu = (s32)cake_ctz64(w);
			if (cake_taci(cpu, CAKE_SITE_TACI_NOTIFY))
				return cpu;
			return cake_multi_llc() ? -1 : cake_pick_idle_any(p);
		}
		{
			u32 me = bpf_get_smp_processor_id() & 0xffU;
			u32 pid8;
			u64 ic;

			barrier_var(me);
			pid8 = (u32)p->pid & 0xffU;
			ic = ((u64)pid8 << 48) |
			     ((u64)(cake_claim_tries & 0xffU) << 40) |
			     ((u64)((pid8 + me) & 0xffU) << 24) |
			     ((u64)(llc & 0xfU) << 16);
			cpu = cake_pick_idle_multi(w, ic);
			if (cpu >= 0)
				return cpu;
		}
		/* A die-local pool is offered remotely by its caller. */
		if (cake_multi_llc())
			return -1;
		/* Claims lost past the tries: any idle CPU, a whole core first. */
		return cake_pick_idle_any(p);
	}

	/* Kernel fallback covers wide hosts. */
	cpu = cake_pick_idle(p->cpus_ptr, CAKE_PICK_IDLE_CORE);
	if (cpu < 0)
		cpu = cake_pick_idle(p->cpus_ptr, 0);
	return cpu;
}

/* Claim one CPU of @free; an unclaimed kick races direct placement. */
static __always_inline s32 cake_claim_free(u64 free, u32 rot_info)
{
	return cake_claim_ranked(free, 0, 0,
				 CAKE_SITE_TACI_NOTIFY | CAKE_CLAIM_DEEP | CAKE_CLAIM_SNAP,
				 rot_info);
}

/* No local idle winner: offer one compatible remote CPU the pool; the idle claim bounds fan-out. */
static __noinline bool cake_offer_remote(struct task_struct *p __arg_trusted, s32 tcpu)
{
	u64 w;
	s32 cpu;
	u32 target;

	if (!cake_one_word)
		return false;
	w = cake_idle_word() & p->cpus_ptr->bits[0] &
		~cpu_llc_word[(u32)tcpu & (MAX_CPUS - 1)];
	if (!w)
		return false;
	cpu = cake_claim_free(w, cake_rot_info(cake_llc_of((s32)cake_ctz64(w)), (u32)p->pid));
	if (cpu < 0)
		return false;
	target = (u32)cpu;
	/* LLVM drops the mask, knowing ctz < 64; the verifier sees only < 256. */
	barrier_var(target);
	__atomic_exchange_n(&cake.remote_pool[target & 63].word,
			    (u64)cake_llc_of(tcpu) + 1, __ATOMIC_SEQ_CST);
	cake_kick(cpu, CAKE_KICK_IDLE);
	return true;
}

/* A wake bound to @cpu, keeping its key; @flags: IMMED for a claimed idle CPU, PREEMPT to evict. */
static __always_inline void cake_wake_bind(struct task_struct *p, s32 cpu,
					   u64 slice, u64 vt, u64 flags)
{
	p->scx.dsq_vtime = vt;
	cake_dsq_insert(p, CAKE_DSQ_LOCAL_ON | (u32)cpu, slice,
			CAKE_ENQ_WAKEUP | flags);
}

/* Hunt a mid-slice compute occupant among neighbours; bit 16 of >=0 return marks lazy preempt. */
__noinline s32 cake_wake_probe_neighbors(struct task_struct *p __arg_trusted,
					 u64 protect, u64 now)
{
	/*
	 * Pack hit (bit 63), cand (48..62), protect (20..47), lazy (bit 16), lim (8..15), pi (0..7).
	 * Avoids hoisting any 64-bit mask constant into r9, keeping p, state, now in r6..r9.
	 */
	u64 state = ((u64)((u32)protect & 0x0fffffffU)) << 20;
	u32 lim;

	if (steal_order_live) {
		lim = cake_probe_depth;
		if (lim > CAKE_NEIGHBOUR_PROBE_MAX)
			lim = CAKE_NEIGHBOUR_PROBE_MAX;
		if (lim > nr_steal_cpus)
			lim = nr_steal_cpus;
		state |= (u64)(lim & 0xffU) << 8;
	}
	barrier_var(state);
	cake_tried_inc(bpf_get_smp_processor_id(), CAKE_TRIED_PROBE);
	for (;;) {
		const volatile u16 *order = cpu_steal_order;
		u32 pi = (u32)state & 0xffU;
		u32 tcpu, ix, cand;
		struct task_struct *cc;
		bool lazy;

		if (pi >= ((u32)(state >> 8) & 0xffU))
			break;
		tcpu = (u32)p->thread_info.cpu;
		/* Loader's order, same die first: cpu+1 wraps into the other die. */
		if (tcpu >= STEAL_SPAN)
			break;
		/* Compare on the scaled register: no later bound carries back. */
		ix = tcpu * STEAL_SPAN + pi;
		barrier_var(ix);
		if (ix >= STEAL_SPAN * STEAL_SPAN)
			break;
		barrier_var(order);
		cand = order[ix] & 0x7fffU;
		state <<= 16;
		barrier_var(state);
		state = ((state >> 16) + 1ULL) | ((u64)cand << 48);
		barrier_var(state);
		if (!cake_allowed_fn(p, (s32)((state >> 48) & 0x7fffU)))
			continue;
		barrier_var(state);
		cc = cake_cpu_curr((s32)((state >> 48) & 0x7fffU));
		lazy = cake_enq_preempt_vs(p, cc) != CAKE_ENQ_PREEMPT;
		state &= ~0x10000ULL;
		if (lazy)
			state |= 0x10000ULL;
		barrier_var(state);
		if (cake_wake_preempt(p, cc,
				      cake_pack_wp_arg((s32)((state >> 48) & 0x7fffU),
						       (u32)((state >> 20) & 0x0fffffffU)),
				      now)) {
			state |= 1ULL << 63;
			break;
		}
	}
	if (!(state & (1ULL << 63)))
		return -1;
	if (unlikely(cake_tog_probe)) {
		cake_stat_inc_cold(CAKE_SITE_PROBE_FIRED);
		cake_probe_x(CAKE_SITE_PROBE_FIRED_X,
			     (s32)p->thread_info.cpu, (s32)((state >> 48) & 0x7fffU));
	}
	return (s32)(((state >> 48) & 0x7fffU) | (state & 0x10000ULL));
}

#define CAKE_WP_CHECK_LOCAL (1ULL << 31)

/* Place a pool-bound wake. @protect[0..30] sizes wake_protect; bit 31 checks local rq->curr. */
__noinline s32 cake_wake_place(struct task_struct *p __arg_trusted,
			       u64 protect, u64 vt)
{
	u64 pf = (u32)protect;
	struct task_struct *curr = NULL;
	s32 dst;
	u32 db;
	u64 now;

	barrier_var(pf);
	dst = cake_pick_idle_clean(p);
	if (dst >= 0) {
		if (unlikely(cake_tog_probe)) {
			cake_stat_inc_cold(CAKE_SITE_NOTIFY_KICK);
			cake_probe_x(CAKE_SITE_NOTIFY_KICK_X,
				     (s32)p->thread_info.cpu, dst);
		}
		db = (u32)dst & 0x7fffU;
		goto bind;
	}

	/* Decide now: fetch clock before curr so curr never crosses a call. */
	now = cake_now_rq(CAKE_SITE_KT_OCCUPANT);
	if ((pf & CAKE_WP_CHECK_LOCAL) || !bpf_ksym_exists(scx_bpf_cpu_curr))
		curr = cake_cpu_curr((s32)p->thread_info.cpu);
	if (cake_enq_preempt_vs(p, curr) != CAKE_ENQ_PREEMPT)
		pf |= 1ULL << 32;
	barrier_var(pf);
	if (cake_wake_preempt(p, curr,
			      cake_pack_wp_arg((s32)p->thread_info.cpu,
					       cake_wake_protect(PREEMPT_PROTECT_SHIFT,
								 (u32)pf & 0x7fffffffU)),
			      now)) {
		db = ((u32)p->thread_info.cpu & 0x7fffU) |
		     ((pf & (1ULL << 32)) ? 0x20000U : 0x10000U);
		goto bind;
	}
	barrier_var(pf);
	dst = cake_wake_probe_neighbors(p, cake_wake_protect(PROBE_PROTECT_SHIFT,
							     (u32)pf & 0x7fffffffU), now);
	if (dst >= 0) {
		db = ((u32)dst & 0x7fffU) | ((dst & 0x10000) ? 0x20000U : 0x10000U);
		goto bind;
	}

	/* Undecided: the pool, then the search only the insert can make complete. */
	cake_pool_insert(p, (s32)p->thread_info.cpu, cake_task_slice(p), vt,
			 CAKE_ENQ_WAKEUP);	/* PRIQ reads no positional bit */
	dst = cake_pick_idle_clean(p);
	if (dst >= 0) {
		cake_kick(dst, CAKE_KICK_IDLE);
		return 0;
	}
	if (cake_multi_llc())
		cake_offer_remote(p, (s32)p->thread_info.cpu);
	return 0;

bind:
	barrier_var(db);
	{
		u64 sl = cake_task_slice(p);
		u64 bflags = !(db >> 16) ? CAKE_ENQ_IMMED :
			     ((db & 0x20000U) ? CAKE_ENQ_PREEMPT_LAZY : CAKE_ENQ_PREEMPT);

		cake_wake_bind(p, (s32)(db & 0x7fffU), sl, vt, bflags);
	}
	return 0;
}

/* The wake half of ops.enqueue. Global for its own register budget; s32: pre-6.19 rejects void. */
__noinline s32 cake_enqueue_wake(struct task_struct *p __arg_trusted, s32 tcpu)
{
	struct task_struct *curr = cake_cpu_curr(tcpu);

	/* Self-race: waking what this CPU still switches out (ttwu wakelist); the hottest path. */
	if (curr == p) {
		u64 slice = cake_admit_direct(p, true);

		cake_qmark_mark((u32)tcpu, p->nr_cpus_allowed > 1);
		cake_dsq_insert_vtime(p, (u64)(u32)tcpu, slice, p->scx.dsq_vtime,
				      CAKE_ENQ_WAKEUP);
		return 0;
	}

	/* cake_wake_place: a claimed idle CPU, a yielding occupant, or the pool. */
	{
		u64 vt;
		u64 slice = cake_wake_admit(p, &vt);

		cake_wake_place(p, (slice & 0x7fffffffULL) | CAKE_WP_CHECK_LOCAL, vt);
	}
	return 0;
}

/* select_cpu never runs for a one-CPU wake: its home claim, screened by the LLC idle word. */
static __always_inline bool cake_pinned_claim(s32 cpu)
{
	if (cake_one_word && (u32)cpu < CPU_WORD_BITS &&
	    !(cake_idle_word_llc(cake_llc_of(cpu)) & (1ULL << (u32)cpu)))
		return false;
	return cake_taci(cpu, CAKE_SITE_TACI_PINNED);
}

/* True only when an ENQ_IMMED dispatch bounced off a newly-busy scx CPU (not RT release). */
static __always_inline bool cake_reenq_is_immed(const struct task_struct *p, u64 enq_flags)
{
	u64 mask = CAKE_TASK_REENQ_MASK;

	return mask && (enq_flags & CAKE_ENQ_REENQ) &&
	       (p->scx.flags & mask) == CAKE_TASK_REENQ_IMMED;
}

/* True when a running IMMED task was pushed off its CPU by a higher scheduling class (7.3+/7.4+). */
static __always_inline bool cake_reenq_is_preempted(const struct task_struct *p, u64 enq_flags)
{
	u64 mask = CAKE_TASK_REENQ_MASK;

	return mask && (enq_flags & CAKE_ENQ_REENQ) &&
	       (p->scx.flags & mask) == CAKE_TASK_REENQ_PREEMPTED;
}

/* No other CPU may steal a pinned wake: preempt by sleep depth @d, read before the insert. */
static __noinline bool cake_pinned_wake_preempt(struct task_struct *p __arg_trusted,
						s32 tcpu, u64 d, u64 slice)
{
	u64 clive;
	u64 lo, pvt, vs;

	if (unlikely(p->policy == SCHED_BATCH || p->policy == SCHED_IDLE))
		return false;
	clive = cake_occupant_live_pinned(p, tcpu);
	if (!clive)
		return false;

	vs = SLICE_NS;
	lo = cake.frontier.word - vs;
	pvt = lo - vs + cake_delta_clamp(d + vs);

	/* The margin is the wakee's own slice, so a microsecond sleeper can still win. */
	return time_before(pvt + slice, clive);
}

/* Outlined kthread wake path; returns false when caller must invoke cake_enqueue_wake (depth 8). */
__noinline bool cake_enqueue_kthread(struct task_struct *p __arg_trusted,
				     u64 enq_flags)
{
	/* A one-CPU task can land only on its own CPU: nothing to pick. */
	s32 kcpu = p->nr_cpus_allowed > 1 ? cake_pick_idle_clean(p) : -1;
	u64 kflags = enq_flags;

	if (kcpu >= 0)
		kflags |= CAKE_ENQ_IMMED;
	else if (p->nr_cpus_allowed == 1 &&
		 cake_pinned_wake_preempt(p, (s32)p->thread_info.cpu,
					  p->scx.dsq_vtime - (cake.frontier.word - SLICE_NS),
					  (u64)SLICE_NS >> 3)) {
		cake_stat_inc(CAKE_SITE_PINNED_PREEMPT);
		kflags |= CAKE_ENQ_PREEMPT;
	}

	/* No idle claim: the pool bounds the wait by vtime, not the occupant's slice. */
	if (kcpu < 0 && p->nr_cpus_allowed > 1) {
		cake_stat_inc(CAKE_SITE_KT_POOL);
		return false;
	}

	if (unlikely(cake_tog_probe)) {
		cake_stat_inc_cold(CAKE_SITE_KT_LOCAL);
		if (kcpu >= 0)
			cake_probe_x(CAKE_SITE_KT_LOCAL_X, (s32)p->thread_info.cpu, kcpu);
	}
	/* The key only: a kthread's grant is the flat slice. */
	cake_admit_kthread(p);
	cake_dsq_insert(p, CAKE_DSQ_LOCAL_ON |
			   (u32)(kcpu >= 0 ? kcpu : (s32)p->thread_info.cpu),
			   CAKE_FLAT_SLICE_NS, kflags);
	return true;
}

/* Outlined forced requeue / retake reroute: 1 placed, 0 pooled (kick_idle), -1 wake_place. */
static __noinline s32 cake_enqueue_requeue(struct task_struct *p __arg_trusted,
					   u64 vt, u64 enq_flags)
{
	s32 dst;
	u64 pflags;

	/* Stop LLVM CSE from hoisting (enq_flags & CAKE_ENQ_REENQ) into a 5th live register. */
	barrier_var(enq_flags);
	if (cake_tog_probe && !(enq_flags & CAKE_ENQ_REENQ))
		cake_stat_inc(CAKE_SITE_SEAT_REROUTE);
	/* 7.3+/7.4+ ENQ_IMMED bounce on a fixed home: reclaim home instead of exiling. */
	if (cake_one_word && !READ_ONCE(cake_home_crowded) &&
	    cake_reenq_is_immed(p, enq_flags)) {
		s32 tcpu = (s32)p->thread_info.cpu;

		if (cake_home_cpu(p) == tcpu && cake_allowed(p, tcpu)) {
			struct task_struct *ohc = cake_cpu_curr(tcpu);

			if (!ohc || (ohc != p &&
				     ((u32)ohc->scx.flags & CAKE_TASK_QUEUED) &&
				     ohc->nr_cpus_allowed > 1)) {
				dst = (s32)p->thread_info.cpu;
				cake.run[(u32)dst & (MAX_CPUS - 1)].retake = 1;
				pflags = (enq_flags & ~CAKE_ENQ_IMMED) | CAKE_ENQ_PREEMPT;
				goto place;
			}
		}
	}
	/* A claimed idle CPU serves the evictee; RT-preempted IMMED hunts compute first. */
	dst = cake_pick_idle_clean(p);
	barrier_var(enq_flags);
	if (dst >= 0) {
		cake_stat_inc(CAKE_STAT_POOL_DIRECT);
		pflags = enq_flags | CAKE_ENQ_IMMED;
		goto place;
	}
	if (cake_reenq_is_preempted(p, enq_flags) &&
	    (p->static_prio < 120 ||
	     (cake_one_word && !READ_ONCE(cake_home_crowded) &&
	      cake_home_cpu(p) >= 0)))
		return -1;
	{
		u64 slice = cake_task_slice(p);

		if (!((u32)enq_flags & CAKE_ENQ_WAKEUP) && cake_is_hog(p)) {
			vt += CAKE_HOG_HORIZON_NS;
			slice |= CAKE_HORIZON_TAG;
		}
		cake_pool_insert(p, (s32)p->thread_info.cpu, slice, vt, enq_flags);
	}
	return 0;

place:
	p->scx.dsq_vtime = vt;
	cake_dsq_insert(p, CAKE_DSQ_LOCAL_ON | (u32)dst, cake_task_slice(p), pflags);
	return 1;
}

/* Outlined anti-collision handler: returns true if preempted directly, false if pooled. */
static __noinline bool cake_enqueue_collision(struct task_struct *p __arg_trusted,
					      struct task_struct *hc, u64 enq_flags)
{
	s32 tcpu = (s32)p->thread_info.cpu;
	u64 slice;

	/* No claim here (deferred-local lane): the grant, then the pool. */
	if (unlikely(cake_tog_probe))
		cake_probe_grant(hc, tcpu);
	/* Past its grant, the occupant yields now; elevated-nice and seated stages stay. */
	if (!(enq_flags & CAKE_ENQ_REENQ) &&
	    ((u32)hc->scx.flags & CAKE_TASK_QUEUED) && hc->scx.dsq_vtime &&
	    !(hc->static_prio < 120 && p->static_prio > hc->static_prio) &&
	    !((u32)tcpu < CPU_WORD_BITS && cake_seat_owner((u32)tcpu, hc)) &&
	    (cake_home_crowded || cake_home_cpu(hc) != tcpu) &&
	    !cake_grant_left(hc, tcpu)) {
		cake_stat_inc(CAKE_SITE_EXPIRY_PREEMPT);
		cake_dsq_insert(p, CAKE_DSQ_LOCAL_ON | (u32)p->thread_info.cpu,
				cake_admit_direct(p, true),
				enq_flags | CAKE_ENQ_PREEMPT);
		return true;
	}
	slice = cake_admit_direct(p, true);
	cake_pool_insert(p, (s32)p->thread_info.cpu, slice, p->scx.dsq_vtime, enq_flags);
	return false;
}

/* Outlined pinned-wake fast lane: direct local_on or own-DSQ insert + optional kick (1 slice). */
__noinline s32 cake_enqueue_pinned(struct task_struct *p __arg_trusted,
				   u64 enq_flags)
{
	u32 tcpu = (u32)p->thread_info.cpu & (MAX_CPUS - 1);
	/* Pack slice (16..47), preempt (bit 13), qempty (bit 12), tcpu (0..11) into one u64. */
	u64 ste = tcpu | ((u32)!cake_qmark_test(tcpu) << 12);
	u64 lo, vt;

	barrier_var(ste);
	/* Under this rq lock a clear mark proves the own queue empty. */
	if ((ste & (1ULL << 12)) && cake_pinned_claim((s32)(ste & (MAX_CPUS - 1)))) {
		cake_stat_inc(CAKE_SITE_PINNED_CLAIM);
		lo = READ_ONCE(cake.frontier.word) - SLICE_NS;
		p->scx.dsq_vtime = lo + cake_delta_clamp(p->scx.dsq_vtime - lo);
		barrier_var(ste);
		cake_dsq_insert(p, CAKE_DSQ_LOCAL_ON | (ste & (MAX_CPUS - 1)),
				cake_task_slice(p), enq_flags | CAKE_ENQ_IMMED);
		return 0;
	}
	ste |= cake_task_slice(p) << 16;
	barrier_var(ste);
	if (cake_pinned_wake_preempt(p, (s32)(ste & (MAX_CPUS - 1)),
				     p->scx.dsq_vtime - (READ_ONCE(cake.frontier.word) - SLICE_NS),
				     ste >> 16)) {
		if (ste & (1ULL << 12)) {
			cake_stat_inc(CAKE_SITE_PINNED_PREEMPT);
			lo = READ_ONCE(cake.frontier.word) - SLICE_NS;
			p->scx.dsq_vtime = lo + cake_delta_clamp(p->scx.dsq_vtime - lo);
			barrier_var(ste);
			cake_dsq_insert(p, CAKE_DSQ_LOCAL_ON | (ste & (MAX_CPUS - 1)),
					ste >> 16, enq_flags |
					(p->static_prio > 120 ?
					 CAKE_ENQ_PREEMPT_LAZY : CAKE_ENQ_PREEMPT));
			return 0;
		}
		ste |= 1ULL << 13;
	}
	/* A user DSQ ignores ENQ_PREEMPT: verdict before the insert, kick after. */
	barrier_var(ste);
	cake_qmark_mark((u32)ste & (MAX_CPUS - 1), false);
	lo = READ_ONCE(cake.frontier.word) - SLICE_NS;
	vt = lo + cake_delta_clamp(p->scx.dsq_vtime - lo);
	barrier_var(ste);
	cake_dsq_insert_vtime(p, ste & (MAX_CPUS - 1), ste >> 16, vt, enq_flags);
	if (ste & (1ULL << 13)) {
		cake_stat_inc(CAKE_SITE_PINNED_PREEMPT);
		cake_stat_inc(CAKE_SITE_PINNED_KICK);
		barrier_var(ste);
		cake_kick((s32)(ste & (MAX_CPUS - 1)), cake_kick_preempt_flag(p));
	}
	return 0;
}

/* Outlined displaced continuation: 1 direct-dispatched, 0 pooled, -1 own DSQ. */
static __noinline s32 cake_enqueue_cont(struct task_struct *p __arg_trusted,
					u64 vt, u64 enq_flags)
{
	if (!cake_one_word ||
	    (cake_idle_word_llc(cake_llc_of((s32)p->thread_info.cpu)) &
	     p->cpus_ptr->bits[0])) {
		s32 idle = cake_pick_idle_clean(p);

		if (idle >= 0) {
			p->scx.dsq_vtime = vt;
			cake_dsq_insert(p, CAKE_DSQ_LOCAL_ON | (u32)idle,
					cake_task_slice(p),
					enq_flags | CAKE_ENQ_IMMED);
			return 1;
		}
	}
	if (cake_one_word && cake_is_hog(p) && !READ_ONCE(cake_home_crowded) &&
	    cake_home_blocks_task(p, (s32)p->thread_info.cpu) &&
	    cake_home_cpu(p) != (s32)p->thread_info.cpu) {
		u64 slice = cake_task_slice(p) | CAKE_HORIZON_TAG;

		vt += CAKE_HOG_HORIZON_NS;
		cake_pool_insert(p, (s32)p->thread_info.cpu, slice, vt, enq_flags);
		return 0;
	}
	return -1;
}

/* Outlined continuation / requeue arm: 1 handled, 0 kick_idle, 2 kick_idle + pooled. */
__noinline s32 cake_enqueue_own(struct task_struct *p __arg_trusted,
				u64 enq_flags)
{
	u64 lo = cake.frontier.word - SLICE_NS;
	u64 rlo = lo - (CAKE_SLEEPER_DOSE((u64)SLICE_NS) &
			-(u64)!!(enq_flags & CAKE_ENQ_REENQ));
	u64 vt = rlo + cake_delta_clamp(p->scx.dsq_vtime - rlo);
	s32 tcpu = (s32)p->thread_info.cpu;
	u64 slice;

	if (unlikely(p->nr_cpus_allowed > 1 &&
		     ((enq_flags & CAKE_ENQ_REENQ) ||
		      ((u32)tcpu < CPU_WORD_BITS &&
		       cake.run[(u32)tcpu & (MAX_CPUS - 1)].retake &&
		       !cake_seat_owner((u32)tcpu, p))))) {
		s32 rc = cake_enqueue_requeue(p, vt, enq_flags);

		if (rc > 0)
			return 1;
		if (rc < 0) {
			cake_wake_place(p, cake_protect_budget(p) & 0x7fffffffULL, vt);
			return 1;
		}
		return 2;
	}

	/* put_prev serves its queue next: no kick; defer smask when local_dsq is empty. */
	if (!((u32)enq_flags & CAKE_ENQ_WAKEUP) && cake_task_on_cpu(p) &&
	    !cake_qmark_test((u32)tcpu) && !cake_pool_pending(cake_llc_of(tcpu))) {
		bool mig = p->nr_cpus_allowed > 1;

		cake_qmark_mark((u32)p->thread_info.cpu, false);
		slice = cake_task_slice(p);
		if (cake_is_hog(p)) {
			vt += CAKE_HOG_HORIZON_NS;
			slice |= CAKE_HORIZON_TAG;
		}
		cake_dsq_insert_vtime(p, (u64)(u32)p->thread_info.cpu, slice, vt, enq_flags);
		if (!cake_local_nr_cpu((s32)p->thread_info.cpu)) {
			cake_stat_inc(CAKE_SITE_KICK_ALONE);
			return 1;
		}
		if (mig)
			cake_smark_set((u32)p->thread_info.cpu);
		return 0;
	}
	if (!((u32)enq_flags & CAKE_ENQ_WAKEUP) &&
	    p->nr_cpus_allowed > 1 &&
	    (!cake_one_word ||
	     (cake_idle_word_llc(cake_llc_of(tcpu)) & p->cpus_ptr->bits[0]) ||
	     (cake_is_hog(p) && !READ_ONCE(cake_home_crowded) &&
	      cake_home_blocks_task(p, tcpu)))) {
		s32 crc = cake_enqueue_cont(p, vt, enq_flags);

		if (crc > 0)
			return 1;
		if (!crc)
			return 2;
	}

	cake_qmark_mark((u32)p->thread_info.cpu, p->nr_cpus_allowed > 1);
	slice = cake_task_slice(p);
	if (!((u32)enq_flags & CAKE_ENQ_WAKEUP) && cake_is_hog(p)) {
		vt += CAKE_HOG_HORIZON_NS;
		slice |= CAKE_HORIZON_TAG;
	}
	cake_dsq_insert_vtime(p, (u64)(u32)p->thread_info.cpu, slice, vt, enq_flags);
	return 0;
}

/* ops.enqueue: queue on the owner, except kthread and starved wakes, collisions and requeues. */
void BPF_STRUCT_OPS(cake_enqueue, struct task_struct *p, u64 enq_flags)
{
	s32 idle, orc;
	bool pooled = false;

	/* A pooled or horizon-biased task re-enqueued before it ran (property change, requeue). */
	cake_pool_seen(p);
	cake_horizon_unbias(p);

	/* Kernel-thread wakes to the local DSQ: the scx watchdog rides unbound kworkers. */
	if (unlikely(((u32)enq_flags & CAKE_ENQ_WAKEUP) && (p->flags & PF_KTHREAD))) {
		if (!cake_enqueue_kthread(p, enq_flags))
			cake_enqueue_wake(p, (s32)p->thread_info.cpu);
		return;
	}

	/* A turn-starved wake goes to wake placement; one-CPU tasks take the continuation arm. */
	if (((u32)enq_flags & CAKE_ENQ_WAKEUP) && p->nr_cpus_allowed > 1) {
		if (cake_starved_turn(p)) {
			cake_enqueue_wake(p, (s32)p->thread_info.cpu);
			return;
		}
		/* Anti-collision: home held by an equally served peer; idle skips straight to wake. */
		{
			struct task_struct *hc = cake_cpu_curr((s32)p->thread_info.cpu);

			if (!hc || (hc->flags & PF_IDLE)) {
				cake_enqueue_wake(p, (s32)p->thread_info.cpu);
				return;
			}
			if (hc != p && !cake_starved(hc)) {
				if (cake_enqueue_collision(p, hc, enq_flags))
					return;
				pooled = true;
				/* A CPU idling between pick and insert read the pool empty: search. */
				goto kick_idle;
			}
		}
	}

	/* Pinned-CPU wakeup fast lane: bypasses general continuation/requeue vt setup. */
	if (((u32)enq_flags & CAKE_ENQ_WAKEUP) && p->nr_cpus_allowed == 1) {
		cake_enqueue_pinned(p, enq_flags);
		return;
	}

	orc = cake_enqueue_own(p, enq_flags);
	if (orc == 1)
		return;
	pooled = orc == 2;

kick_idle:

	/* Core's activate path wakes an idle owner, the only CPU a one-CPU task's pick names. */
	idle = (p->nr_cpus_allowed > 1 &&
		(!cake_one_word ||
		 (cake_idle_word_llc(cake_llc_of((s32)p->thread_info.cpu)) &
		  p->cpus_ptr->bits[0])))
	       ? cake_pick_idle_clean(p) : -1;
	if (idle >= 0) {
		cake_kick(idle, CAKE_KICK_IDLE);
		return;
	}
	if (pooled && cake_multi_llc())
		cake_offer_remote(p, (s32)p->thread_info.cpu);
}

/* PROBE: count a steal attempt from @idx by die relation; outlined so steal_one stays 0-spill. */
static __noinline void cake_probe_steal_cold(u32 ucpu, u32 idx)
{
	cake_stat_inc_cold(CAKE_SITE_STEAL_MOVED);
	if (cake_cross_llc((s32)ucpu, (s32)idx))
		cake_stat_inc_cold(CAKE_SITE_STEAL_MOVED_X);
}

/* Shared steal-move body deduplicating both ring loops with <= 3 live registers across calls. */
__noinline bool cake_ring_steal_one(u32 ucpu, u32 idx, s32 d)
{
	if (unlikely(cake_tog_probe))
		cake_probe_steal_cold(ucpu, idx);
	if (d == 1) {
		u32 slot = idx & (MAX_CPUS - 1);
		u64 g;

		barrier_var(slot);
		g = READ_ONCE(cake.run[slot & (MAX_CPUS - 1)].qgen);
		if (cake_move_to_local(idx, (s32)ucpu, 1)) {
			slot = idx & (MAX_CPUS - 1);
			barrier_var(slot);
			if (READ_ONCE(cake.run[slot & (MAX_CPUS - 1)].qgen) == g)
				cake_smark_clear(idx);
			return true;
		}
		return false;
	}
	return cake_move_to_local(idx, (s32)ucpu, d);
}

/* Ring steal from cpu+1; smask gates thieves so stale owner qmask bits stay off this walk. */
__noinline bool cake_ring_walk(u32 ucpu)
{
	/* Separate from ucpu < STEAL_SPAN so verifier DCEs the wide fallback loop on <=128-CPU hosts. */
	if (steal_order_live) {
		/* Pack ucpu (high 32b) + i (low 32b) into one register across calls. */
		u64 ui = (u64)ucpu << 32;

		if (ucpu >= STEAL_SPAN)
			return false;
		barrier_var(ui);
		/* One precomputed locality order avoids verifier-multiplying scan loops. */
		for (; (u32)ui < STEAL_SPAN; ui++) {
			u32 i = (u32)ui;
			u32 row = (u32)(ui >> 32);
			u32 idx;
			s32 d;

			if (i >= nr_steal_cpus)
				break;
			/* LLVM drops the mask after the compare; a global proves the index on its own. */
			barrier_var(row);
			row &= STEAL_SPAN - 1;
			idx = cpu_steal_order[row * STEAL_SPAN + i];
			if (cake_one_word ? !(READ_ONCE(cake.smask[0]) & (1ULL << idx)) :
					    !cake_smark_test(idx))
				continue;
			barrier_var(ui);
			d = cake_nrq(idx);
			if (d <= 0)
				continue;
			/* Across a die, only a head a slice behind the frontier pays the fabric. */
			if (cake_cross_llc((s32)(u32)(ui >> 32), (s32)idx)) {
				struct task_struct *h = cake_dsq_peek((u64)idx);

				if (!h || !time_before(h->scx.dsq_vtime + SLICE_NS,
						       cake.frontier.word))
					continue;
			}
			if (cake_ring_steal_one((u32)(ui >> 32), idx, d))
				return true;
		}
		return false;
	}

	{
		u32 cw = (u32)-1;	/* which smask word `m` holds; none yet */
		u64 m = 0;
		u64 ui = ((u64)ucpu << 32) | 1ULL;

		barrier_var(ui);
		for (; (u32)ui < MAX_CPUS; ui++) {
			u32 i = (u32)ui;
			u32 nr = nr_cpu_span;
			u32 idx, wi;
			s32 d;

			if (i >= nr)
				break;
			idx = (u32)(ui >> 32) + i;
			if (idx >= nr)
				idx -= nr;
			wi = (idx >> 6) & (QMASK_WORDS - 1);
			if (wi != cw) {
				cw = wi;
				m = READ_ONCE(cake.smask[wi]);
			}
			if (!(m & (1ULL << (idx & 63))))
				continue;
			/* Invalidate word cache on hit so cw and m stay dead across calls. */
			cw = (u32)-1;
			barrier_var(ui);
			d = cake_nrq(idx);
			if (d <= 0)
				continue;
			if (cake_ring_steal_one((u32)(ui >> 32), idx, d))
				return true;
		}
	}

	return false;
}

/* Nothing marked anywhere is one word read in the caller's frame, not a call into the walk. */
static __always_inline bool cake_ring_steal(u32 ucpu)
{
	if (cake_one_word &&
	    !(READ_ONCE(cake.smask[0]) & ~(1ULL << ucpu)))
		return false;
	return cake_ring_walk(ucpu);
}

/* Has the global wake queue gone unserved for a full WALL-clock window? */
static __noinline bool cake_wake_starved(u32 llc)
{
	return time_before(cake.pool[llc & (MAX_LLCS - 1)].served +
			   WAKE_STARVE_WALL_NS, cake_now_rq(CAKE_SITE_KT_WAKECLOCK));
}

/* Record that someone served the global wake queue, coalescing stamps within 1 ms. */
static __noinline void cake_wake_serve_stamp(u32 llc)
{
	struct cake_llc_slot *ws = &cake.pool[llc & (MAX_LLCS - 1)];
	u64 now = cake_this_rq_clock(CAKE_SITE_KT_WAKECLOCK);

	if (!ws->served || time_before(ws->served + NSEC_PER_MSEC, now)) {
		cake_stat_inc(CAKE_SITE_WAKE_SERVED_ST);
		ws->served = now;
	}
}

/* An empty pool is served; store at half a window old: a blind store is an RFO per switch. */
static __noinline void cake_wake_idle_stamp(u32 llc)
{
	u64 now = cake_this_rq_clock(CAKE_SITE_KT_WAKECLOCK);
	struct cake_llc_slot *ws = &cake.pool[llc & (MAX_LLCS - 1)];

	if (time_before(ws->served + WAKE_STARVE_REFRESH_NS, now)) {
		cake_stat_inc(CAKE_SITE_WAKE_SERVED_ST);
		ws->served = now;
	}
}

/* No clock on the both-empty path: this CPU's run stamp says when the serve stamp is stale. */
static __always_inline void cake_wake_idle_refresh(u32 llc, u32 ucpu)
{
	u64 served = cake.pool[llc & (MAX_LLCS - 1)].served;
	u64 seen = cake.run[ucpu & (MAX_CPUS - 1)].stamp;

	if (time_before(served + WAKE_STARVE_REFRESH_NS, seen))
		cake_wake_idle_stamp(llc);
}

/* Other dies' pools: only a head a slice behind the frontier, or a pool unserved for the wall. */
__noinline bool cake_llc_pool_rescue(u32 own, s32 cpu)
{
	/* Pack d (32..63), nllcs (26..31), own (21..25), cpu (5..20), and i (0..4) into one reg. */
	u32 nllcs = nr_llcs;
	u64 st = ((u64)(nllcs > MAX_LLCS ? MAX_LLCS : nllcs) << 26) |
		 ((u64)(own & 0x1fU) << 21) |
		 (((u64)(u32)cpu & 0xffffULL) << 5);

	barrier_var(st);
	for (; (st & 0x1fULL) < ((st >> 26) & 0x3fULL) && (st & 0x1fULL) < MAX_LLCS;
	     st = (st & 0xffffffffULL) + 1ULL) {
		u32 i = (u32)(st & 0xfULL);
		struct task_struct *h;

		if (i == (u32)((st >> 21) & 0x1fULL) || !cake.pool[i].mark)
			continue;
		barrier_var(st);
		h = cake_dsq_peek(cake_pool_dsq(i));
		if (!h) {
			cake_wake_mark_retire((u32)(st & 0xfULL));
			continue;
		}
		if (time_before(h->scx.dsq_vtime + SLICE_NS, cake.frontier.word) ||
		    cake_wake_starved((u32)(st & 0xfULL))) {
			s32 d = cake_nrq(cake_pool_dsq((u32)(st & 0xfULL)));
			bool claimed;

			st = (st & 0xffffffffULL) | ((u64)(u32)d << 32);
			barrier_var(st);
			claimed = cake_pool_claim((u32)(st & 0xfULL));
			barrier_var(st);
			if (cake_pool_serve_claimed(claimed,
						    (u32)(st & 0xfULL),
						    (s32)((st >> 5) & 0xffffULL),
						    (s32)(st >> 32))) {
				cake_wake_serve_stamp((u32)(st & 0xfULL));
				return true;
			}
		}
	}
	return false;
}

/* An offered pool is eligible at once; cleared even on failure, so no stale offer remains. */
static __noinline bool cake_take_remote(u32 cpu)
{
	u64 offer;
	u32 llc;

	if (!cake_one_word || cpu >= CPU_WORD_BITS)
		return false;
	if (!cake.remote_pool[cpu & 63].word)
		return false;
	offer = __atomic_exchange_n(&cake.remote_pool[cpu & 63].word, 0,
				    __ATOMIC_SEQ_CST);
	if (!offer || offer > nr_llcs)
		return false;
	llc = (u32)(offer - 1) & (MAX_LLCS - 1);
	if (llc == cake_llc_of((s32)cpu))
		return false;
	if (!cake_pool_serve(cake_pool_dsq(llc), llc, (s32)cpu,
			     cake_nrq(cake_pool_dsq(llc))))
		return false;
	cake_wake_serve_stamp(llc);
	return true;
}

/* Nothing has landed yet: the insert lands after its op returns, so kick self and pick again. */
static __noinline void cake_pending_spin(u32 ucpu)
{
	struct cake_run_slot *rs = &cake.run[ucpu & (MAX_CPUS - 1)];

	/* The bound ends the kick storm only: cake_pool_unserved clears a count outliving it. */
	if (rs->pend_spin < CAKE_PEND_SPIN_MAX) {
		rs->pend_spin++;
		cake_stat_inc(CAKE_SITE_PEND_KICK);
		/* PREEMPT: a refilled prev would keep the CPU and the kick never reach dispatch. */
		cake_kick((s32)ucpu, CAKE_KICK_PREEMPT);
	}
}

/* No token is the common case: one line read in the caller's frame. */
static __always_inline void cake_pending_wait(u32 ucpu, u32 llc)
{
	if (cake_pool_unserved(llc))
		cake_pending_spin(ucpu);
	else if (unlikely(cake.run[ucpu & (MAX_CPUS - 1)].pend_spin))
		cake.run[ucpu & (MAX_CPUS - 1)].pend_spin = 0;
}

/* Both-empty exit: retire a stale mark, refresh the stamp, steal, rescue or wait on the token. */
__noinline bool cake_dispatch_empty(u32 ucpu)
{
	bool multi = cake_multi_llc();

	if (multi)
		cake_wake_mark_retire(cake_llc_of((s32)ucpu));
	cake_wake_idle_refresh(cake_llc_of((s32)ucpu), ucpu);
	if (cake_ring_steal(ucpu) ||
	    (multi && cake_llc_pool_rescue(cake_llc_of((s32)ucpu), (s32)ucpu)))
		return true;
	cake_pending_wait(ucpu, cake_llc_of((s32)ucpu));
	return false;
}

/* This CPU took its pool's head: stamp the serve; PROBE counts it, and a head from another die. */
static __always_inline void cake_pool_served(u32 ucpu, u32 llc)
{
	u32 slot;

	cake_wake_serve_stamp(llc);
	if (cake_tog_probe) {
		cake_stat_inc(CAKE_SITE_POOL_SERVED);
		slot = ucpu & (MAX_CPUS - 1);
		barrier_var(slot);	/* keep the mask on the load's register */
		if (cake_probe_pool_x[slot])
			cake_stat_inc(CAKE_SITE_POOL_SERVED_X);
	}
}

/* Cold idle-CPU claim for dispatch seat-decline / pool-forward (avoids duplicating pick_cold). */
__noinline s32 cake_dispatch_claim_idle(u64 free, u32 rot_info)
{
	u32 l = cake_multi_llc() ? ((rot_info >> 8) & (MAX_LLCS - 1)) : 0;
	u32 seed = rot_info & 0xff;
	u64 idle, cores, ic;

	barrier_var(l);
	l &= MAX_LLCS - 1;
	idle = cake_idle_word_llc(l);
	free &= idle;
	if (!free)
		return -1;
	if (cake_cap_tiers)
		free = cake_select_nz(free & cake_cap_word, free);
	{
		u32 r = (cake_cap_tiers && !(free & cake_cap_word)) ?
			cake_cap_e_rot : cake_llc_rot[l];
		u32 rot = ((r & 0xff) + (seed & (r >> 8))) & 63;

		/* Pack i (32..63) + rot (24..31) + llc (17..20) + hit (16) + c (0..7). */
		ic = ((u64)rot << 24) | ((u64)l << 17);
	}
	cores = cake_own_cores(idle) & free;
	barrier_var(ic);
	for (; (ic >> 32) < cake_claim_tries && free; ic += (1ULL << 32)) {
		u64 cand = cake_select_nz(free & cores, free);
		u32 dl = (u32)(ic >> 17) & (MAX_LLCS - 1);
		u64 hi;
		s32 c;

		if (cake_c2_idle_mask)
			cand = cake_select_nz(cand & ~cake_c2_word_llc(dl), cand);
		if (cake_deep_idle_mask)
			cand = cake_select_nz(cand & ~cake_deep_word_llc(dl), cand);

		barrier_var(ic);
		hi = cand & (~0ULL << ((u32)(ic >> 24) & 63));
		c = (s32)cake_ctz64(cake_select_nz(hi, cand));
		ic = (ic & ~0xffffULL) | ((u32)c & 0x3f);
		barrier_var(ic);
		if (cake_taci(c, CAKE_SITE_TACI_NOTIFY)) {
			ic |= 1ULL << 16;
			break;
		}
		cake_claim_drop(&free, &cores, (u32)ic & 0x3f);
		if (free) {
			u32 cur_l = cake_multi_llc() ?
				    ((u32)(ic >> 17) & (MAX_LLCS - 1)) : 0;
			u64 live = cake_idle_word_llc(cur_l);

			free &= live;
			cores &= live;
		}
	}
	return (ic & (1ULL << 16)) ? (s32)(ic & 0x3f) : -1;
}

/* Cold held-seat decline outlined from cake_dispatch_search; ulf packs flags|llc|ucpu. */
static __noinline bool cake_dispatch_seat_decline(u32 ulf, u64 wake_mask)
{
	u64 idle_w = cake_idle_word_llc((ulf >> 16) & 0xffU);
	u64 reserved, free;
	u32 ucpu;
	bool has_wake;

	if (ulf & (2U << 24))
		idle_w &= cake_own_cores(idle_w);
	barrier_var(ulf);
	ucpu = ulf & 0xffffU;
	has_wake = !!(ulf & (1U << 24));
	reserved = cake_seat_word_llc((ulf >> 16) & 0xffU) |
		   (READ_ONCE(cake_home_crowded) ? 0 : READ_ONCE(cake_home_cores));
	/* A free CPU on this die only; pool work is never kicked across the L3. */
	free = idle_w & ~reserved & cpu_llc_word[ucpu & (MAX_CPUS - 1)];

	/* Kick where the head can run: else it strands for the watchdog. */
	if (has_wake)
		free &= wake_mask;
	if (free && (has_wake || (READ_ONCE(cake.smask[0]) & ~(1ULL << ucpu)))) {
		s32 c;

		cake_stat_inc(CAKE_SITE_LEAK_DISPATCH);
		barrier_var(ulf);
		/* The seat waits for its holder; a head past the wall is served. */
		if (!((ulf & (1U << 24)) && cake_wake_starved((ulf >> 16) & 0xffU))) {
			barrier_var(ulf);
			c = cake_dispatch_claim_idle(free,
						     cake_rot_info((ulf >> 16) & 0xffU,
								   ulf & 0xffffU));

			/* No claim won: the seat serves the head itself. */
			if (c >= 0) {
				cake_stat_inc(CAKE_SITE_SEAT_DECLINE);
				cake_kick(c, CAKE_KICK_IDLE);
				return true;
			}
		}
	}
	return false;
}

/* Cold pool-head forward outlined from cake_dispatch_search. */
static __noinline void cake_dispatch_pool_forward(u32 ucpu, u64 pool)
{
	struct task_struct *wake = cake_dsq_peek(pool);

	if (wake) {
		u32 llc = cake_llc_of((s32)ucpu);
		u64 can = cake_idle_word_llc(llc) & wake->cpus_ptr->bits[0] &
			  cpu_llc_word[ucpu & (MAX_CPUS - 1)] &
			  ~(1ULL << ucpu);
		u64 reserved = cake_seat_word_llc(llc) |
			       (READ_ONCE(cake_home_crowded) ? 0 : READ_ONCE(cake_home_cores));

		can = cake_select_nz(can & ~reserved, can);
		if (can) {
			s32 c = cake_dispatch_claim_idle(can, cake_rot_info(llc, ucpu));

			if (c >= 0) {
				cake_stat_inc(CAKE_SITE_POOL_FORWARD);
				cake_kick(c, CAKE_KICK_IDLE);
			}
		}
	}
}

/* Deduplicated pool move: d >= 0 uses caller's count; d < 0 rechecks pending and nrq. */
__noinline bool cake_dispatch_try_pool(u32 ucpu, s32 d)
{
	u32 llc = cake_llc_of((s32)ucpu);

	if (d < 0) {
		if (!cake_pool_pending(llc))
			return false;
		d = cake_nrq(cake_pool_dsq(llc));
		if (d <= 0)
			return false;
		llc = cake_llc_of((s32)ucpu);
	}
	if (cake_pool_serve(cake_pool_dsq(llc), llc, (s32)ucpu, d)) {
		cake_pool_served(ucpu, cake_llc_of((s32)ucpu));
		return true;
	}
	return false;
}

/* Deduplicated own-DSQ move: d >= 0 is first try (heals smask/clears on miss); d < 0 is second. */
__noinline bool cake_dispatch_try_own(u32 ucpu, s32 d)
{
	if (d < 0) {
		d = cake_nrq((u64)ucpu);
		if (d > 0 && cake_move_to_local((u64)ucpu, (s32)ucpu, d)) {
			if (d == 1)
				cake_qmark_publish(ucpu, false);
			return true;
		}
		return false;
	}
	if (cake_move_to_local((u64)ucpu, (s32)ucpu, d)) {
		if (d == 1) {
			cake_qmark_publish(ucpu, false);
		} else if (d > 2) {
			cake_smark_set(ucpu);
		} else {
			struct task_struct *rem = cake_dsq_peek((u64)ucpu);

			if (rem && rem->nr_cpus_allowed > 1)
				cake_smark_set(ucpu);
		}
		return true;
	}
	if (!cake_nrq((u64)ucpu))
		cake_qmark_publish(ucpu, false);
	return false;
}

/* Live vtime of runnable same-CPU prev if eligible to keep running (< 750 us); 0 otherwise. */
static __noinline u64 cake_prev_live_vtime(struct task_struct *prev __arg_trusted, s32 cpu)
{
	u32 ucpu = (u32)cpu;
	struct cake_run_slot *rs;
	u64 ran, now, live;
	u32 cidx;

	if (ucpu != bpf_get_smp_processor_id())
		return 0;
	if (prev->policy == SCHED_BATCH || prev->policy == SCHED_IDLE)
		return 0;
	/* Compute hogs yield to the pool on slice expiry rather than defeating cake_hog_cap. */
	if (cake_is_hog(prev))
		return 0;
	if (!cake_allowed(prev, cpu))
		return 0;
	rs = &cake.run[ucpu & (MAX_CPUS - 1)];
	if (rs->retake)
		return 0;
	if (unlikely(rs->yielded)) {
		rs->yielded = 0;
		return 0;
	}
	if (cake_one_word && ucpu < CPU_WORD_BITS && cake_seat_held(ucpu))
		return 0;
	if (!prev->scx.dsq_vtime)
		return 0;
	barrier();
	if (rs->pid != (u64)(u32)prev->pid)
		return 0;
	barrier();
	/* same_cpu is proven above: read local rq->scx.clock directly (0 TSC read). */
	now = cake_this_rq_clock(CAKE_SITE_KT_OCCUPANT);
	barrier_var(ucpu);
	rs = &cake.run[ucpu & (MAX_CPUS - 1)];
	ran = cake_delta_clamp(now - rs->stamp);
	if (ran + CAKE_EXEC_SLICE_FLOOR_NS >= ((u64)SLICE_NS >> 2))
		return 0;
	cidx = cake_recip_index(prev);
	rs->cidx = cidx;
	live = cake_scale_vtime_add(prev->scx.dsq_vtime, cake_scale_cap(ran, ucpu), cidx);
	return live ? live : 1;
}

/* Keep prev ahead of @own only when @own is migratable, not higher-prio, and trails by 375 us. */
static __always_inline bool cake_keep_beats_own(u32 ucpu, u64 keep_live,
						const struct task_struct *own)
{
	u32 prev_prio;
	u64 margin;

	if (own->nr_cpus_allowed <= 1)
		return false;
	prev_prio = cake.run[ucpu & (MAX_CPUS - 1)].cidx + STATIC_PRIO_BASE;
	if ((u32)own->static_prio < prev_prio)
		return false;
	margin = (u32)own->static_prio > prev_prio ? 0 : ((u64)SLICE_NS >> 3);
	return time_before(keep_live + margin, own->scx.dsq_vtime);
}

/* Linearly maps q in [0..16] to vtime handicap in [SLICE_NS .. SLICE_NS>>3]; 0 DIV. */
static __always_inline u64 cake_penalty_from_q16(u32 q)
{
	u64 span = (u64)SLICE_NS - ((u64)SLICE_NS >> 3);

	return (u64)SLICE_NS - (((u64)q * span) >> CAKE_RAMP_SHIFT);
}

/* Pre-extracted @wq form so duel computes wake's hog ramp once without extra live regs. */
static __always_inline bool cake_keep_beats_wake_q(u32 ucpu, u64 keep_live,
						   const struct task_struct *wake, u32 wq)
{
	u32 prev_prio = cake.run[ucpu & (MAX_CPUS - 1)].cidx + STATIC_PRIO_BASE;
	u64 keep_penalty = 0;

	if ((u32)wake->static_prio < prev_prio)
		return false;
	if ((u32)wake->static_prio == prev_prio) {
		if (wake->policy == SCHED_BATCH || wake->policy == SCHED_IDLE) {
			keep_penalty = (u64)SLICE_NS >> 3;
		} else {
			if (!wq)
				return false;
			keep_penalty = cake_penalty_from_q16(wq);
		}
	}
	return time_before(keep_live + keep_penalty, wake->scx.dsq_vtime);
}

/* Slice-expired prev yields unconditionally to <=SLICE_NS>>2 wakes; 16-step ramp to SLICE_NS>>3. */
static __always_inline __attribute__((unused))
bool cake_keep_beats_wake(u32 ucpu, u64 keep_live, const struct task_struct *wake)
{
	u32 prev_prio = cake.run[ucpu & (MAX_CPUS - 1)].cidx + STATIC_PRIO_BASE;
	u32 wq;

	if ((u32)wake->static_prio < prev_prio)
		return false;
	wq = ((u32)wake->static_prio == prev_prio &&
	      wake->policy != SCHED_BATCH && wake->policy != SCHED_IDLE &&
	      (u32)wake->static_prio <= 120) ?
	     cake_hog_ramp_q16(wake) : CAKE_RAMP_MAX;
	return cake_keep_beats_wake_q(ucpu, keep_live, wake, wq);
}

static __always_inline u64 cake_pool_vs_own_qw(u32 own_q, const struct task_struct *wake,
					       u32 wq)
{
	u32 wake_q;

	if (!own_q || wake->static_prio > 120 ||
	    wake->policy == SCHED_BATCH || wake->policy == SCHED_IDLE)
		return SLICE_NS;
	wake_q = CAKE_RAMP_MAX - wq;
	if (!wake_q)
		return SLICE_NS;
	return cake_penalty_from_q16(own_q < wake_q ? own_q : wake_q);
}

/* Monotonic own-vs-pool handicap from pre-extracted own hog ramp @own_q (0 when nice < 0). */
static __always_inline u64 cake_pool_vs_own_q(u32 own_q, const struct task_struct *wake)
{
	if (!own_q || wake->static_prio > 120 ||
	    wake->policy == SCHED_BATCH || wake->policy == SCHED_IDLE)
		return SLICE_NS;
	return cake_pool_vs_own_qw(own_q, wake, cake_hog_ramp_q16(wake));
}

/* Monotonic own-vs-pool handicap: SLICE_NS default, tapering to SLICE_NS>>3 as own->hog & wake->light. */
static __always_inline __attribute__((unused))
u64 cake_pool_vs_own_penalty(const struct task_struct *own,
			     const struct task_struct *wake)
{
	u32 own_q = own->static_prio < 120 ? 0 : cake_hog_ramp_q16(own);

	return cake_pool_vs_own_q(own_q, wake);
}

/* Pool-only dispatch arm: 1 served, 0 seat declined, -1 keep_running won, -2 move missed. */
__noinline s32 cake_dispatch_pool_only(u64 cw, u64 keep_live)
{
	u32 ucpu = (u32)cw;
	bool check_decline = cake_one_word && ucpu < CPU_WORD_BITS &&
			     (cake_seat_held(ucpu) ||
			      (!READ_ONCE(cake_home_crowded) &&
			       (READ_ONCE(cake_home_cores) & (1ULL << ucpu))));

	if (check_decline) {
		struct task_struct *wake =
			cake_dsq_peek(cake_pool_dsq(cake_llc_of((s32)ucpu)));
		u64 wake_mask = wake ? wake->cpus_ptr->bits[0] : ~0ULL;
		u32 dflags = (u32)(wake != NULL);
		u32 ulf, hslot;

		ucpu = (u32)cw;
		hslot = ucpu & (CPU_WORD_BITS - 1);
		barrier_var(hslot);
		hslot &= CPU_WORD_BITS - 1;
		if (cake_multi_llc() && wake && !cake_seat_held(ucpu) &&
		    !(READ_ONCE(cake_home_owners) & (1ULL << hslot)) &&
		    wake->static_prio <= 120 &&
		    (u32)wake->tgid == READ_ONCE(cake_home_tgid[hslot]))
			dflags |= 2U;
		if (cake_tog_probe) {
			s32 wcpu = wake ? (s32)wake->thread_info.cpu : -1;
			u32 slot = ucpu & (MAX_CPUS - 1);

			barrier_var(slot);
			cake_probe_pool_x[slot] =
				wcpu >= 0 && cake_cross_llc(wcpu, (s32)ucpu);
			cw |= 1ULL << 62;
		}
		ulf = (dflags << 24) | (cake_llc_of((s32)ucpu) << 16) | (ucpu & 0xffffU);
		barrier_var(cw);
		if (cake_dispatch_seat_decline(ulf, wake_mask))
			return 0;
	} else if (keep_live) {
		struct task_struct *wake;
		u32 wq;
		bool keep_ok;

		barrier_var(cw);
		wake = cake_dsq_peek(cake_pool_dsq(cake_llc_of((s32)(u32)cw)));
		barrier_var(cw);
		wq = (wake && (u32)wake->static_prio <= 120) ?
		     cake_hog_ramp_q16(wake) : CAKE_RAMP_MAX;
		barrier_var(cw);
		keep_ok = wake && cake_keep_beats_wake_q((u32)cw, keep_live, wake, wq);

		if (cake_tog_probe) {
			s32 wcpu = wake ? (s32)wake->thread_info.cpu : -1;
			u32 slot = (u32)cw & (MAX_CPUS - 1);

			barrier_var(slot);
			cake_probe_pool_x[slot] =
				wcpu >= 0 && cake_cross_llc(wcpu, (s32)(u32)cw);
			cw |= 1ULL << 62;
		}
		if (keep_ok)
			cw |= 1ULL << 61;
		barrier_var(cw);
		if ((cw & (1ULL << 61)) && !cake_wake_starved(cake_llc_of((s32)(u32)cw)))
			return -1;
	}
	if (cake_tog_probe && !(cw & (1ULL << 62))) {
		struct task_struct *h =
			cake_dsq_peek(cake_pool_dsq(cake_llc_of((s32)(u32)cw)));
		u32 slot = (u32)cw & (MAX_CPUS - 1);

		barrier_var(slot);
		cake_probe_pool_x[slot] =
			h && cake_cross_llc((s32)h->thread_info.cpu, (s32)(u32)cw);
	}
	if (cake_dispatch_try_pool((u32)cw, (s32)(u32)(cw >> 32) & 0x3fffffff))
		return 1;
	return -2;
}

/* Both-queues dispatch duel: 1 served, -1 keep_running won, 0 both moves missed. */
__noinline s32 cake_dispatch_duel(u64 cow, u64 keep_live)
{
	struct task_struct *own = cake_dsq_peek((u64)(cow & 0xfffULL));
	u64 own_vt = 0;
	struct task_struct *wake;

	/* Pack own traits in cow 52..62 so @own dies before the pool peek. */
	if (own) {
		u32 oq = own->static_prio < 120 ? 0 : cake_hog_ramp_q16(own);

		own_vt = own->scx.dsq_vtime;
		cow |= (1ULL << 52) | ((u64)(oq & 0x1fU) << 54);
		if (own->nr_cpus_allowed > 1)
			cow |= 1ULL << 62;
		if (keep_live && cake_keep_beats_own((u32)(cow & 0xfffULL), keep_live, own))
			cow |= 1ULL << 53;
	}
	barrier_var(cow);
	wake = cake_dsq_peek(cake_pool_dsq(cake_llc_of((s32)(cow & 0xfffULL))));
	if (cake_tog_probe) {
		u32 slot = (u32)(cow & 0xfffULL) & (MAX_CPUS - 1);

		barrier_var(slot);
		cake_probe_pool_x[slot] =
			wake && cake_cross_llc((s32)wake->thread_info.cpu,
					       (s32)(cow & 0xfffULL));
	}
	if (!wake) {
		if (keep_live && (cow & (1ULL << 52)) && (cow & (1ULL << 53)))
			return -1;
	} else {
		u32 wq = (u32)wake->static_prio <= 120 ?
			 cake_hog_ramp_q16(wake) : CAKE_RAMP_MAX;

		cow |= 1ULL << 60;
		if (keep_live && (!(cow & (1ULL << 52)) || (cow & (1ULL << 53))) &&
		    cake_keep_beats_wake_q((u32)(cow & 0xfffULL), keep_live, wake, wq))
			cow |= 1ULL << 59;
		if (!(cow & (1ULL << 52))) {
			cow |= 1ULL << 61;
		} else {
			u32 own_q = (u32)((cow >> 54) & 0x1fULL);
			u64 pen = cake_pool_vs_own_qw(own_q, wake, wq);

			if (time_before(wake->scx.dsq_vtime + pen, own_vt))
				cow |= 1ULL << 61;
		}
	}
	/* @wake, @keep_live, @own_vt and @own_q are all dead here: only @cow crosses calls below. */
	cow &= ~(0x1fULL << 54);
	barrier_var(cow);
	if (cow & (1ULL << 60)) {
		bool starved = (!(cow & (1ULL << 61)) || (cow & (1ULL << 59))) ?
			       cake_wake_starved(cake_llc_of((s32)(cow & 0xfffULL))) : false;

		if ((cow & (1ULL << 59)) && !starved)
			return -1;
		if ((cow & (1ULL << 61)) || starved) {
			if (cake_dispatch_try_pool((u32)(cow & 0xfffULL),
						   (s32)((cow >> 12) & 0xfffffULL))) {
				if (cow & (1ULL << 62))
					cake_smark_set((u32)(cow & 0xfffULL));
				return 1;
			}
			if (cake_dispatch_try_own((u32)(cow & 0xfffULL), -1))
				return 1;
			return 0;
		}
	}
	if (cake_dispatch_try_own((u32)(cow & 0xfffULL),
				  (s32)((cow >> 32) & 0xfffffULL)) ||
	    cake_dispatch_try_pool((u32)(cow & 0xfffULL), -1))
		return 1;
	return 0;
}

/*
 * Earliest vtime of {own queue, pool}, then the ring steal.
 * Returns 1 if dispatched, -1 if keep_running kept prev ahead of waiting work, 0 if idle/empty.
 */
__noinline s32 cake_dispatch_search(s32 cpu, u64 keep_live)
{
	/* Pack own_n (32..51), wake_n (12..31), and ucpu (0..11) into one u64 register. */
	u64 cow = (u32)cpu & 0xfffU;
	u32 llc, own_n = 0, wake_n;

	if (cake_multi_llc() && cake_take_remote((u32)cow))
		return 1;

	/* A clear mark proves it empty: inserts set it under this lock, only we clear. */
	if (cake_qmark_test((u32)cow)) {
		s32 on = cake_nrq(cow & 0xfffULL);

		if (on > 0)
			own_n = (u32)on > 0xfffffU ? 0xfffffU : (u32)on;
		else
			cake_qmark_publish((u32)cow, false);
	}
	cow |= (u64)own_n << 32;
	barrier_var(cow);
	/* A zero token proves the pool empty; a raised one may be a task not yet run. */
	llc = cake_llc_of((s32)(cow & 0xfffULL));
	{
		bool pend = cake_pool_pending(llc);
		s32 wn;

		if (!(cow >> 32) && !pend)
			goto empty_exit;
		wn = pend ? cake_nrq(cake_pool_dsq(llc)) : 0;
		wake_n = wn > 0 ? ((u32)wn > 0xfffffU ? 0xfffffU : (u32)wn) : 0;
	}
	if (!((cow >> 32) | wake_n))
		goto empty_exit;
	cow |= (u64)wake_n << 12;
	barrier_var(cow);

	/* Test before set: an unconditional store took the shared line every dispatch. */
	if (wake_n)
		cake_wake_mark_set(cake_llc_of((s32)(cow & 0xfffULL)));

	if (!(cow >> 32)) {
		s32 prc = cake_dispatch_pool_only((((cow >> 12) & 0xfffffULL) << 32) |
						  (cow & 0xfffULL),
						  keep_live);

		if (prc >= -1)
			return prc;
	} else if (!((cow >> 12) & 0xfffffULL)) {
		u32 ucpu = (u32)(cow & 0xfffULL);

		if (cake_multi_llc())
			cake_wake_mark_retire(cake_llc_of((s32)ucpu));
		cake_wake_idle_refresh(cake_llc_of((s32)ucpu), ucpu);
		if (keep_live) {
			struct task_struct *own = cake_dsq_peek((u64)(cow & 0xfffULL));

			if (own && cake_keep_beats_own((u32)(cow & 0xfffULL), keep_live, own))
				return -1;
		}
		if (cake_dispatch_try_own((u32)(cow & 0xfffULL),
					  (s32)((cow >> 32) & 0xfffffULL)) ||
		    cake_dispatch_try_pool((u32)(cow & 0xfffULL), -1))
			return 1;
	} else {
		s32 drc = cake_dispatch_duel(cow, keep_live);

		if (drc)
			return drc;
	}

	/* Moves failed: head not runnable here. Re-peek, wake may be NULL or stale; forward it. */
	if (unlikely(cake_one_word))
		cake_dispatch_pool_forward((u32)(cow & 0xfffULL),
					   cake_pool_dsq(cake_llc_of((s32)(cow & 0xfffULL))));

	return (cake_ring_steal((u32)(cow & 0xfffULL)) ||
		(cake_multi_llc() &&
		 cake_llc_pool_rescue(cake_llc_of((s32)(cow & 0xfffULL)),
				      (s32)(cow & 0xfffULL)))) ? 1 : 0;

empty_exit:
	return cake_dispatch_empty((u32)(cow & 0xfffULL)) ? 1 : 0;
}

/* The idle bit is set first: an insert that read it old raised the token seen here. */
static __always_inline void cake_idle_interlock(s32 cpu)
{
	if (cake_pool_unserved(cake_llc_of(cpu))) {
		cake_stat_inc(CAKE_SITE_UI_KICK);
		scx_bpf_kick_cpu(cpu, 0);
	}
}

/* Publish @bit in @cpu's LLC slot, then re-read its pool: pairs with cake_pool_pending_inc. */
static __always_inline void cake_own_idle_set(u64 bit, s32 cpu)
{
	CAKE_RMW_FULL(or, &cake_own_idle[cake_llc_of(cpu)].word, bit);
	barrier();
	cake_idle_interlock(cpu);
}

/* Skip the locked op when a prior claim already cleared @bit (~99% of claimed wakes). */
static __always_inline void cake_own_idle_clear(u64 bit, s32 cpu)
{
	u64 *w = &cake_own_idle[cake_llc_of(cpu)].word;

	if (READ_ONCE(*w) & bit)
		__atomic_fetch_and(w, ~bit, __ATOMIC_RELAXED);
}

/* Is @cpu's occupant its idle task? Core scheduling dispatches for a sibling from this CPU. */
static __always_inline bool cake_cpu_runs_idle(s32 cpu, bool same_cpu)
{
	struct task_struct *curr;

	if (likely(same_cpu))
		return bpf_get_current_task_btf()->flags & PF_IDLE;
	curr = cake_cpu_curr(cpu);
	return curr && (curr->flags & PF_IDLE);
}

/* A re-pick has no ops.update_idle: restore the bit of a CPU staying idle after a lost claim. */
static __always_inline void cake_own_idle_rearm(s32 cpu, bool same_cpu)
{
	/* pend_spin already kicked this CPU to re-enter dispatch: skip redundant idle+ui_kick. */
	if (unlikely(cake.run[(u32)cpu & (MAX_CPUS - 1)].pend_spin))
		return;
	if (!cake_cpu_runs_idle(cpu, same_cpu) ||
	    (cake_idle_word_llc(cake_llc_of(cpu)) & cake_own_bit(cpu)) ||
	    cake_local_nr_self(cpu, same_cpu))
		return;
	cake_own_idle_set(cake_own_bit(cpu), cpu);
}

/* Outlined idle rearm so cake_dispatch keeps the fast-empty bypass spill-free. */
static __noinline void cake_dispatch_idle_rearm(s32 cpu, bool same_cpu)
{
	cake_own_idle_rearm(cpu, same_cpu);
}

/* ops.dispatch: run the search; with nothing anywhere, refill prev rather than idle. */
void BPF_STRUCT_OPS(cake_dispatch, s32 cpu, struct task_struct *prev)
{
	/* Pack keep_running flag in bit 31 with cpu in bits 0..15 so dispatch stays 0/0 spills. */
	u32 ucpu = (u32)cpu & 0xffff;
	bool same_cpu, queued;

	barrier_var(ucpu);
	/* Fast-empty check avoids calling cake_dispatch_search when all masks are clear. */
	if (cake_one_word && !cake_multi_llc() &&
	    !READ_ONCE(cake.run[ucpu & (MAX_CPUS - 1)].qmarked) &&
	    !(READ_ONCE(cake.smask[0]) & ~cake_own_bit((s32)ucpu)) &&
	    !READ_ONCE(cake.pool[0].counts)) {
		u32 slot = ucpu & (MAX_CPUS - 1);

		if (unlikely(cake.run[slot].pend_spin))
			cake.run[slot].pend_spin = 0;
		if (unlikely(cake.run[slot].yielded))
			cake.run[slot].yielded = 0;
		cake_wake_idle_refresh(0, slot);
	} else {
		u64 keep_live = 0;
		s32 drc;

		/* Compute live vtime only for runnable same-CPU prev; idle wakes pay 0 insns. */
		if (prev && ((u32)prev->scx.flags & CAKE_TASK_QUEUED))
			keep_live = cake_prev_live_vtime(prev, (s32)ucpu);
		drc = cake_dispatch_search((s32)ucpu, keep_live);
		if (drc > 0) {
			if (cake_one_word && prev && ((u32)prev->scx.flags & CAKE_TASK_QUEUED) &&
			    ucpu == bpf_get_smp_processor_id())
				cake_own_idle_clear(cake_own_bit((s32)ucpu), (s32)ucpu);
			return;
		}
		if (drc < 0)
			ucpu |= 1U << 31;
	}
	barrier_var(ucpu);
	same_cpu = (ucpu & 0xffff) == bpf_get_smp_processor_id();
	/* A sibling's core pick can drop the rq lock mid-search: prev may no longer run there. */
	queued = prev && ((u32)prev->scx.flags & CAKE_TASK_QUEUED) && same_cpu;

	/* Bypass hides the exit from idle, and a CPU-bound prev may never idle to repair the bit. */
	if (cake_one_word && queued)
		cake_own_idle_clear(cake_own_bit((s32)(ucpu & 0xffff)), (s32)(ucpu & 0xffff));

	/* A local insert mid-dispatch skipped its preempt: refill only if nothing landed. */
	if (queued && !cake_local_nr_self((s32)(ucpu & 0xffff), true)) {
		u64 slice = cake_task_slice(prev);

		if (ucpu & (1U << 31)) {
			u64 ran = cake_delta_clamp(
				cake_this_rq_clock(CAKE_SITE_KT_OCCUPANT) -
				cake.run[ucpu & (MAX_CPUS - 1)].stamp);
			u64 cap = (u64)SLICE_NS >> 2;
			u64 rem = (ran + CAKE_EXEC_SLICE_FLOOR_NS < cap ?
				   cap - ran : (u64)CAKE_EXEC_SLICE_FLOOR_NS) &
				  ~(u64)CAKE_SLICE_TAG_MASK;

			slice = cake_min_s63(slice, rem);
		}
		cake_set_slice(prev, slice);
		return;
	}
	if (cake_one_word)
		cake_dispatch_idle_rearm((s32)(ucpu & 0xffff), same_cpu);
}

/* ops.yield: give the slice up only to waiting work; with no op every yield runs dispatch. */
bool BPF_STRUCT_OPS(cake_yield, struct task_struct *from, struct task_struct *to)
{
	struct rq *rq;
	u32 cpu;

	if (to)
		return false;
	cpu = bpf_get_smp_processor_id();
	rq = bpf_this_cpu_ptr(&runqueues);
	/* Own-queue and local tasks all count on this rq; pooled ones may not. */
	if (rq->scx.nr_running > 1 || cake_pool_pending(cake_llc_of((s32)cpu)) ||
	    (cake_multi_llc() && cake_one_word && cpu < CPU_WORD_BITS &&
	     cake.remote_pool[cpu & 63].word)) {
		cake_stat_inc(CAKE_SITE_YIELD_GIVE);
		cake.run[cpu & (MAX_CPUS - 1)].yielded = 1;
		cake_set_slice(from, 0);
	} else {
		cake_stat_inc(CAKE_SITE_YIELD_KEEP);
	}
	return false;
}

/* PROBE census: releases by arrival path, burst band and reason; holds by band. */
u64 cake_release_census[CAKE_RELEASE_PATHS][CAKE_RELEASE_BANDS]
	__attribute__((aligned(STATE_SLOT_BYTES)));
u64 cake_release_reason[CAKE_RELEASE_REASONS] __attribute__((aligned(STATE_SLOT_BYTES)));
u64 cake_acquire_hist[CAKE_RELEASE_BANDS] __attribute__((aligned(STATE_SLOT_BYTES)));

/* log2 band of @ns above @shift, saturating at @bands - 1. */
static __always_inline u32 cake_log2_band(u64 ns, u32 shift, u32 bands)
{
	u64 v = ns >> shift;
	u32 b = 0;

	while (b < bands - 1 && (v >> (b + 1)))
		b++;
	return b;
}

static __always_inline u32 cake_release_band(u64 ns)
{
	return cake_log2_band(ns, CAKE_RELEASE_BAND_SHIFT, CAKE_RELEASE_BANDS);
}

/* PROBE: log2 histograms of what the fixed thresholds stand for; nothing in BPF reads them. */
u64 cake_hist[MAX_CPUS][CAKE_HIST_KINDS][CAKE_HIST_BANDS]
	__attribute__((aligned(STATE_SLOT_BYTES)));

static __noinline void cake_hist_add(u32 kind, u64 ns)
{
	u32 kb = ((kind & (CAKE_HIST_KINDS - 1)) << 8) |
		 cake_log2_band(ns, CAKE_HIST_SHIFT, CAKE_HIST_BANDS);
	u32 c;

	barrier_var(kb);
	c = bpf_get_smp_processor_id() & (MAX_CPUS - 1);
	cake_hist[c][(kb >> 8) & (CAKE_HIST_KINDS - 1)][kb & (CAKE_HIST_BANDS - 1)]++;
}

/* A direct placement's wait from enqueue stamp to this run; a pooled task's includes its queue. */
static __noinline void cake_probe_hop(struct task_struct *p, u64 now)
{
	u64 lq;

	if (!(p->scx.flags & CAKE_TASK_IMMED))
		return;
	if (!bpf_core_field_exists(p->sched_info.last_queued))
		return;
	lq = p->sched_info.last_queued;
	if (lq && now > lq)
		cake_hist_add(CAKE_HIST_HOP, now - lq);
}

/* PROBE: at block, the mean burst and, after a wake, the quantum just used. */
static __noinline void cake_probe_quantum(struct task_struct *p, u64 used, bool woke)
{
	u64 burst = cake_burst_ns(p);

	if (woke)
		cake_hist_add(CAKE_HIST_HANDOFF, used);
	cake_hist_add(CAKE_HIST_BURST, burst);
}

/* PROBE: count the release by path, burst band and reason; stamp it for the acquire. */
static __noinline void cake_probe_release(s32 cpu, struct scx_cpu_release_args *args)
{
	struct cake_run_slot *rs = &cake.run[(u32)cpu & (MAX_CPUS - 1)];
	struct task_struct *d = args->task;
	u32 path = !rs->out_slice ? 2 : rs->out_immed ? 1 : 0;
	u32 reason = (u32)args->reason;
	u64 burst = d ? d->se.sum_exec_runtime / (d->nvcsw | 1) : 0;
	u32 band = cake_release_band(burst);

	cake_stat_inc_cold(CAKE_SITE_RELEASE);
	/* No mask: one of three constants, and a power-of-two mask folded IMMED into the first. */
	__sync_fetch_and_add(&cake_release_census[path]
					     [band & (CAKE_RELEASE_BANDS - 1)], 1);
	__sync_fetch_and_add(&cake_release_reason[reason & (CAKE_RELEASE_REASONS - 1)], 1);
	rs->release = cake_now_rq(CAKE_SITE_KT_OCCUPANT);
}

/* PROBE: how long the higher class held this CPU, from the release stamp. */
static __noinline void cake_probe_acquire(s32 cpu)
{
	struct cake_run_slot *rs = &cake.run[(u32)cpu & (MAX_CPUS - 1)];
	u64 hold;

	if (!rs->release)
		return;
	hold = time_delta(cake_now_rq(CAKE_SITE_KT_OCCUPANT), rs->release);
	rs->release = 0;
	cake_stat_inc_cold(CAKE_SITE_ACQUIRE);
	__sync_fetch_and_add(&cake_acquire_hist[cake_release_band(hold) & (CAKE_RELEASE_BANDS - 1)], 1);
}

/* A higher class took this CPU: re-enqueue local tasks, which the steal queues cannot reach. */
void BPF_STRUCT_OPS(cake_cpu_release, s32 cpu, struct scx_cpu_release_args *args)
{
	u32 owner = (u32)cpu & (MAX_CPUS - 1);
	struct task_struct *head;
	u64 free, eligible, unelig, ro;
	u32 llc;
	s32 c;

	if (unlikely(cake_tog_probe))
		cake_probe_release(cpu, args);
	scx_bpf_reenqueue_local();
	barrier_var(owner);
	if (!cake_qmark_test(owner))
		return;
	head = cake_dsq_peek(owner);
	if (!head)
		return;
	if (head->nr_cpus_allowed > 1)
		cake_smark_set(owner);
	if (!cake_one_word) {
		if (head->nr_cpus_allowed <= 1 && cake_nrq(owner) > 1)
			cake_smark_set(owner);
		return;
	}
	llc = cake_llc_of((s32)owner);
	free = cake_idle_word_llc(llc) & cpu_llc_word[owner & (MAX_CPUS - 1)] &
	       ~(1ULL << (owner & 63));
	if (!free) {
		if (head->nr_cpus_allowed <= 1 && cake_nrq(owner) > 1)
			cake_smark_set(owner);
		return;
	}
	eligible = free & head->cpus_ptr->bits[0];
	unelig = free & ~eligible;
	ro = ((u64)cake_rot_info(llc, owner) << 32) | owner;
	barrier_var(unelig);
	barrier_var(ro);
	c = eligible ? cake_claim_free(eligible, (u32)(ro >> 32)) : -1;
	/* A thief can pass an ineligible head and serve the next movable task. */
	if (c < 0 && unelig && cake_nrq((u32)ro) > 1) {
		cake_smark_set((u32)ro);
		c = cake_claim_free(unelig, (u32)(ro >> 32));
	}
	if (c >= 0) {
		cake_stat_inc(CAKE_SITE_RELEASE_SERVE);
		cake_kick(c, CAKE_KICK_IDLE);
	}
}

/* The higher class is done. Registered only under --toggle probe=1: hold census. */
void BPF_STRUCT_OPS(cake_cpu_acquire, s32 cpu, struct scx_cpu_acquire_args *args)
{
	if (unlikely(cake_tog_probe))
		cake_probe_acquire(cpu);
}

/* A task returning far ahead must not drag peers' wake floor: lockless sweep over cake.run[]. */
static __noinline u64 cake_frontier_candidate(u64 vtime, u64 f, u32 cpu)
{
	u64 near = f + SLICE_NS;
	u64 cs;
	u32 span;
	int c;

	if (!time_before(near, vtime))
		return vtime;
	span = nr_cpu_span;
	if (span > MAX_CPUS)
		span = MAX_CPUS;
	/* Pack span and cpu into one u64; reload own stamp on match so only 3 regs cross iter. */
	cs = ((u64)span << 32) | cpu;
	barrier_var(cs);
	/* Numeric iteration keeps verifier work bounded on wide CPU spans. */
	bpf_for(c, 0, MAX_CPUS) {
		struct cake_run_slot *rs;
		u64 pid, cv, stamp, ran, live, now;
		u32 cidx;

		barrier_var(cs);
		if ((u32)c >= (u32)(cs >> 32))
			break;
		if ((u32)c == (u32)cs)
			continue;
		rs = &cake.run[(u32)c & (MAX_CPUS - 1)];
		pid = READ_ONCE(rs->pid);
		if (!pid)
			continue;
		barrier();
		cv = rs->vtime;
		stamp = rs->stamp;
		cidx = rs->cidx;
		barrier();
		if (!cv || READ_ONCE(rs->pid) != pid)
			continue;
		/* Running's own clock, from the slot it just stamped (hot local L1D). */
		now = cake.run[(u32)cs & (MAX_CPUS - 1)].stamp;
		ran = cake_scale_cap(cake_delta_clamp(now - stamp), (u32)c);
		live = cake_scale_vtime_add(cv, ran, cidx);
		if (time_before(live, vtime)) {
			vtime = live;
			if (!time_before(near, vtime))
				break;
		}
	}
	return vtime;
}

/* CAS F from @f to @v, stamped @now, returning F after: F bounds every key, a lower one loses. */
static __always_inline u64 cake_frontier_store(u64 f, u64 v, u64 now)
{
	u64 seen = __sync_val_compare_and_swap(&cake.frontier.word, f, v);

	if (seen != f)
		return seen;
	cake.frontier.stamp = now;
	cake_stat_inc(CAKE_SITE_FRONTIER_ST);
	return v;
}

/* Step F toward @vtime by [dt >> RATE_FLOOR_SHIFT, dt], dt the wall time since its last store. */
static __noinline u64 cake_frontier_step(u64 vtime, u64 f, u32 cpu, u64 now)
{
	s64 dt = time_delta(now, cake.frontier.stamp), up = 0, step;

	if (dt < FRONTIER_GRAIN_NS)	/* step <= dt: no store is possible */
		return f;
	if (!time_before(vtime, f + FRONTIER_GRAIN_NS))
		up = (s64)(cake_frontier_candidate(vtime, f, cpu) - f);
	step = up < dt ? up : dt;
	step = step > (dt >> RATE_FLOOR_SHIFT) ? step : dt >> RATE_FLOOR_SHIFT;
	if (step < FRONTIER_GRAIN_NS)
		return f;
	return cake_frontier_store(f, f + step, now);
}

/* F after ops.running: most runs are within a grain of F and owe the rate floor under a grain. */
static __always_inline u64 cake_frontier_advance(u64 vtime, u32 cpu, u64 now)
{
	u64 f = cake.frontier.word;
	s64 dt = time_delta(now, cake.frontier.stamp);

	if (dt < FRONTIER_GRAIN_NS ||
	    (time_before(vtime, f + FRONTIER_GRAIN_NS) &&
	     dt < (FRONTIER_GRAIN_NS << RATE_FLOOR_SHIFT)))
		return f;
	return cake_frontier_step(vtime, f, cpu, now);
}

/* @cpu's rq clock as last updated: no TSC read when scx_bpf_now() finds it invalid here. */
static __always_inline u64 cake_running_clock(u32 cpu)
{
	struct rq *rq;
	u64 clock;

	if (!bpf_core_field_exists(struct rq, scx.clock))
		return cake_now_rq(CAKE_SITE_KT_RUNNING);
	cake_stat_inc2(CAKE_SITE_KT, CAKE_SITE_KT_RUNNING);
	rq = bpf_per_cpu_ptr(&runqueues, cpu);
	clock = rq ? rq->scx.clock : 0;
	if (likely(clock))
		return clock;
	return scx_bpf_now();
}

/* Cold task-storage lookup to release a prior seat when the PID holder census hits. */
static __noinline void cake_running_seat_retire(struct task_struct *p, u32 pid, u32 cpu)
{
	struct cake_groove *gr = bpf_task_storage_get(&cake_grooves, p, 0, 0);

	cake_seat_retire(gr, pid, cpu + 1);
}

/* Out-of-line running diagnostics so cake_running stays completely spill-free. */
static __noinline void cake_running_probe_cold(struct task_struct *p, u64 now)
{
	cake_stat_inc_cold(CAKE_SITE_RUNNING);
	CAKE_TIMED_VOID_COLD(CAKE_SITE_T_CAL, (void)0);
	cake_probe_run(p);
	cake_probe_hop(p, now);
}

/* Out-of-line stopping diagnostics so probe=0 frames carry zero probe register spills. */
static __noinline void cake_stopping_probe_cold(struct task_struct *p,
						u64 used, bool runnable)
{
	struct cake_run_slot *rs = &cake.run[(u32)p->thread_info.cpu & (MAX_CPUS - 1)];

	if (runnable) {
		rs->out_sum = p->se.sum_exec_runtime;
		rs->out_nvcsw = p->nvcsw;
		rs->out_slice = p->scx.slice;
		rs->out_immed = p->scx.flags & CAKE_TASK_IMMED;
	} else {
		cake_probe_quantum(p, used, false);
	}
}

/* Cold stage seat reservation at block; fixed-home cores already shield via cake_home_cores. */
static __noinline void cake_stopping_seat_hold(struct task_struct *p, u32 cpu)
{
	struct cake_groove *gr;
	u32 pid, c;
	u64 cp;

	if (!READ_ONCE(cake_home_crowded) &&
	    (READ_ONCE(cake_home_cores) & (1ULL << (cpu & (CPU_WORD_BITS - 1)))))
		return;
	gr = cake_groove_of(p);
	if (!gr)
		return;
	pid = (u32)p->pid;
	c = cpu & (CPU_WORD_BITS - 1);
	if (cpu < CPU_WORD_BITS && gr->seat_cpu == (u16)(c + 1) &&
	    gr->seat_pid == pid) {
		u64 idx = c;
		struct cake_seat_slot *ss;

		barrier_var(idx);
		idx &= 63;
		ss = &cake_seat[idx];
		if (likely(ss->pid == pid && ss->seq == gr->seat_seq)) {
			u64 *sw = &cake_seat_words[cake_llc_of((s32)idx)].word;
			u64 bit = 1ULL << idx;

			WRITE_ONCE(ss->held, 1);
			if (!(READ_ONCE(*sw) & bit))
				__atomic_fetch_or(sw, bit, __ATOMIC_RELAXED);
			return;
		}
	}
	/* Pack pid (hi 32b) + cpu (lo 32b) so gr and cp fit in 2 regs across calls. */
	cp = ((u64)pid << 32) | cpu;
	barrier_var(cp);
	cake_seat_retire(gr, (u32)(cp >> 32), (u32)cp + 1);
	/* Once per held record: a hold kept by the retire is already counted. */
	if (!gr->seat_cpu)
		__sync_fetch_and_add(cake_seat_holder((u32)(cp >> 32)), 1);
	barrier_var(cp);
	gr->seat_seq = cake_seat_update(((u32)cp & 0xffU) | (CAKE_SEAT_HOLD << 8),
					(u32)(cp >> 32));
	barrier_var(cp);
	gr->seat_cpu = (u16)((u32)cp + 1);
	gr->seat_pid = (u32)(cp >> 32);
}

/* Transition-guarded cpuperf hint; DCE'd to 0 B when governor != schedutil or kfunc absent. */
static __noinline void cake_cpuperf_update(struct task_struct *p __arg_trusted,
					   u32 cpu, struct cake_run_slot *run)
{
	u32 target;

	if (p->static_prio < 120 || cake_stage(p) ||
	    (cake_one_word && !cake_home_crowded && cake_home_cpu(p) == (s32)cpu)) {
		target = CAKE_CPUPERF_ONE;
	} else if (p->policy == SCHED_IDLE || p->policy == SCHED_BATCH) {
		target = CAKE_CPUPERF_ONE >> 2;
	} else {
		u32 scaled = (u32)(p->scx.slice >> 10);

		target = scaled < (CAKE_CPUPERF_ONE >> 1) ? (CAKE_CPUPERF_ONE >> 1) :
			 (scaled > CAKE_CPUPERF_ONE ? CAKE_CPUPERF_ONE : scaled);
	}
	if (run->last_perf != target) {
		run->last_perf = target;
		scx_bpf_cpuperf_set((s32)cpu, target);
	}
}

/* ops.running: stamp the per-CPU run start; advance the frontier within its wall-rate band. */
void BPF_STRUCT_OPS(cake_running, struct task_struct *p)
{
	/* The task's CPU, not the smp id: a remote property change fires this op elsewhere. */
	u32 cpu = p->thread_info.cpu;
	u64 now = cake_running_clock(cpu);
	struct cake_run_slot *run;
	u32 pid;

	cake_signal_running(p, cpu);

	/* First: the grant below and every later reader want untagged slice and unbiased vtime. */
	cake_pool_seen(p);
	cake_horizon_unbias(p);
	run = &cake.run[cpu & (MAX_CPUS - 1)];
	run->stamp = now;
	run->sum = p->se.sum_exec_runtime;
	run->retake = 0;
	run->yielded = 0;
	run->grant = p->scx.slice;
	run->vtime = p->scx.dsq_vtime;
	run->cidx = cake_recip_index(p);
	pid = (u32)p->pid;
	/* Stamp, vtime and cidx before owner pid (see cake_frontier_candidate). */
	barrier();
	run->pid = (u64)pid;
	if (unlikely(cake_tog_probe))
		cake_running_probe_cold(p, now);
	/* Task storage only for a seat held elsewhere: a census miss or same-CPU seat skips it. */
	if (cake_one_word) {
		bool own_seat = cpu < CPU_WORD_BITS && cake_seat_pid(cpu) == (u64)pid;

		if (!own_seat && unlikely(*cake_seat_holder(pid)))
			cake_running_seat_retire(p, pid, cpu);
		if (cpu < CPU_WORD_BITS && unlikely(cake_seat_held(cpu)))
			cake_seat_update((cpu & 0xffU) | (CAKE_SEAT_RUN << 8), pid);
	}
	if (cake_cpuperf_active && bpf_ksym_exists(scx_bpf_cpuperf_set))
		cake_cpuperf_update(p, cpu, run);

	/* Late: nothing charges p's vtime while it runs; the stamp reload keeps now unspilled. */
	run->frontier = cake_frontier_advance(p->scx.dsq_vtime, cpu, run->stamp);
}

/* ops.stopping: charge the wall time used to the task's vtime, by the reciprocal table. */
void BPF_STRUCT_OPS(cake_stopping, struct task_struct *p, bool runnable)
{
	/* The task's CPU, never the callback's (see ops.running). */
	u32 cpu = p->thread_info.cpu;
	struct cake_run_slot *rs = &cake.run[cpu & (MAX_CPUS - 1)];
	u64 used = cake_scale_cap(p->se.sum_exec_runtime - rs->sum, cpu);
	u64 run_mask;
	u32 idx;
	u64 charged, ceil;

	barrier_var(used);
	/* Vacant until the next running stamps it; the vtime charge stays after this zero. */
	rs->pid = 0;
	barrier();
	/* PROBE: a runnable task was displaced or expired; keep what cpu_release prices it by. */
	if (unlikely(cake_tog_probe))
		cake_stopping_probe_cold(p, used, runnable);
	/* Charge residue reads as a pool tag; the kernel's later charges keep a zero slice zero. */
	run_mask = -(u64)(runnable != 0);
	barrier_var(run_mask);
	p->scx.slice = (p->scx.slice & ~(u64)CAKE_SLICE_TAG_MASK) & run_mask;

	idx = cake_recip_index(p) & RECIP_INDEX_MASK;
	charged = cake_scale_vtime_add(p->scx.dsq_vtime, used, idx);
	ceil = rs->frontier + cake_weight_tbl[idx].cap;
	/* Direct write: scx_bpf_task_set_dsq_vtime()'s authority check costs too much here. */
	p->scx.dsq_vtime = cake_vtime_ceil(charged, ceil);

	/* Cold share sample and seat hold run after all hot locals are dead (zero prologue spills). */
	if (!runnable && cake_one_word) {
		cpu = p->thread_info.cpu;
		if (cpu < CPU_WORD_BITS) {
			u64 nvcsw = p->nvcsw;

			if (unlikely(!(nvcsw & HOME_TICK_MASK)))
				cake_home_sample(p);
			if (cake_stage_from(p->se.sum_exec_runtime, nvcsw | 1))
				cake_stopping_seat_hold(p, cpu);
		}
	}
}

/* ops.update_idle: the idle word and the pool interlock; wide hosts mirror occupancy into words. */
void BPF_STRUCT_OPS(cake_update_idle, s32 cpu, bool idle)
{
	u32 c;
	u64 bit;

	if (cake_one_word) {
		bit = cake_own_bit(cpu);
		if (idle)
			cake_own_idle_set(bit, cpu);
		else
			cake_own_idle_clear(bit, cpu);
		return;
	}
	if (idle)
		cake_idle_interlock(cpu);
	c = (u32)cpu & (MAX_CPUS - 1);
	bit = 1ULL << (c & 63);
	if (idle) {
		if (!(READ_ONCE(cake_idle_words[c >> 6]) & bit))
			__atomic_fetch_or(&cake_idle_words[c >> 6], bit, __ATOMIC_RELAXED);
	} else if (READ_ONCE(cake_idle_words[c >> 6]) & bit) {
		__atomic_fetch_and(&cake_idle_words[c >> 6], ~bit, __ATOMIC_RELAXED);
	}
}

/* A temporary dequeue can replace the slice before the task next reaches Cake. */
void BPF_STRUCT_OPS(cake_quiescent, struct task_struct *p, u64 deq_flags)
{
	cake_horizon_unbias(p);
	if (!(deq_flags & SCX_DEQ_SLEEP))
		cake_pool_retire_task(p);
}

/* ops.init_task: the one place task storage is made; a failed create costs the task its home. */
s32 BPF_STRUCT_OPS(cake_init_task, struct task_struct *p, struct scx_init_task_args *args)
{
	bpf_task_storage_get(&cake_grooves, p, 0, BPF_LOCAL_STORAGE_GET_F_CREATE);
	if (unlikely(cake_tog_probe))
		bpf_task_storage_get(&cake_probe_tags, p, 0, BPF_LOCAL_STORAGE_GET_F_CREATE);
	return 0;
}

/* ops.enable: a fresh task starts at the vtime frontier, neither starved nor in credit. */
void BPF_STRUCT_OPS(cake_enable, struct task_struct *p)
{
	if (unlikely(p->scx.slice & CAKE_SLICE_TAG_MASK))
		p->scx.slice &= ~(u64)CAKE_SLICE_TAG_MASK;
	scx_bpf_task_set_dsq_vtime(p, cake.frontier.word);
}

/* ops.exit_task: a holder gives its seat back, or a recycled pid inherits it on a quiet host. */
void BPF_STRUCT_OPS(cake_exit_task, struct task_struct *p,
		    struct scx_exit_task_args *args)
{
	struct cake_groove *gr = bpf_task_storage_get(&cake_grooves, p, 0, 0);

	cake_pool_retire(p, gr);
	if (!cake_one_word)
		return;
	cake_seat_retire(gr, (u32)p->pid, 0);
	cake_home_leave(p);
}

/* ops.disable: a blocked holder leaving the class would keep its seat until that CPU runs. */
void BPF_STRUCT_OPS(cake_disable, struct task_struct *p)
{
	struct cake_groove *gr;

	gr = bpf_task_storage_get(&cake_grooves, p, 0, 0);
	cake_pool_retire(p, gr);
	if (!cake_one_word)
		return;
	cake_seat_retire(gr, (u32)p->pid, 0);
	cake_home_leave(p);
}

/* ops.init: refuse a span under nr_cpu_ids; one vtime DSQ per possible CPU, one pool per LLC. */
s32 BPF_STRUCT_OPS_SLEEPABLE(cake_init)
{
	cake_compat_on_cpu_size = cake_on_cpu_size();
	cake_compat_cpu_curr_kfunc = bpf_ksym_exists(scx_bpf_cpu_curr);
	/* Wide: the masks live as long as the machine. One-word hosts: no builtin idle, these raise an error. */
	if (!cake_one_word) {
		const struct cpumask *im = scx_bpf_get_idle_cpumask();
		const struct cpumask *sm = scx_bpf_get_idle_smtmask();

		if (im) {
			cake_mask_cpu = (struct cpumask *)im;
			scx_bpf_put_idle_cpumask(im);
		}
		if (sm) {
			cake_mask_smt = (struct cpumask *)sm;
			scx_bpf_put_idle_cpumask(sm);
		}
	}
	u32 nr = scx_bpf_nr_cpu_ids();
	s32 i, ret;

	if (nr > MAX_CPUS) {
		cake_bpf_error("nr_cpu_ids %u exceeds Cake MAX_CPUS %u", nr,
			       MAX_CPUS);
		return -EINVAL;
	}
	if (nr_cpu_span < nr) {
		cake_bpf_error("loader CPU span %u is narrower than nr_cpu_ids %u",
			       nr_cpu_span, nr);
		return -EINVAL;
	}

	/* Event-driven IRQ-sink window length in jiffies, computed once at attach. */
	if (cake_tick_ns)
		cake_irq_win_jiffies = (CAKE_IRQ_WIN_MIN_NS + cake_tick_ns - 1) / cake_tick_ns;
	cake.frontier.stamp = scx_bpf_now();	/* the rate band starts at attach */

	bpf_for(i, 0, nr) {
		ret = scx_bpf_create_dsq((u64)(u32)i, cpu_numa_node[(u32)i & (MAX_CPUS - 1)]);
		if (ret)
			return ret;
	}
	/* One wake pool per LLC; a one-LLC host uses pool 0. */
	bpf_for(i, 0, MAX_LLCS) {
		if ((u32)i >= nr_llcs)
			break;
		ret = scx_bpf_create_dsq(cake_pool_dsq((u32)i),
					 llc_numa_node[(u32)i & (MAX_LLCS - 1)]);
		if (ret)
			return ret;
	}

	/* Seed wide actual-idle occupancy only. */
	if (!cake_one_word) {
		const struct cpumask *im = scx_bpf_get_idle_cpumask();
		u32 c;

		bpf_for(c, 0, nr_cpu_span) {
			if (bpf_cpumask_test_cpu((s32)c, im))
				cake_idle_words[(c & (MAX_CPUS - 1)) >> 6] |=
					1ULL << (c & 63);
		}
		scx_bpf_put_idle_cpumask(im);
	}

	WRITE_ONCE(cake_irq_timers_ready, 1);
	{
		struct cake_irq_timer *it =
			bpf_map_lookup_elem(&cake_irq_timers, &cake_map_keys[0]);

		if (it) {
			ret = bpf_timer_init(&it->timer, &cake_irq_timers, CLOCK_MONOTONIC);
			if (!ret)
				ret = bpf_timer_set_callback(&it->timer, cake_irq_timer_cb);
			if (!ret)
				ret = bpf_timer_start(&it->timer, CAKE_IRQ_RECHECK_NS, 0);
			if (ret) {
				WRITE_ONCE(cake_irq_timers_ready, 0);
				return ret;
			}
		}
	}
	return 0;
}

/* Core event counters, copied out at exit for the loader's report. */
struct scx_event_stats cake_events;
/* Snapshot the signed pool balances before the loader releases the maps. */
u64 cake_exit_pending[MAX_LLCS];
u64 cake_exit_unserved[MAX_LLCS];

void BPF_STRUCT_OPS(cake_exit, struct scx_exit_info *ei)
{
	u32 i;

	WRITE_ONCE(cake_irq_timers_ready, 0);
	__COMPAT_scx_bpf_events(&cake_events, sizeof(cake_events));
	for (i = 0; i < MAX_LLCS; i++) {
		u64 c = READ_ONCE(cake.pool[i].counts);

		/* Sign-extend 32-bit pending so exit_report detects negative underflow. */
		cake_exit_pending[i] = (u64)((s64)c >> CAKE_POOL_PEND_SHIFT);
		cake_exit_unserved[i] = (u32)c;
	}
	UEI_RECORD(uei, ei);
}

/* Flags are resolved from live kernel BTF in main.rs so 6.12+ kernels skip unsupported bits. */
SCX_OPS_DEFINE(cake_ops,
	       .select_cpu	= (void *)cake_select_cpu,
	       .enqueue		= (void *)cake_enqueue,
	       .dispatch	= (void *)cake_dispatch,
	       .cpu_release	= (void *)cake_cpu_release,
	       .cpu_acquire	= (void *)cake_cpu_acquire,
	       .quiescent	= (void *)cake_quiescent,
	       .running		= (void *)cake_running,
	       .stopping	= (void *)cake_stopping,
	       .yield		= (void *)cake_yield,
	       .update_idle	= (void *)cake_update_idle,
	       .init_task	= (void *)cake_init_task,
	       .enable		= (void *)cake_enable,
	       .exit_task	= (void *)cake_exit_task,
	       .disable		= (void *)cake_disable,
	       .init		= (void *)cake_init,
	       .exit		= (void *)cake_exit,
	       .flags		= 0,
	       .timeout_ms	= WATCHDOG_TIMEOUT_MS,
	       .name		= "cake");
