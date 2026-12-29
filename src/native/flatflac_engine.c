/* FlatFLAC Native C11 Track A Engine (Zero Python, Zero NumPy, Zero External SDKs)
 * Directly links:
 *   - avx2_dag_kernel.c  (AVX2+FMA3 stats, quantize, T-hard LPC-CD, CSR DAG DP, Margin Pruning, zero-GIL libFLAC, CRC16 reframer)
 *   - flatflac_dag_vk.c  (Persistent DEVICE_LOCAL Vulkan 1.1 Multi-Blocksize SPIR-V via embedded dag_rd_vk_spv.h)
 *   - flatflac_dag_ocl.c (Zero-SDK OpenCL 1.2 Multi-Blocksize via embedded dag_rd_ocl_src.h)
 */
#include "flatflac_engine.h"
#include "flatflac_io.h"
#include "dag_rd_vk_spv.h"
#include "dag_rd_ocl_src.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

/* External C APIs from avx2_dag_kernel.c, flatflac_dag_vk.c, flatflac_dag_ocl.c */
extern int init_libflac_c(const char *dll_path);
extern void compute_subblock_stats_avx2(const int32_t *x, int n_total, int bits, int n_512, double *out_w512, double *out_t_sub, int64_t *out_peak_sub, int32_t *out_or_all, double *out_sig_tot);
extern void quantize_edges_batch_avx2(const int32_t *x, int n_total, int bits, const int64_t *starts, const int32_t *lens, const int32_t *ks, int n_edges, const double *w512, int32_t *out_pcm, double *out_d, double *out_e);
extern void lpc_cd_edges_batch_avx2(const int32_t *x, int n_total, int bits, const int64_t *starts, const int32_t *lens, const int32_t *ks, int n_edges, double gamma, int sweeps, const double *t_sub_lr, const double *w512, int32_t *out_pcm, double *out_d, double *out_e, int32_t *out_changed);
extern double dag_solve_bisect_c(int G, int64_t header_bytes, const int32_t *node_off, const int32_t *edge_g0, const int32_t *edge_opt_off, const int32_t *edge_opt_cnt, const int64_t *opt_r, const double *opt_d, const double *opt_e, int mode, int64_t budget_bytes, double target_val, int32_t *out_path_edge, int32_t *out_path_opt, int32_t *out_path_len, int64_t *out_tot_r, double *out_tot_d);
extern int dag_margin_prune_c(int G, const int32_t *node_off, const int32_t *edge_g0, const int32_t *edge_opt_off, const int32_t *edge_opt_cnt, const int64_t *opt_r, const double *opt_d, double lam, double eps_rel, double min_slack_bytes, uint8_t *out_keep);
extern int meter_edges_libflac_c(const int32_t *x, int n_total, int fs, int bits, int blocksize, int profile, const int64_t *starts, const int32_t *lens, const int32_t *ks, int n_edges, const double *w512, int64_t *out_vlen, double *out_d, double *out_e, int store_pkts, uint8_t *pkt_buf, int64_t pkt_cap, int64_t *pkt_off, int32_t *pkt_len);
extern int encode_pcm_libflac_c(const int32_t *pcm, int tot_s, int fs, int bits, int blocksize, int profile, const int64_t *starts, int n_edges, int64_t *out_vlen, int store_pkts, uint8_t *pkt_buf, int64_t pkt_cap, int64_t *pkt_off, int32_t *pkt_len);
extern int encode_mono_libflac_c(const int32_t *pcm, int tot_s, int fs, int bits, int blocksize, int profile, const int64_t *starts, int n_edges, int64_t *out_vlen, int store_pkts, uint8_t *pkt_buf, int64_t pkt_cap, int64_t *pkt_off, int32_t *pkt_len);
extern int reframe_variable_batch_c(const uint8_t *in_buf, const int64_t *in_off, const int32_t *in_len, const int64_t *sample_nums, int n_frames, uint8_t *out_buf, int64_t out_cap, int64_t *out_total_bytes, int32_t *out_min_len, int32_t *out_max_len);
extern int reframe_fixed_batch_c(const uint8_t *in_buf, const int64_t *in_off, const int32_t *in_len, int n_frames, uint8_t *out_buf, int64_t out_cap, int64_t *out_total_bytes, int32_t *out_min_len, int32_t *out_max_len, int32_t *out_frame_lens);

extern void *vk_dag_create(int device_idx, const uint32_t *spv, size_t spv_bytes, char *out_name, int name_cap);
extern int vk_dag_estimate_edges(void *ctx_ptr, const int32_t *pcm, int32_t n_samples, const int32_t *starts, const int32_t *lens, const int32_t *ks, const float *w512, int32_t n_512, int32_t n_tasks, int32_t bits, uint32_t *out_bytes, float *out_wd);
extern void vk_dag_destroy(void *ctx_ptr);
extern int vk_dag_list_devices(char out_names[][256], int max_devs);

extern void *ocl_dag_create(int device_idx, const char *src, size_t src_len, char *out_name, int name_cap);
extern int ocl_dag_estimate_edges(void *ctx_ptr, const int32_t *pcm, int32_t n_samples, const int32_t *starts, const int32_t *lens, const int32_t *ks, const float *w512, int32_t n_512, int32_t n_tasks, int32_t bits, uint32_t *out_bytes, float *out_wd);
extern void ocl_dag_destroy(void *ctx_ptr);
extern int ocl_dag_list_devices(char out_names[][256], int max_devs);

/* =========================================================================
 * Global Persistent GPU Context Cache (amortized across batch files!)
 * ========================================================================= */
static void *g_vk_ctx = NULL;
static int g_vk_dev_idx = -1;
static char g_vk_name[256] = {0};

static void *g_ocl_ctx = NULL;
static int g_ocl_dev_idx = -1;
static char g_ocl_name[256] = {0};

#ifdef _WIN32
static SRWLOCK g_gpu_cs = SRWLOCK_INIT;
static void gpu_lock(void) { AcquireSRWLockExclusive(&g_gpu_cs); }
static void gpu_unlock(void) { ReleaseSRWLockExclusive(&g_gpu_cs); }
#else
static pthread_mutex_t g_gpu_mtx = PTHREAD_MUTEX_INITIALIZER;
static void gpu_lock(void) { pthread_mutex_lock(&g_gpu_mtx); }
static void gpu_unlock(void) { pthread_mutex_unlock(&g_gpu_mtx); }
#endif

void ff_engine_global_init(const char *libflac_dll_path) {
    init_libflac_c(libflac_dll_path);
    ff_io_init_libflac(libflac_dll_path);
}

void ff_engine_global_shutdown(void) {
    gpu_lock();
    if (g_vk_ctx) { vk_dag_destroy(g_vk_ctx); g_vk_ctx = NULL; g_vk_dev_idx = -1; }
    if (g_ocl_ctx) { ocl_dag_destroy(g_ocl_ctx); g_ocl_ctx = NULL; g_ocl_dev_idx = -1; }
    gpu_unlock();
}

static size_t append_json_escaped(char *dst, size_t cap, size_t pos, const char *s) {
    if (pos + 2 >= cap) return pos;
    dst[pos++] = '"';
    for (; s && *s && pos + 3 < cap; s++) {
        if (*s == '"' || *s == '\\') { dst[pos++] = '\\'; dst[pos++] = *s; }
        else if ((unsigned char)*s >= 0x20) dst[pos++] = *s;
    }
    if (pos + 1 < cap) dst[pos++] = '"';
    dst[pos] = 0;
    return pos;
}

void ff_list_devices_json(char *out_buf, size_t cap) {
    char vk_names[16][256], ocl_names[16][256];
    int nvk = vk_dag_list_devices(vk_names, 16);
    int nocl = ocl_dag_list_devices(ocl_names, 16);
    size_t p = (size_t)snprintf(out_buf, cap, "{\"cpu\":\"CPU (AVX2+FMA3)\",\"vulkan\":[");
    for (int i = 0; i < nvk; i++) {
        if (i > 0 && p + 2 < cap) out_buf[p++] = ',';
        p = append_json_escaped(out_buf, cap, p, vk_names[i]);
    }
    p += (size_t)snprintf(out_buf + p, (p < cap) ? (cap - p) : 0, "],\"opencl\":[");
    for (int i = 0; i < nocl; i++) {
        if (i > 0 && p + 2 < cap) out_buf[p++] = ',';
        p = append_json_escaped(out_buf, cap, p, ocl_names[i]);
    }
    snprintf(out_buf + p, (p < cap) ? (cap - p) : 0, "]}");
}

static void *get_vk_ctx(int dev_idx, char *name_out, size_t ncap) {
    gpu_lock();
    if (!g_vk_ctx || g_vk_dev_idx != dev_idx) {
        if (g_vk_ctx) { vk_dag_destroy(g_vk_ctx); g_vk_ctx = NULL; }
        g_vk_ctx = vk_dag_create(dev_idx, g_dag_rd_vk_spv, g_dag_rd_vk_spv_bytes, g_vk_name, sizeof(g_vk_name));
        g_vk_dev_idx = g_vk_ctx ? dev_idx : -1;
    }
    void *ret = g_vk_ctx;
    if (ret && name_out) snprintf(name_out, ncap, "%s", g_vk_name);
    gpu_unlock();
    return ret;
}

static void *get_ocl_ctx(int dev_idx, char *name_out, size_t ncap) {
    gpu_lock();
    if (!g_ocl_ctx || g_ocl_dev_idx != dev_idx) {
        if (g_ocl_ctx) { ocl_dag_destroy(g_ocl_ctx); g_ocl_ctx = NULL; }
        g_ocl_ctx = ocl_dag_create(dev_idx, g_dag_rd_ocl_src, g_dag_rd_ocl_src_len, g_ocl_name, sizeof(g_ocl_name));
        g_ocl_dev_idx = g_ocl_ctx ? dev_idx : -1;
    }
    void *ret = g_ocl_ctx;
    if (ret && name_out) snprintf(name_out, ncap, "%s", g_ocl_name);
    gpu_unlock();
    return ret;
}

/* =========================================================================
 * Lightweight Native Parallel-For Work-Stealing Pool (Win32 / POSIX)
 * ========================================================================= */
typedef void (*pfor_fn_t)(int job_idx, void *ctx);
typedef struct {
    pfor_fn_t fn;
    void *ctx;
    int n_jobs;
    volatile long next_job;
} PForState;

#ifdef _WIN32
static DWORD WINAPI pfor_worker(LPVOID arg) {
    PForState *s = (PForState *)arg;
    for (;;) {
        long j = InterlockedIncrement(&s->next_job) - 1;
        if (j >= s->n_jobs) break;
        s->fn((int)j, s->ctx);
    }
    return 0;
}
#else
static void *pfor_worker(void *arg) {
    PForState *s = (PForState *)arg;
    for (;;) {
        long j = __atomic_fetch_add(&s->next_job, 1, __ATOMIC_RELAXED);
        if (j >= s->n_jobs) break;
        s->fn((int)j, s->ctx);
    }
    return NULL;
}
#endif

static void parallel_for(int n_jobs, int workers, pfor_fn_t fn, void *ctx) {
    if (n_jobs <= 0) return;
    if (workers <= 1 || n_jobs == 1) {
        for (int i = 0; i < n_jobs; i++) fn(i, ctx);
        return;
    }
    int nt = (workers < n_jobs) ? workers : n_jobs;
    if (nt > 32) nt = 32;
    PForState st = { fn, ctx, n_jobs, 0 };
#ifdef _WIN32
    HANDLE ths[32];
    for (int i = 0; i < nt - 1; i++) ths[i] = CreateThread(NULL, 0, pfor_worker, &st, 0, NULL);
    pfor_worker(&st);
    WaitForMultipleObjects((DWORD)(nt - 1), ths, TRUE, INFINITE);
    for (int i = 0; i < nt - 1; i++) CloseHandle(ths[i]);
#else
    pthread_t ths[32];
    for (int i = 0; i < nt - 1; i++) pthread_create(&ths[i], NULL, pfor_worker, &st);
    pfor_worker(&st);
    for (int i = 0; i < nt - 1; i++) pthread_join(ths[i], NULL);
#endif
}

/* =========================================================================
 * Ultra-Fast Flat Open-Addressed Hash Edge Store (replaces Python dicts!)
 * ========================================================================= */
typedef struct {
    int32_t g0, g1, k;
    int64_t r;
    double d, e;
    uint8_t *pkt;
    int32_t pkt_len;
    int32_t ns;
    uint8_t prof1_done;
    uint8_t jnt_done;
} EdgeOpt;

typedef struct {
    EdgeOpt *items;
    int count;
    int cap;
    int32_t *ht;   /* slot -> index in items[], or -1 */
    int ht_mask;
    int split_parity;
} EdgeStore;

static inline uint64_t edge_key(int32_t g0, int32_t g1, int32_t k) {
    return ((uint64_t)(uint32_t)g0 << 32) | ((uint64_t)(uint32_t)g1 << 8) | (uint64_t)(uint32_t)k;
}
static inline uint32_t hash64(uint64_t x) {
    x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33; x *= 0xc4ceb9fe1a85ec53ULL; x ^= x >> 33;
    return (uint32_t)x;
}

static void es_init(EdgeStore *s, int init_cap) {
    s->split_parity = 0;
    int p2 = 1024;
    while (p2 < init_cap * 2) p2 <<= 1;
    s->items = (EdgeOpt *)malloc((size_t)init_cap * sizeof(EdgeOpt));
    s->count = 0; s->cap = init_cap;
    s->ht = (int32_t *)malloc((size_t)p2 * sizeof(int32_t));
    memset(s->ht, -1, (size_t)p2 * sizeof(int32_t));
    s->ht_mask = p2 - 1;
}

static void es_free(EdgeStore *s) {
    for (int i = 0; i < s->count; i++) free(s->items[i].pkt);
    free(s->items); free(s->ht);
    memset(s, 0, sizeof(*s));
}

static void es_rehash(EdgeStore *s, int new_ht_sz) {
    free(s->ht);
    s->ht = (int32_t *)malloc((size_t)new_ht_sz * sizeof(int32_t));
    memset(s->ht, -1, (size_t)new_ht_sz * sizeof(int32_t));
    s->ht_mask = new_ht_sz - 1;
    for (int i = 0; i < s->count; i++) {
        uint32_t h = hash64(edge_key(s->items[i].g0, s->items[i].g1, s->items[i].k)) & (uint32_t)s->ht_mask;
        while (s->ht[h] != -1) h = (h + 1) & (uint32_t)s->ht_mask;
        s->ht[h] = i;
    }
}

static int es_find(const EdgeStore *s, int32_t g0, int32_t g1, int32_t k) {
    uint64_t key = edge_key(g0, g1, k);
    uint32_t h = hash64(key) & (uint32_t)s->ht_mask;
    while (s->ht[h] != -1) {
        int idx = s->ht[h];
        const EdgeOpt *o = &s->items[idx];
        if (o->g0 == g0 && o->g1 == g1 && o->k == k) return idx;
        h = (h + 1) & (uint32_t)s->ht_mask;
    }
    return -1;
}

static int es_upsert(EdgeStore *s, int32_t g0, int32_t g1, int32_t k, int64_t r, double d, double e, const uint8_t *pkt, int32_t pkt_len, int32_t ns) {
    int idx = es_find(s, g0, g1, k);
    if (idx >= 0) {
        EdgeOpt *o = &s->items[idx];
        if (o->pkt == NULL && pkt != NULL && pkt_len > 0) {
            /* Always materialize an actual packet over an un-materialized estimate */
            o->r = r; o->d = d; o->e = e; o->ns = ns;
            o->pkt = (uint8_t *)malloc((size_t)pkt_len);
            memcpy(o->pkt, pkt, (size_t)pkt_len);
            o->pkt_len = pkt_len;
        } else if (r < o->r && (o->pkt == NULL || (pkt != NULL && pkt_len > 0))) {
            o->r = r; o->d = d; o->e = e; o->ns = ns;
            if (pkt && pkt_len > 0) {
                free(o->pkt);
                o->pkt = (uint8_t *)malloc((size_t)pkt_len);
                memcpy(o->pkt, pkt, (size_t)pkt_len);
                o->pkt_len = pkt_len;
            }
        }
        return idx;
    }
    if (s->count >= s->cap) {
        s->cap *= 2;
        s->items = (EdgeOpt *)realloc(s->items, (size_t)s->cap * sizeof(EdgeOpt));
    }
    if ((s->count + 1) * 2 >= s->ht_mask + 1) es_rehash(s, (s->ht_mask + 1) * 2);
    idx = s->count++;
    EdgeOpt *o = &s->items[idx];
    o->g0 = g0; o->g1 = g1; o->k = k;
    o->r = r; o->d = d; o->e = e; o->ns = ns;
    o->prof1_done = 0; o->jnt_done = 0;
    if (pkt && pkt_len > 0) {
        o->pkt = (uint8_t *)malloc((size_t)pkt_len);
        memcpy(o->pkt, pkt, (size_t)pkt_len);
        o->pkt_len = pkt_len;
    } else {
        o->pkt = NULL; o->pkt_len = 0;
    }
    uint32_t h = hash64(edge_key(g0, g1, k)) & (uint32_t)s->ht_mask;
    while (s->ht[h] != -1) h = (h + 1) & (uint32_t)s->ht_mask;
    s->ht[h] = idx;
    return idx;
}

/* =========================================================================
 * Task Vector & CSR Builder (Zero-Alloc Fast Grouping)
 * ========================================================================= */
typedef struct { int32_t g0, g1, k; } Task3;
typedef struct { Task3 *data; int count, cap; } TaskVec;

static void tv_init(TaskVec *v, int cap) { v->data = (Task3 *)malloc((size_t)(cap ? cap : 64) * sizeof(Task3)); v->count = 0; v->cap = cap ? cap : 64; }
static void tv_free(TaskVec *v) { free(v->data); v->data = NULL; v->count = v->cap = 0; }
static void tv_push(TaskVec *v, int32_t g0, int32_t g1, int32_t k) {
    if (v->count >= v->cap) { v->cap *= 2; v->data = (Task3 *)realloc(v->data, (size_t)v->cap * sizeof(Task3)); }
    v->data[v->count].g0 = g0; v->data[v->count].g1 = g1; v->data[v->count].k = k;
    v->count++;
}

static int cmp_task3(const void *a, const void *b) {
    const Task3 *ta = (const Task3 *)a, *tb = (const Task3 *)b;
    int32_t la = ta->g1 - ta->g0, lb = tb->g1 - tb->g0;
    if (la != lb) return (la > lb) - (la < lb);
    int oa = (ta->k & 1), ob = (tb->k & 1);
    if (oa != ob) return oa - ob;
    if (ta->g0 != tb->g0) return (ta->g0 > tb->g0) - (ta->g0 < tb->g0);
    if (ta->g1 != tb->g1) return (ta->g1 > tb->g1) - (ta->g1 < tb->g1);
    return (ta->k > tb->k) - (ta->k < tb->k);
}

typedef struct {
    int G;
    int32_t *node_off;
    int32_t *edge_g0;
    int32_t *edge_g1;
    int32_t *edge_opt_off;
    int32_t *edge_opt_cnt;
    int64_t *opt_r;
    double *opt_d;
    double *opt_e;
    int32_t *opt_es_idx; /* maps CSR opt index -> EdgeStore items[] index */
    int n_edges;
    int n_opts;
} CsrGraph;

static void csr_free(CsrGraph *c) {
    free(c->node_off); free(c->edge_g0); free(c->edge_g1);
    free(c->edge_opt_off); free(c->edge_opt_cnt);
    free(c->opt_r); free(c->opt_d); free(c->opt_e); free(c->opt_es_idx);
    memset(c, 0, sizeof(*c));
}

typedef struct { int32_t g1, g0, idx; } SortOpt;
static int cmp_sortopt(const void *a, const void *b) {
    const SortOpt *sa = (const SortOpt *)a, *sb = (const SortOpt *)b;
    if (sa->g1 != sb->g1) return (sa->g1 > sb->g1) - (sa->g1 < sb->g1);
    if (sa->g0 != sb->g0) return (sa->g0 > sb->g0) - (sa->g0 < sb->g0);
    return (sa->idx > sb->idx) - (sa->idx < sb->idx);
}

static void build_csr_from_es(const EdgeStore *es, int G, CsrGraph *out) {
    memset(out, 0, sizeof(*out));
    out->G = G;
    int n = es->count;
    SortOpt *so = (SortOpt *)malloc((size_t)(n ? n : 1) * sizeof(SortOpt));
    for (int i = 0; i < n; i++) { so[i].g1 = es->items[i].g1; so[i].g0 = es->items[i].g0; so[i].idx = i; }
    qsort(so, (size_t)n, sizeof(SortOpt), cmp_sortopt);

    /* Count unique (g0, g1) edges */
    int ne = 0;
    for (int i = 0; i < n; i++) {
        if (i == 0 || so[i].g1 != so[i - 1].g1 || so[i].g0 != so[i - 1].g0) ne++;
    }
    out->n_edges = ne; out->n_opts = n;
    out->node_off = (int32_t *)calloc((size_t)(G + 2), sizeof(int32_t));
    out->edge_g0 = (int32_t *)malloc((size_t)(ne ? ne : 1) * sizeof(int32_t));
    out->edge_g1 = (int32_t *)malloc((size_t)(ne ? ne : 1) * sizeof(int32_t));
    out->edge_opt_off = (int32_t *)malloc((size_t)(ne ? ne : 1) * sizeof(int32_t));
    out->edge_opt_cnt = (int32_t *)malloc((size_t)(ne ? ne : 1) * sizeof(int32_t));
    out->opt_r = (int64_t *)malloc((size_t)(n ? n : 1) * sizeof(int64_t));
    out->opt_d = (double *)malloc((size_t)(n ? n : 1) * sizeof(double));
    out->opt_e = (double *)malloc((size_t)(n ? n : 1) * sizeof(double));
    out->opt_es_idx = (int32_t *)malloc((size_t)(n ? n : 1) * sizeof(int32_t));

    int cur_e = 0, cur_g1 = 1;
    int i = 0;
    while (i < n) {
        int32_t g1 = so[i].g1, g0 = so[i].g0;
        while (cur_g1 <= g1) { out->node_off[cur_g1] = cur_e; cur_g1++; }
        int oo = i;
        while (i < n && so[i].g1 == g1 && so[i].g0 == g0) {
            const EdgeOpt *eo = &es->items[so[i].idx];
            out->opt_r[i] = eo->r;
            out->opt_d[i] = eo->d;
            out->opt_e[i] = eo->e;
            out->opt_es_idx[i] = so[i].idx;
            i++;
        }
        out->edge_g0[cur_e] = g0;
        out->edge_g1[cur_e] = g1;
        out->edge_opt_off[cur_e] = oo;
        out->edge_opt_cnt[cur_e] = i - oo;
        cur_e++;
    }
    while (cur_g1 <= G + 1) { out->node_off[cur_g1] = cur_e; cur_g1++; }
    free(so);
}

/* =========================================================================
 * Multi-Threaded Zero-GIL Pure-C libFLAC Batch Metering
 * ========================================================================= */
typedef struct {
    int32_t bs;
    int32_t start_i;
    int32_t count;
    int64_t *out_vl;
    double *out_d;
    double *out_e;
    uint8_t *pbuf;
    int64_t *poff;
    int32_t *plen;
} MeterJob;

typedef struct {
    const int32_t *x;
    int32_t n, fs, bits, prof, store_pkts;
    const double *w512;
    const Task3 *tasks;
    MeterJob *jobs;
} MeterCtx;

static void meter_job_fn(int ji, void *arg) {
    MeterCtx *c = (MeterCtx *)arg;
    MeterJob *j = &c->jobs[ji];
    int ne = j->count;
    int64_t *starts = (int64_t *)malloc((size_t)ne * sizeof(int64_t));
    int32_t *lens   = (int32_t *)malloc((size_t)ne * sizeof(int32_t));
    int32_t *ks     = (int32_t *)malloc((size_t)ne * sizeof(int32_t));
    int64_t tot_s = 0;
    for (int i = 0; i < ne; i++) {
        Task3 t = c->tasks[j->start_i + i];
        int64_t st = (int64_t)t.g0 * 512;
        int32_t ns = (t.g1 - t.g0) * 512;
        if (st + ns > c->n) ns = (int32_t)(c->n - st);
        starts[i] = st; lens[i] = ns; ks[i] = t.k;
        tot_s += ns;
    }
    j->out_vl = (int64_t *)malloc((size_t)ne * sizeof(int64_t));
    j->out_d  = (double *)malloc((size_t)ne * sizeof(double));
    j->out_e  = (double *)malloc((size_t)ne * sizeof(double));
    if (c->store_pkts) {
        int64_t cap_b = tot_s * (c->bits / 4) + (int64_t)ne * 128 + 8192;
        j->pbuf = (uint8_t *)malloc((size_t)cap_b);
        j->poff = (int64_t *)malloc((size_t)ne * sizeof(int64_t));
        j->plen = (int32_t *)malloc((size_t)ne * sizeof(int32_t));
        meter_edges_libflac_c(c->x, c->n, c->fs, c->bits, j->bs, c->prof, starts, lens, ks, ne, c->w512,
                              j->out_vl, j->out_d, j->out_e, 1, j->pbuf, cap_b, j->poff, j->plen);
    } else {
        j->pbuf = NULL; j->poff = NULL; j->plen = NULL;
        meter_edges_libflac_c(c->x, c->n, c->fs, c->bits, j->bs, c->prof, starts, lens, ks, ne, c->w512,
                              j->out_vl, j->out_d, j->out_e, 0, NULL, 0, NULL, NULL);
    }
    free(starts); free(lens); free(ks);
}

static void meter_tasks_parallel(
    EdgeStore *es,
    const int32_t *x, int32_t n, int32_t fs, int32_t bits, const double *w512,
    TaskVec *raw_tasks, int prof, int force_remeter, int store_pkts, int workers
) {
    if (raw_tasks->count == 0) return;
    /* Deduplicate & filter already-metered tasks */
    qsort(raw_tasks->data, (size_t)raw_tasks->count, sizeof(Task3), cmp_task3);
    Task3 *uniq = (Task3 *)malloc((size_t)raw_tasks->count * sizeof(Task3));
    int nu = 0;
    for (int i = 0; i < raw_tasks->count; i++) {
        Task3 t = raw_tasks->data[i];
        if (i > 0 && t.g0 == raw_tasks->data[i - 1].g0 && t.g1 == raw_tasks->data[i - 1].g1 && t.k == raw_tasks->data[i - 1].k) continue;
        if (!force_remeter) {
            int idx = es_find(es, t.g0, t.g1, t.k);
            if (idx >= 0 && (!store_pkts || es->items[idx].pkt != NULL)) continue;
        }
        uniq[nu++] = t;
    }
    if (nu == 0) { free(uniq); return; }

    /* Partition into worker chunks per blocksize (isolating short tail frames!) */
    int max_jobs = nu + workers * 12;
    MeterJob *jobs = (MeterJob *)calloc((size_t)max_jobs, sizeof(MeterJob));
    int nj = 0;
    int i = 0;
    while (i < nu) {
        int32_t bs = (uniq[i].g1 - uniq[i].g0) * 512;
        int j = i;
        int odd0 = (uniq[i].k & 1);
        while (j < nu && (uniq[j].g1 - uniq[j].g0) * 512 == bs && (!es->split_parity || (uniq[j].k & 1) == odd0)) j++;
        /* Separate full-size and tail frames within [i..j) */
        int full_end = j;
        for (int k = i; k < full_end; ) {
            int32_t ns = (uniq[k].g1 - uniq[k].g0) * 512;
            if ((int64_t)uniq[k].g0 * 512 + ns > n) {
                Task3 tmp = uniq[k]; uniq[k] = uniq[--full_end]; uniq[full_end] = tmp;
            } else k++;
        }
        int n_full = full_end - i;
        if (n_full > 0) {
            int nc = n_full / 8; if (nc < 1) nc = 1; if (nc > workers) nc = workers;
            int cs = (n_full + nc - 1) / nc;
            for (int p = i; p < full_end; p += cs) {
                int c = (p + cs <= full_end) ? cs : (full_end - p);
                jobs[nj].bs = bs; jobs[nj].start_i = p; jobs[nj].count = c; nj++;
            }
        }
        for (int p = full_end; p < j; p++) {
            jobs[nj].bs = bs; jobs[nj].start_i = p; jobs[nj].count = 1; nj++;
        }
        i = j;
    }

    MeterCtx mctx = { x, n, fs, bits, prof, store_pkts, w512, uniq, jobs };
    parallel_for(nj, workers, meter_job_fn, &mctx);

    for (int ji = 0; ji < nj; ji++) {
        MeterJob *jb = &jobs[ji];
        for (int k = 0; k < jb->count; k++) {
            Task3 t = uniq[jb->start_i + k];
            int32_t ns = (t.g1 - t.g0) * 512;
            if ((int64_t)t.g0 * 512 + ns > n) ns = (int32_t)(n - (int64_t)t.g0 * 512);
            const uint8_t *pk = jb->pbuf ? (jb->pbuf + jb->poff[k]) : NULL;
            int32_t pl = jb->plen ? jb->plen[k] : 0;
            int idx = es_upsert(es, t.g0, t.g1, t.k, jb->out_vl[k], jb->out_d[k], jb->out_e[k], pk, pl, ns);
            if (prof == 1) es->items[idx].prof1_done = 1;
        }
        free(jb->out_vl); free(jb->out_d); free(jb->out_e);
        free(jb->pbuf); free(jb->poff); free(jb->plen);
    }
    free(jobs);
    free(uniq);
}

/* =========================================================================
 * Helper: Async GPU Dispatch Thread
 * ========================================================================= */
typedef struct {
    int use_vulkan;
    void *gpu_ctx;
    const int32_t *x;
    int32_t n_samples, n_512, n_tasks, bits;
    const int32_t *starts, *lens, *ks;
    const float *w512_f32;
    uint32_t *out_r;
    float *out_d;
    int rc;
    double elapsed_s;
} AsyncGpuJob;

#ifdef _WIN32
static DWORD WINAPI async_gpu_thread(LPVOID arg)
#else
static void *async_gpu_thread(void *arg)
#endif
{
    AsyncGpuJob *g = (AsyncGpuJob *)arg;
    double t0 = ff_now_sec();
    gpu_lock();
    if (g->use_vulkan) {
        g->rc = vk_dag_estimate_edges(g->gpu_ctx, g->x, g->n_samples, g->starts, g->lens, g->ks, g->w512_f32, g->n_512, g->n_tasks, g->bits, g->out_r, g->out_d);
    } else {
        g->rc = ocl_dag_estimate_edges(g->gpu_ctx, g->x, g->n_samples, g->starts, g->lens, g->ks, g->w512_f32, g->n_512, g->n_tasks, g->bits, g->out_r, g->out_d);
    }
    gpu_unlock();
    g->elapsed_s = ff_now_sec() - t0;
#ifdef _WIN32
    return 0;
#else
    return NULL;
#endif
}

/* =========================================================================
 * Stage 3: Multi-Threaded AVX2+FMA3 LPC-CD + Metering
 * ========================================================================= */
typedef struct {
    int32_t *idxs;
    int count;
    int32_t *packed_pcm;
    double *out_d, *out_e;
    int32_t *out_ch;
    int32_t *lens;
} CdChunkJob;

typedef struct {
    const int32_t *x;
    int32_t n, bits;
    const double *T_sub, *w512;
    const EdgeStore *es;
    const int32_t *path_idx;
    CdChunkJob *jobs;
} CdRunCtx;

static void cd_chunk_fn(int ji, void *arg) {
    CdRunCtx *c = (CdRunCtx *)arg;
    CdChunkJob *j = &c->jobs[ji];
    int ne = j->count;
    int64_t *starts = (int64_t *)malloc((size_t)ne * sizeof(int64_t));
    int32_t *ks     = (int32_t *)malloc((size_t)ne * sizeof(int32_t));
    j->lens = (int32_t *)malloc((size_t)ne * sizeof(int32_t));
    int64_t tot_s = 0;
    for (int i = 0; i < ne; i++) {
        const EdgeOpt *eo = &c->es->items[c->path_idx[j->idxs[i]]];
        starts[i] = (int64_t)eo->g0 * 512;
        j->lens[i] = eo->ns;
        ks[i] = eo->k;
        tot_s += eo->ns;
    }
    j->packed_pcm = (int32_t *)malloc((size_t)(tot_s * 2) * sizeof(int32_t));
    j->out_d  = (double *)malloc((size_t)ne * sizeof(double));
    j->out_e  = (double *)malloc((size_t)ne * sizeof(double));
    j->out_ch = (int32_t *)malloc((size_t)ne * sizeof(int32_t));
    lpc_cd_edges_batch_avx2(c->x, c->n, c->bits, starts, j->lens, ks, ne, 0.30, 3, c->T_sub, c->w512,
                            j->packed_pcm, j->out_d, j->out_e, j->out_ch);
    free(starts); free(ks);
}

typedef struct {
    int32_t bs, prof;
    int32_t *leaf_idxs;
    int count;
    int64_t *out_vl;
    uint8_t *pbuf;
    int64_t *poff;
    int32_t *plen;
} CdMeterJob;

typedef struct {
    int32_t fs, bits;
    const EdgeStore *es;
    const int32_t *path_idx;
    int32_t **cd_pcms;
    CdMeterJob *jobs;
} CdMeterCtx;

static void cd_meter_fn(int ji, void *arg) {
    CdMeterCtx *c = (CdMeterCtx *)arg;
    CdMeterJob *j = &c->jobs[ji];
    int ne = j->count;
    int64_t tot_s = 0;
    int64_t *starts = (int64_t *)malloc((size_t)ne * sizeof(int64_t));
    for (int i = 0; i < ne; i++) {
        const EdgeOpt *eo = &c->es->items[c->path_idx[j->leaf_idxs[i]]];
        starts[i] = (int64_t)eo->g0 * 512;
        tot_s += eo->ns;
    }
    int32_t *packed = (int32_t *)malloc((size_t)(tot_s * 2) * sizeof(int32_t));
    int64_t pos = 0;
    for (int i = 0; i < ne; i++) {
        int li = j->leaf_idxs[i];
        int32_t ns = c->es->items[c->path_idx[li]].ns;
        memcpy(packed + pos * 2, c->cd_pcms[li], (size_t)(ns * 2) * sizeof(int32_t));
        pos += ns;
    }
    j->out_vl = (int64_t *)malloc((size_t)ne * sizeof(int64_t));
    int64_t cap_b = tot_s * (c->bits / 4) + (int64_t)ne * 128 + 8192;
    j->pbuf = (uint8_t *)malloc((size_t)cap_b);
    j->poff = (int64_t *)malloc((size_t)ne * sizeof(int64_t));
    j->plen = (int32_t *)malloc((size_t)ne * sizeof(int32_t));
    encode_pcm_libflac_c(packed, (int)tot_s, c->fs, c->bits, j->bs, j->prof, starts, ne, j->out_vl,
                         1, j->pbuf, cap_b, j->poff, j->plen);
    free(packed); free(starts);
}

/* =========================================================================
 * Helper: Median & Greedy Slack Candidate Sort
 * ========================================================================= */
static int cmp_dbl_e(const void *a, const void *b) {
    double da = *(const double *)a, db = *(const double *)b;
    return (da > db) - (da < db);
}
static double median_dbl(double *arr, int n) {
    if (n <= 0) return 1.0;
    qsort(arr, (size_t)n, sizeof(double), cmp_dbl_e);
    return (n & 1) ? arr[n / 2] : 0.5 * (arr[n / 2 - 1] + arr[n / 2]);
}

typedef struct { double ratio; int idx; int opt; int64_t dr; double dm; } SlackCand;
static int cmp_slack_desc(const void *a, const void *b) {
    double da = ((const SlackCand *)a)->ratio, db = ((const SlackCand *)b)->ratio;
    return (db > da) - (db < da);
}

/* Solve CSR DAG DP and extract chosen EdgeStore indices into out_path[] */
static double solve_es_dag(
    const EdgeStore *es, int G, int64_t hdr_b, int mode, int64_t budget, double target_v,
    int32_t *out_path, int *out_plen, int64_t *out_tr, double *out_td
) {
    CsrGraph cg;
    build_csr_from_es(es, G, &cg);
    int32_t *pe = (int32_t *)malloc((size_t)G * sizeof(int32_t));
    int32_t *po = (int32_t *)malloc((size_t)G * sizeof(int32_t));
    int32_t plen = 0;
    double lam = dag_solve_bisect_c(
        G, hdr_b, cg.node_off, cg.edge_g0, cg.edge_opt_off, cg.edge_opt_cnt,
        cg.opt_r, cg.opt_d, (mode == 2 ? cg.opt_e : NULL),
        mode, budget, target_v, pe, po, &plen, out_tr, out_td
    );
    for (int i = 0; i < plen; i++) out_path[i] = cg.opt_es_idx[po[i]];
    *out_plen = plen;
    free(pe); free(po);
    csr_free(&cg);
    return lam;
}

/* =========================================================================
 * Main Pure-C Track A v2 Entrypoint
 * ========================================================================= */
static void build_base_flac_header(uint8_t h42[42], int32_t fs, int32_t ch, int32_t bits, int32_t total_samples, int32_t min_bs, int32_t max_bs, int32_t min_fsz, int32_t max_fsz, const uint8_t md5[16]) {
    memcpy(h42, "fLaC", 4);
    h42[4] = 0x80; h42[5] = 0x00; h42[6] = 0x00; h42[7] = 0x22; /* LAST STREAMINFO len=34 */
    h42[8]  = (uint8_t)((min_bs >> 8) & 0xFF);  h42[9]  = (uint8_t)(min_bs & 0xFF);
    h42[10] = (uint8_t)((max_bs >> 8) & 0xFF);  h42[11] = (uint8_t)(max_bs & 0xFF);
    h42[12] = (uint8_t)((min_fsz >> 16) & 0xFF); h42[13] = (uint8_t)((min_fsz >> 8) & 0xFF); h42[14] = (uint8_t)(min_fsz & 0xFF);
    h42[15] = (uint8_t)((max_fsz >> 16) & 0xFF); h42[16] = (uint8_t)((max_fsz >> 8) & 0xFF); h42[17] = (uint8_t)(max_fsz & 0xFF);
    uint64_t pack = ((uint64_t)(uint32_t)fs << 44) | ((uint64_t)(uint32_t)(ch - 1) << 41) |
                    ((uint64_t)(uint32_t)(bits - 1) << 36) | ((uint64_t)(uint32_t)total_samples & ((1ULL << 36) - 1));
    for (int i = 0; i < 8; i++) h42[18 + i] = (uint8_t)((pack >> (56 - i * 8)) & 0xFF);
    memcpy(h42 + 26, md5, 16);
}

static inline int edge_cap_c(int g0, int g1, const double *T_sub, const int64_t *peak_sub, int bits) {
    int64_t S = 1LL << (bits - 1);
    int max_s = bits - 6;
    double tmin = 1e30;
    for (int g = g0; g < g1; g++) {
        if (T_sub[2 * g] < tmin) tmin = T_sub[2 * g];
        if (T_sub[2 * g + 1] < tmin) tmin = T_sub[2 * g + 1];
    }
    int sc = (int)floor(log2(fmax(2.0 * tmin, 1.0)));
    if (sc < 0) sc = 0;
    if (sc > max_s) sc = max_s;
    while (sc > 0) {
        int bad = 0;
        int64_t step = 1LL << sc;
        for (int g = g0; g < g1; g++) {
            if ((double)(peak_sub[2 * g] - S + step) > T_sub[2 * g] ||
                (double)(peak_sub[2 * g + 1] - S + step) > T_sub[2 * g + 1]) { bad = 1; break; }
        }
        if (!bad) break;
        sc--;
    }
    return 2 * sc;
}

static inline int clamp_k(double c_val, int d, int cap_v, int min_lossy_k) {
    int kv = (int)llround(c_val + (double)d);
    if (kv > cap_v) kv = cap_v;
    return (kv >= min_lossy_k) ? kv : 0;
}

/* Portable exact arithmetic floor division by power-of-two step = 1 << shift. */
static inline int64_t ff_floor_div_pow2(int64_t u, int shift) {
    if (u >= 0) return u >> shift;
    const int64_t step = INT64_C(1) << shift;
    return -(((-u) + step - 1) >> shift);
}

/* Use exactly the same quantizer for rating and final PCM.
   Samples already at low/high may stay (or step inward when high is odd);
   interior samples that round onto low or high step inward by one quantum. */
static inline int32_t mono_sample(int32_t v, int shift, int32_t low, int32_t high) {
    if (!shift) return v;
    const int64_t step = INT64_C(1) << shift;
    int64_t q = ff_floor_div_pow2((int64_t)v + (step >> 1), shift) * step;
    if (q >= high && v != high) q -= step;
    if (q > high) q -= step;
    if (q <= low && v != low) q += step;
    if (q < low) q += step;
    return (int32_t)q;
}

/* Materialize independent fixed-block lossless frames for DS restoration (with optional SEEKTABLE). */
int ff_lossless_pcm_with_seek(const AudioInput *a, uint8_t **out, size_t *size, uint8_t **out_st, size_t *out_st_len) {
    *out = NULL; *size = 0;
    if (out_st) *out_st = NULL;
    if (out_st_len) *out_st_len = 0;
    const int bs = 4096, n = a->frames;
    if (n <= 0 || n > INT32_MAX / 2) return 3;
    const int nf = 1 + (n - 1) / bs;
    const int64_t cap = (int64_t)n * a->channels * (a->bits / 8 + 1) + (int64_t)nf * 128 + 65536;
    int64_t *starts = calloc((size_t)nf, sizeof(*starts)), *vl = calloc((size_t)nf, sizeof(*vl));
    int64_t *off = calloc((size_t)nf, sizeof(*off)), total = 0;
    int32_t *length = calloc((size_t)nf, sizeof(*length)), *fr = calloc((size_t)nf, sizeof(*fr));
    int32_t *fsmp = calloc((size_t)nf, sizeof(*fsmp));
    int32_t minlen = 0, maxlen = 0;
    uint8_t *packets = malloc((size_t)cap), *buf = malloc((size_t)cap + 42);
    int rc = 4;
    if (!starts || !vl || !off || !length || !fr || !fsmp || !packets || !buf) goto done;
    for (int i = 0; i < nf; ++i) {
        starts[i] = (int64_t)i * bs;
        fsmp[i] = (n - i * bs > bs) ? bs : (n - i * bs);
    }
    if ((a->channels == 1 ? encode_mono_libflac_c : encode_pcm_libflac_c)
        (a->pcm, n, a->sample_rate, a->bits, bs, 1, starts, nf, vl, 1, packets, cap, off, length)) goto done;
    if (reframe_fixed_batch_c(packets, off, length, nf, buf + 42, cap, &total, &minlen, &maxlen, fr)) goto done;
    uint8_t md5[16];
    ff_md5_pcm(a->pcm, n, a->channels, a->bits, md5);
    int32_t hdr_bs = (n < bs) ? ((n < 16) ? 16 : n) : bs;
    build_base_flac_header(buf, a->sample_rate, a->channels, a->bits, n, hdr_bs, hdr_bs, minlen, maxlen, md5);
    if (out_st && out_st_len) {
        *out_st = ff_build_seektable(fr, fsmp, nf, a->sample_rate, out_st_len);
    }
    *out = buf;
    *size = (size_t)total + 42;
    buf = NULL;
    rc = 0;
done:
    free(starts); free(vl); free(off); free(length); free(fr); free(fsmp); free(packets); free(buf);
    return rc;
}

int ff_lossless_pcm(const AudioInput *a, uint8_t **out, size_t *size) {
    return ff_lossless_pcm_with_seek(a, out, size, NULL, NULL);
}

/* Native 1-channel mono RDO encoder (preserves exact channels=1, T_ijh hard bound, zero clips, exact SNR/bitrate!) */
static int encode_mono_rdo(
    const int32_t *x,
    int32_t n,
    int32_t fs,
    int32_t bits,
    const FfEncodeOpts *opts,
    FfEncodeResult *res,
    char *err_buf,
    size_t err_cap,
    double t0
) {
    const int bs = 2048;
    const int nf = (n + bs - 1) / bs;
    const int64_t S = 1LL << (bits - 1);
    const int32_t lim_lo = -(int32_t)S, lim_hi = (int32_t)(S - 1);
    const double scale = (double)S, inv_s2 = 1.0 / (scale * scale);
    const double t_floor = (bits == 24) ? 16.0 : 1.0;
    const int max_s = bits - 6;

    /* Per-512 subblock weights & T_sub */
    int n512 = (n + 511) / 512;
    double *w512 = (double *)malloc((size_t)n512 * sizeof(double));
    double *t512 = (double *)malloc((size_t)n512 * sizeof(double));
    int64_t *pk512 = (int64_t *)malloc((size_t)n512 * sizeof(int64_t));
    double sig_tot = 0.0;
    for (int sb = 0; sb < n512; sb++) {
        int st = sb * 512, cnt = (n - st > 512) ? 512 : (n - st);
        double p = 0.0; int64_t pk = 0;
        for (int i = 0; i < cnt; i++) {
            int32_t v = x[st + i];
            int64_t av = (v < 0) ? -(int64_t)v : (int64_t)v;
            if (av > pk) pk = av;
            p += (double)v * (double)v;
        }
        sig_tot += p * inv_s2;
        double e_mean = (p * inv_s2) / 512.0;
        w512[sb] = pow((double)(float)e_mean + 1e-7, -0.8);
        double tv = 0.05 * sqrt(p / 512.0);
        t512[sb] = (tv > t_floor) ? tv : t_floor;
        pk512[sb] = pk;
    }

    int *s_cap = (int *)malloc((size_t)nf * sizeof(int));
    int max_cap_any = 0;
    for (int f = 0; f < nf; f++) {
        int st = f * bs, cnt = (n - st > bs) ? bs : (n - st);
        int sb0 = f * 4, sb1 = (sb0 + 4 < n512) ? (sb0 + 4) : n512;
        double tmin = 1e30;
        for (int sb = sb0; sb < sb1; sb++) if (t512[sb] < tmin) tmin = t512[sb];
        int sc = (int)floor(log2(fmax(2.0 * tmin, 1.0)));
        if (sc < 0) sc = 0; if (sc > max_s) sc = max_s;
        /* Exact sample-wise certification: verify EVERY sample under mono_sample
           satisfies |q - v| <= t512[sb], remains in [lim_lo, lim_hi], and never
           creates a new rail clip; decrement sc until strictly valid. */
        while (sc > 0) {
            int bad = 0;
            for (int sb = 0; sb < 4 && st + sb * 512 < n && !bad; sb++) {
                int s0 = st + sb * 512;
                int scnt = (st + cnt - s0 > 512) ? 512 : (st + cnt - s0);
                double t_lim = t512[f * 4 + sb];
                for (int i = 0; i < scnt; i++) {
                    int32_t v = x[s0 + i];
                    int32_t q = mono_sample(v, sc, lim_lo, lim_hi);
                    int64_t err = (int64_t)q - (int64_t)v;
                    if (err < 0) err = -err;
                    if (q < lim_lo || q > lim_hi ||
                        (q == lim_lo && v != lim_lo) ||
                        (q == lim_hi && v != lim_hi) ||
                        (double)err > t_lim) {
                        bad = 1;
                        break;
                    }
                }
            }
            if (!bad) break;
            sc--;
        }
        s_cap[f] = sc;
        if (sc > max_cap_any) max_cap_any = sc;
    }

    int n_shifts = max_cap_any + 1;
    int64_t *r_mat = (int64_t *)malloc((size_t)nf * (size_t)n_shifts * sizeof(int64_t));
    double  *d_mat = (double *)malloc((size_t)nf * (size_t)n_shifts * sizeof(double));
    double  *e_mat = (double *)malloc((size_t)nf * (size_t)n_shifts * sizeof(double));
    int32_t *qbuf = (int32_t *)malloc((size_t)n * sizeof(int32_t));
    int64_t *starts = (int64_t *)malloc((size_t)nf * sizeof(int64_t));
    for (int f = 0; f < nf; f++) starts[f] = (int64_t)f * bs;

    for (int s = 0; s < n_shifts; s++) {
        for (int f = 0; f < nf; f++) {
            int st = f * bs, cnt = (n - st > bs) ? bs : (n - st);
            int use_s = (s <= s_cap[f]) ? s : s_cap[f];
            double ef = 0.0, df = 0.0;
            for (int sb = 0; sb < 4 && st + sb * 512 < n; sb++) {
                int s0 = st + sb * 512, scnt = (st + cnt - s0 > 512) ? 512 : (st + cnt - s0);
                double esb = 0.0;
                for (int i = 0; i < scnt; i++) {
                    int32_t v = x[s0 + i], q = mono_sample(v, use_s, lim_lo, lim_hi);
                    qbuf[s0 + i] = q;
                    double dv = (double)(v - q);
                    esb += dv * dv * inv_s2;
                }
                ef += esb;
                df += (esb / 512.0) * w512[f * 4 + sb];
            }
            d_mat[f * n_shifts + s] = df;
            e_mat[f * n_shifts + s] = ef;

        }
        int64_t *rcol = (int64_t *)malloc((size_t)nf * sizeof(int64_t));
        encode_mono_libflac_c(qbuf, n, fs, bits, bs, 7, starts, nf, rcol, 0, NULL, 0, NULL, NULL);
        for (int f = 0; f < nf; f++) r_mat[f * n_shifts + s] = rcol[f];
        free(rcol);
    }

    /* Solve exact Lagrangian shift per frame */
    int *best_s = (int *)calloc((size_t)nf, sizeof(int));
    int solve_mode = opts->mode;
    int64_t budget = opts->budget_bytes;
    double e_ceil = (solve_mode == 2) ? (sig_tot * pow(10.0, -(opts->target_snr_db + 1e-4) / 10.0)) : 0.0;

    if (sig_tot > 0.0) {
        double lo = 0.0, hi = 1e6;
        for (int it = 0; it < 56; it++) {
            double lam = (it < 4) ? ((it == 0) ? 0.0 : pow(10.0, (double)(it - 5))) : (0.5 * (lo + hi));
            int64_t rt = 42; double et = 0.0;
            for (int f = 0; f < nf; f++) {
                int bs_f = 0; double bc = 1e30;
                for (int s = 0; s <= s_cap[f]; s++) {
                    double c = d_mat[f * n_shifts + s] + lam * (double)r_mat[f * n_shifts + s];
                    if (c < bc) { bc = c; bs_f = s; }
                }
                best_s[f] = bs_f; rt += r_mat[f * n_shifts + bs_f]; et += e_mat[f * n_shifts + bs_f];
            }
            if (it >= 4) {
                int ok = (solve_mode == 0) ? (rt <= budget) : (et <= e_ceil);
                if (solve_mode == 0) { if (ok) hi = lam; else lo = lam; }
                else { if (ok) lo = lam; else hi = lam; }
            }
        }
        double lam_use = (solve_mode == 0) ? hi : lo;
        int64_t rt = 42;
        for (int f = 0; f < nf; f++) {
            int bs_f = 0; double bc = 1e30;
            for (int s = 0; s <= s_cap[f]; s++) {
                double c = d_mat[f * n_shifts + s] + lam_use * (double)r_mat[f * n_shifts + s];
                if (c < bc) { bc = c; bs_f = s; }
            }
            best_s[f] = bs_f; rt += r_mat[f * n_shifts + bs_f];
        }
        /* Zero-rework --max-bitrate cap in SNR mode */
        if (solve_mode == 2 && opts->max_bytes > 0 && rt > opts->max_bytes) {
            res->capped_by_max_bitrate = 1;
            double lo2 = 0.0, hi2 = 1e6;
            for (int it = 0; it < 48; it++) {
                double lam = 0.5 * (lo2 + hi2);
                int64_t r2 = 42;
                for (int f = 0; f < nf; f++) {
                    int bs_f = 0; double bc = 1e30;
                    for (int s = 0; s <= s_cap[f]; s++) {
                        double c = d_mat[f * n_shifts + s] + lam * (double)r_mat[f * n_shifts + s];
                        if (c < bc) { bc = c; bs_f = s; }
                    }
                    r2 += r_mat[f * n_shifts + bs_f];
                }
                if (r2 <= opts->max_bytes) hi2 = lam; else lo2 = lam;
            }
            for (int f = 0; f < nf; f++) {
                int bs_f = 0; double bc = 1e30;
                for (int s = 0; s <= s_cap[f]; s++) {
                    double c = d_mat[f * n_shifts + s] + hi2 * (double)r_mat[f * n_shifts + s];
                    if (c < bc) { bc = c; bs_f = s; }
                }
                best_s[f] = bs_f;
            }
        }
    }

    /* Final quantized mono PCM & libFLAC -8 encode */
    int any_lossy = 0;
    for (int f = 0; f < nf; f++) {
        int st = f * bs, cnt = (n - st > bs) ? bs : (n - st);
        int s = best_s[f]; if (s > 0) any_lossy = 1;
        for (int i = 0; i < cnt; i++)
            qbuf[st + i] = mono_sample(x[st+i], s, lim_lo, lim_hi);
    }

    int64_t pkt_cap = (int64_t)n * (bits / 8 + 2) + (int64_t)nf * 64 + 65536;
    uint8_t *pkt_buf = (uint8_t *)malloc((size_t)pkt_cap);
    int64_t *pkt_off = (int64_t *)malloc((size_t)nf * sizeof(int64_t));
    int32_t *pkt_len = (int32_t *)malloc((size_t)nf * sizeof(int32_t));
    int64_t *vlen = (int64_t *)malloc((size_t)nf * sizeof(int64_t));
    int rc = encode_mono_libflac_c(qbuf, n, fs, bits, bs, 1, starts, nf, vlen, 1, pkt_buf, pkt_cap, pkt_off, pkt_len);
    if (rc != 0) {
        snprintf(err_buf, err_cap, "encode_mono_libflac_c failed (%d)", rc);
        free(pkt_buf); free(pkt_off); free(pkt_len); free(vlen);
        free(best_s); free(r_mat); free(d_mat); free(e_mat); free(qbuf); free(starts);
        free(s_cap); free(w512); free(t512); free(pk512);
        return 3;
    }

    int64_t out_cap = pkt_cap + (int64_t)nf * 8 + 128;
    uint8_t *out_frames = (uint8_t *)malloc((size_t)out_cap);
    int64_t out_tot = 0; int32_t min_l = 0, max_l = 0;
    int32_t *f_lens = (int32_t *)malloc((size_t)nf * sizeof(int32_t));
    if (opts->compat_fixed) {
        reframe_fixed_batch_c(pkt_buf, pkt_off, pkt_len, nf, out_frames, out_cap, &out_tot, &min_l, &max_l, f_lens);
    } else {
        reframe_variable_batch_c(pkt_buf, pkt_off, pkt_len, starts, nf, out_frames, out_cap, &out_tot, &min_l, &max_l);
        for (int f = 0; f < nf; f++) f_lens[f] = (int32_t)vlen[f];
    }

    uint8_t md5[16];
    ff_md5_pcm(qbuf, n, 1, bits, md5);
    int32_t min_bs = (n < bs) ? n : bs;
    if (min_bs < 16) min_bs = 16;
    int32_t max_bs = (n < bs) ? n : bs;
    if (max_bs < 16) max_bs = 16;

    res->flac_len = 42 + (size_t)out_tot;
    res->flac_buf = (uint8_t *)malloc(res->flac_len);
    build_base_flac_header(res->flac_buf, fs, 1, bits, n, min_bs, max_bs, min_l, max_l, md5);
    memcpy(res->flac_buf + 42, out_frames, (size_t)out_tot);
    res->frame_lens = f_lens;
    res->frame_samples = (int32_t *)malloc((size_t)nf * sizeof(int32_t));
    for (int f = 0; f < nf; f++) {
        int st = f * bs;
        res->frame_samples[f] = (n - st > bs) ? bs : (n - st);
    }
    res->n_frames = nf;
    res->is_lossless = !any_lossy;
    snprintf(res->backend_used, sizeof(res->backend_used), opts->compat_fixed ? "cpu-avx2 (mono,compat-2048)" : "cpu-avx2 (mono)");
    res->seconds = ff_now_sec() - t0;

    free(out_frames); free(pkt_buf); free(pkt_off); free(pkt_len); free(vlen);
    free(best_s); free(r_mat); free(d_mat); free(e_mat); free(qbuf); free(starts);
    free(s_cap); free(w512); free(t512); free(pk512);
    return 0;
}

int ff_encode_trackA(
    const int32_t *pcm_in,
    int32_t n_samples,
    int32_t fs,
    int32_t channels,
    int32_t bits,
    const FfEncodeOpts *opts,
    FfEncodeResult *res,
    char *err_buf,
    size_t err_cap
) {
    memset(res, 0, sizeof(*res));
    double t0 = ff_now_sec();
    if (channels == 1) {
        return encode_mono_rdo(pcm_in, n_samples, fs, bits, opts, res, err_buf, err_cap, t0);
    }
    int workers = (opts->workers > 0) ? opts->workers : 8;
    if (workers > 32) workers = 32;

    int32_t *mono_dup = NULL;
    const int32_t *x = pcm_in;

    int32_t n = n_samples;
    double scale = (double)(1LL << (bits - 1));
    int32_t pad = (-n) & 4095;
    int32_t n_512 = (n + pad) / 512;
    int G = (n + 511) / 512;
    int cap_max = (bits == 16) ? 20 : 36;
    const int64_t header_bytes = 42;
    const int stage1_prof = 7; /* 2-window tukey(0.5);punchout_tukey(1) */

    /* Stage 0: Single-pass AVX2 512-subblock stats (~5 ms!) */
    double *w512 = (double *)malloc((size_t)n_512 * sizeof(double));
    double *T_sub = (double *)malloc((size_t)n_512 * 2 * sizeof(double));
    int64_t *peak_sub = (int64_t *)malloc((size_t)n_512 * 2 * sizeof(int64_t));
    int32_t or_all_i = 0;
    double sig_tot = 0.0;
    compute_subblock_stats_avx2(x, n, bits, n_512, w512, T_sub, peak_sub, &or_all_i, &sig_tot);

    double *base_512 = (double *)malloc((size_t)n_512 * sizeof(double));
    double *w_pref = (double *)malloc((size_t)(G + 1) * sizeof(double));
    w_pref[0] = 0.0;
    for (int i = 0; i < n_512; i++) base_512[i] = -log2(w512[i]);
    for (int i = 0; i < G; i++) w_pref[i + 1] = w_pref[i] + w512[i];

    uint32_t or_u = (uint32_t)or_all_i;
    int w0 = 0;
    if (or_u > 0) { while ((or_u & 1u) == 0) { or_u >>= 1; w0++; } }
    int k0 = 2 * w0;
    int min_lossy_k = (k0 + 1 > 2) ? (k0 + 1) : 2;

    const int compat = opts->compat_fixed ? 1 : 0;
    const int base_L = compat ? 4 : 9; /* compat: fixed 2048 (4*512); default: Track A 4608 (9*512) */
    int n_base = (G + base_L - 1) / base_L;
    int stride_cal = (n_base <= 64) ? 1 : 4;

    EdgeStore es;
    es_init(&es, G * 12 + 1024);
    es.split_parity = opts->equal_screen;

    /* Fast 25%-sampled base-block lossless pre-check */
    TaskVec tv;
    tv_init(&tv, G * 10 + 1024);
    for (int i = 0; i < n_base; i += stride_cal) {
        int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
        tv_push(&tv, g0, g1, 0);
    }
    meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, stage1_prof, 0, 0, workers);

    int64_t samp_n_ll = 0, samp_r_ll = 0;
    for (int i = 0; i < n_base; i += stride_cal) {
        int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
        int32_t ns = (g1 - g0) * 512; if ((int64_t)g0 * 512 + ns > n) ns = (int32_t)(n - (int64_t)g0 * 512);
        samp_n_ll += ns;
        int idx = es_find(&es, g0, g1, 0);
        if (idx >= 0) samp_r_ll += es.items[idx].r;
    }
    int64_t raw_size = header_bytes + (int64_t)llround((double)samp_r_ll * ((double)n / (double)(samp_n_ll ? samp_n_ll : 1)));

    int solve_mode = opts->mode; /* 0 = budget, 2 = snr */
    int64_t budget_bytes = opts->budget_bytes;
    double e_ceil = (solve_mode == 2) ? (sig_tot * pow(10.0, -(opts->target_snr_db + 1e-4) / 10.0)) : 0.0;

    /* Lossless shortcut if budget >= estimated lossless! */
    if (solve_mode == 0 && budget_bytes >= (int64_t)(raw_size * 0.90)) {
        tv.count = 0;
        for (int i = 0; i < n_base; i++) {
            int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
            tv_push(&tv, g0, g1, 0);
        }
        meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 1, 1, 1, workers);
        int64_t exact_raw = header_bytes;
        for (int i = 0; i < n_base; i++) {
            int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
            exact_raw += es.items[es_find(&es, g0, g1, 0)].r;
        }
        if (budget_bytes >= exact_raw) {
            int nf = n_base;
            int64_t *in_off = (int64_t *)malloc((size_t)nf * sizeof(int64_t));
            int32_t *in_len = (int32_t *)malloc((size_t)nf * sizeof(int32_t));
            int64_t *s_nums = (int64_t *)malloc((size_t)nf * sizeof(int64_t));
            int32_t *f_smps = (int32_t *)malloc((size_t)nf * sizeof(int32_t));
            int32_t *f_lens_ll = (int32_t *)malloc((size_t)nf * sizeof(int32_t));
            int64_t tot_in = 0, spos = 0;
            for (int i = 0; i < nf; i++) {
                int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
                const EdgeOpt *eo = &es.items[es_find(&es, g0, g1, 0)];
                in_off[i] = tot_in; in_len[i] = eo->pkt_len; tot_in += eo->pkt_len;
                s_nums[i] = spos; f_smps[i] = eo->ns; spos += eo->ns;
            }
            uint8_t *in_blob = (uint8_t *)malloc((size_t)tot_in);
            for (int i = 0; i < nf; i++) {
                int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
                const EdgeOpt *eo = &es.items[es_find(&es, g0, g1, 0)];
                memcpy(in_blob + in_off[i], eo->pkt, (size_t)eo->pkt_len);
            }
            int64_t out_cap = tot_in + (int64_t)nf * 8 + 128;
            uint8_t *out_frames = (uint8_t *)malloc((size_t)out_cap);
            int64_t out_tot = 0; int32_t min_l = 0, max_l = 0;
            if (compat) {
                reframe_fixed_batch_c(in_blob, in_off, in_len, nf, out_frames, out_cap, &out_tot, &min_l, &max_l, f_lens_ll);
            } else {
                reframe_variable_batch_c(in_blob, in_off, in_len, s_nums, nf, out_frames, out_cap, &out_tot, &min_l, &max_l);
                for (int i = 0; i < nf; i++) f_lens_ll[i] = (int32_t)es.items[es_find(&es, i * base_L, (i * base_L + base_L < G) ? i * base_L + base_L : G, 0)].r;
            }
            uint8_t md5[16]; ff_md5_pcm(x, n, 2, bits, md5);
            res->flac_len = 42 + (size_t)out_tot;
            res->flac_buf = (uint8_t *)malloc(res->flac_len);
            int32_t min_bs = (f_smps[0] < 16) ? 16 : f_smps[0];
            int32_t max_bs = min_bs;
            build_base_flac_header(res->flac_buf, fs, 2, bits, n, min_bs, max_bs, min_l, max_l, md5);
            memcpy(res->flac_buf + 42, out_frames, (size_t)out_tot);
            res->frame_lens = f_lens_ll;
            res->frame_samples = f_smps;
            res->n_frames = nf;
            res->is_lossless = 1;
            snprintf(res->backend_used, sizeof(res->backend_used), compat ? "lossless (compat-2048)" : "lossless");
            res->seconds = ff_now_sec() - t0;
            free(in_off); free(in_len); free(s_nums); free(in_blob); free(out_frames);
            tv_free(&tv); es_free(&es); free(w512); free(T_sub); free(peak_sub); free(base_512); free(w_pref); free(mono_dup);
            return 0;
        }
    }

    /* Stage 0.5: Analytical bias + 25%-sample real bias lock-in */
    double bias = 0.0;
    if (solve_mode == 2) {
        double lo = -40.0, hi = 60.0, c_pred = 1024.0 / (12.0 * scale * scale);
        for (int it = 0; it < 32; it++) {
            double v = 0.5 * (lo + hi), pe = 0.0;
            for (int i = 0; i < n_512; i++) {
                double kf = base_512[i] + v;
                if (kf < 0.0) kf = 0.0; if (kf > cap_max) kf = cap_max;
                if (kf >= min_lossy_k) pe += pow(2.0, kf) * c_pred;
            }
            if (pe <= e_ceil) lo = v; else hi = v;
        }
        bias = lo;
    } else {
        double target_bits = (double)((raw_size > budget_bytes) ? (raw_size - budget_bytes) * 8 : 0);
        double lo = -40.0, hi = 60.0;
        for (int it = 0; it < 28; it++) {
            double v = 0.5 * (lo + hi), saved = 0.0;
            for (int i = 0; i < n_512; i++) {
                double esv = base_512[i] + v - k0;
                if (esv < 0.0) esv = 0.0; if (esv > cap_max - k0) esv = cap_max - k0;
                saved += esv;
            }
            if (saved * 512.0 < target_bits) lo = v; else hi = v;
        }
        bias = hi;
    }

    #define EDGE_CENTER(g0, g1) (-log2((w_pref[(g1)] - w_pref[(g0)]) / (double)((g1) - (g0))) + bias)

    tv.count = 0;
    for (int i = 0; i < n_base; i += stride_cal) {
        int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
        int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
        double c_val = EDGE_CENTER(g0, g1);
        tv_push(&tv, g0, g1, clamp_k(c_val, 0, cv, min_lossy_k));
        tv_push(&tv, g0, g1, clamp_k(c_val, 2, cv, min_lossy_k));
    }
    meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, stage1_prof, 0, 0, workers);
    if (solve_mode == 0 && samp_n_ll > 0) {
        double r_mid = 0.0, r_hi = 0.0;
        for (int i = 0; i < n_base; i += stride_cal) {
            int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
            int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
            double c_val = EDGE_CENTER(g0, g1);
            r_mid += (double)es.items[es_find(&es, g0, g1, clamp_k(c_val, 0, cv, min_lossy_k))].r;
            r_hi  += (double)es.items[es_find(&es, g0, g1, clamp_k(c_val, 2, cv, min_lossy_k))].r;
        }
        double sf = (double)n / (double)samp_n_ll;
        double rm_t = header_bytes + r_mid * sf, rh_t = header_bytes + r_hi * sf;
        double bph = (rm_t - rh_t) * 0.5;
        if (bph < (double)n / 16.0) bph = (double)n / 16.0;
        double db = (rm_t - (double)budget_bytes) / bph;
        if (db < -6.0) db = -6.0; if (db > 8.0) db = 8.0;
        bias += db;
    }

    /* Transient activity mask on 512-grid */
    uint8_t *dyn_mask = (uint8_t *)calloc((size_t)G, 1);
    double *flux = (double *)calloc((size_t)G, sizeof(double));
    for (int g = 1; g < G; g++) {
        double df = fabs(base_512[g] - base_512[g - 1]);
        if (df > flux[g]) flux[g] = df;
        if (df > flux[g - 1]) flux[g - 1] = df;
    }
    for (int g = 0; g < G; g++) {
        if (flux[g] >= 0.85) {
            int lo_d = (g - 4 > 0) ? (g - 4) : 0;
            int hi_d = (g + 5 < G) ? (g + 5) : G;
            for (int h = lo_d; h < hi_d; h++) dyn_mask[h] = 1;
        }
    }

    /* Select active hardware backend */
    double dur_s = (double)n / (double)fs;
    int use_gpu = 0; /* 0=cpu, 1=vulkan, 2=opencl */
    void *gpu_ctx = NULL;
    char dev_name[256] = {0};
    if (opts->backend == FF_BACKEND_VULKAN) {
        gpu_ctx = get_vk_ctx(opts->device_index, dev_name, sizeof(dev_name));
        if (gpu_ctx) use_gpu = 1;
    } else if (opts->backend == FF_BACKEND_OPENCL) {
        gpu_ctx = get_ocl_ctx(opts->device_index, dev_name, sizeof(dev_name));
        if (gpu_ctx) use_gpu = 2;
    } else if (opts->backend == FF_BACKEND_AUTO) {
        if (dur_s >= 15.0) {
            gpu_ctx = get_vk_ctx(opts->device_index, dev_name, sizeof(dev_name));
            if (gpu_ctx) use_gpu = 1;
            else {
                gpu_ctx = get_ocl_ctx(opts->device_index, dev_name, sizeof(dev_name));
                if (gpu_ctx) use_gpu = 2;
            }
        }
    }
    if (use_gpu == 1) snprintf(res->backend_used, sizeof(res->backend_used), compat ? "vulkan (%s, compat-2048)" : "vulkan (%s)", dev_name);
    else if (use_gpu == 2) snprintf(res->backend_used, sizeof(res->backend_used), compat ? "opencl (%s, compat-2048)" : "opencl (%s)", dev_name);
    else snprintf(res->backend_used, sizeof(res->backend_used), compat ? "cpu-avx2 (compat-2048)" : "cpu-avx2");

    /* =====================================================================
     * STAGE 1: Multi-Blocksize DAG (or Fixed-2048 Compat) Screening
     * ===================================================================== */
    const int radius = opts->equal_screen ? 3 : 1;
    if (use_gpu != 0) {
        TaskVec gtv; tv_init(&gtv, G * 12 + 1024);
        if (compat) {
            /* Strict fixed 2048-sample grid (L=4) with wide shift sweep for GPU screening */
            for (int i = 0; i < n_base; i++) {
                int g0 = i * 4, g1 = (g0 + 4 < G) ? (g0 + 4) : G;
                int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
                double c_val = EDGE_CENTER(g0, g1);
                tv_push(&gtv, g0, g1, cv);
                if (c_val <= min_lossy_k + 4.5) tv_push(&gtv, g0, g1, 0);
                for (int d = -2; d <= 2; d++) tv_push(&gtv, g0, g1, clamp_k(c_val, d, cv, min_lossy_k));
            }
        } else {
            /* Rich multi-phase superset task list: 4608(0,3,6), 4096(0), 3072(0,3), 2048(0,2) + dyn(512,1024,1536) */
            const int Ls[4] = {9, 8, 6, 4};
            const int nph[4] = {3, 1, 2, 2};
            const int phs[4][3] = {{0,3,6}, {0,0,0}, {0,3,0}, {0,2,0}};
            for (int li = 0; li < 4; li++) {
                int L = Ls[li];
                for (int pi = 0; pi < nph[li]; pi++) {
                    for (int g0 = phs[li][pi]; g0 < G; g0 += L) {
                        int g1 = (g0 + L < G) ? (g0 + L) : G;
                        int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
                        double c_val = EDGE_CENTER(g0, g1);
                        if (c_val <= min_lossy_k + 3.5) tv_push(&gtv, g0, g1, 0);
                        for (int d = -1; d <= 1; d++) tv_push(&gtv, g0, g1, clamp_k(c_val, d, cv, min_lossy_k));
                    }
                }
            }
            for (int g0 = 0; g0 < G; g0++) {
                if (!dyn_mask[g0]) continue;
                for (int L = 1; L <= 3; L++) {
                    int g1 = (g0 + L < G) ? (g0 + L) : G;
                    int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
                    double c_val = EDGE_CENTER(g0, g1);
                    if (c_val <= min_lossy_k + 3.5) tv_push(&gtv, g0, g1, 0);
                    for (int d = -1; d <= 1; d++) tv_push(&gtv, g0, g1, clamp_k(c_val, d, cv, min_lossy_k));
                }
            }
        }
        qsort(gtv.data, (size_t)gtv.count, sizeof(Task3), cmp_task3);
        int ng = 0;
        for (int i = 0; i < gtv.count; i++) {
            if (i == 0 || gtv.data[i].g0 != gtv.data[i-1].g0 || gtv.data[i].g1 != gtv.data[i-1].g1 || gtv.data[i].k != gtv.data[i-1].k)
                gtv.data[ng++] = gtv.data[i];
        }
        int32_t *g_st = (int32_t *)malloc((size_t)ng * sizeof(int32_t));
        int32_t *g_ln = (int32_t *)malloc((size_t)ng * sizeof(int32_t));
        int32_t *g_ks = (int32_t *)malloc((size_t)ng * sizeof(int32_t));
        float *w_f32  = (float *)malloc((size_t)n_512 * sizeof(float));
        for (int i = 0; i < n_512; i++) w_f32[i] = (float)w512[i];
        for (int i = 0; i < ng; i++) {
            int32_t st = gtv.data[i].g0 * 512;
            int32_t ns = (gtv.data[i].g1 - gtv.data[i].g0) * 512;
            if (st + ns > n) ns = n - st;
            g_st[i] = st; g_ln[i] = ns; g_ks[i] = gtv.data[i].k;
        }
        uint32_t *est_r = (uint32_t *)malloc((size_t)ng * sizeof(uint32_t));
        float *est_d    = (float *)malloc((size_t)ng * sizeof(float));

        /* Launch GPU asynchronously WHILE CPU meters calibration anchors! */
        AsyncGpuJob gj = { (use_gpu == 1), gpu_ctx, x, n, n_512, ng, bits, g_st, g_ln, g_ks, w_f32, est_r, est_d, 0, 0.0 };
#ifdef _WIN32
        HANDLE gth = CreateThread(NULL, 0, async_gpu_thread, &gj, 0, NULL);
#else
        pthread_t gth; int started = pthread_create(&gth, NULL, async_gpu_thread, &gj) == 0;
#endif
        tv.count = 0;
        for (int i = 0; i < n_base; i++) {
            int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
            int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
            double c_val = EDGE_CENTER(g0, g1);
            tv_push(&tv, g0, g1, cv);
            if (c_val <= min_lossy_k + 3.5) tv_push(&tv, g0, g1, 0);
            tv_push(&tv, g0, g1, clamp_k(c_val, 0, cv, min_lossy_k));
        }
        if (!compat) {
            int n2k = (G + 3) / 4;
            int st2k = (n2k / 32 > 1) ? (n2k / 32) : 1;
            for (int i2 = 0; i2 < n2k; i2 += st2k) {
                int g0 = i2 * 4, g1 = (g0 + 4 < G) ? (g0 + 4) : G;
                int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
                tv_push(&tv, g0, g1, clamp_k(EDGE_CENTER(g0, g1), 0, cv, min_lossy_k));
            }
        }
        meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, stage1_prof, 0, 0, workers);

#ifdef _WIN32
        if (gth) { WaitForSingleObject(gth, INFINITE); CloseHandle(gth); } else async_gpu_thread(&gj);
#else
        if (started) pthread_join(gth, NULL); else async_gpu_thread(&gj);
#endif
        res->gpu_s = gj.elapsed_s;
        if (gj.rc != 0) {
            /* Never feed uninitialized GPU estimates to the solver. */
            free(g_st); free(g_ln); free(g_ks); free(w_f32); free(est_r); free(est_d); tv_free(&gtv);
            snprintf(res->backend_used, sizeof(res->backend_used),
                     "cpu-avx2 (GPU dispatch failed %d)", gj.rc);
            goto cpu_screen;
        }

        /* Per-blocksize calibration */
        double *rl_arr = (double *)malloc((size_t)(ng + 1) * sizeof(double)); int nl = 0;
        double *rm_arr = (double *)malloc((size_t)(ng + 1) * sizeof(double)); int nm = 0;
        for (int i = 0; i < ng; i++) {
            int idx = es_find(&es, gtv.data[i].g0, gtv.data[i].g1, gtv.data[i].k);
            if (idx >= 0 && est_r[i] > 0) {
                double rat = (double)es.items[idx].r / (double)est_r[i];
                if (gtv.data[i].g1 - gtv.data[i].g0 >= 8) rl_arr[nl++] = rat;
                else rm_arr[nm++] = rat;
            }
        }
        double r_long = (nl >= 6) ? median_dbl(rl_arr, nl) : ((nm >= 4) ? median_dbl(rm_arr, nm) : 1.0);
        double r_mid  = (nm >= 4) ? median_dbl(rm_arr, nm) : r_long;
        if (r_long < 0.85) r_long = 0.85; if (r_long > 1.15) r_long = 1.15;
        if (r_mid < 0.85) r_mid = 0.85; if (r_mid > 1.15) r_mid = 1.15;
        free(rl_arr); free(rm_arr);

        EdgeStore gpu_es;
        es_init(&gpu_es, ng + es.count + 256);
        for (int i = 0; i < ng; i++) {
            Task3 t = gtv.data[i];
            int idx = es_find(&es, t.g0, t.g1, t.k);
            if (idx >= 0) {
                es_upsert(&gpu_es, t.g0, t.g1, t.k, es.items[idx].r, es.items[idx].d, 0.0, NULL, 0, es.items[idx].ns);
            } else {
                double rr = (t.g1 - t.g0 >= 8) ? r_long : r_mid;
                int64_t rv = (int64_t)llround((double)est_r[i] * rr);
                if (rv < 16) rv = 16;
                es_upsert(&gpu_es, t.g0, t.g1, t.k, rv, (double)est_d[i], 0.0, NULL, 0, g_ln[i]);
            }
        }

        /* Exact Forward-Backward Lagrangian Margin Pruning (< 2 ms!) */
        CsrGraph gcsr;
        build_csr_from_es(&gpu_es, G, &gcsr);
        int g_mode = (solve_mode == 2) ? 1 : 0;
        double g_tgt = 0.0;
        if (solve_mode == 2) {
            double c_wd = 1.0 / (12.0 * scale * scale);
            for (int g = 0; g < G; g++) {
                double kf = base_512[g] + bias;
                if (kf < 0.0) kf = 0.0; if (kf > cap_max) kf = cap_max;
                if (kf >= min_lossy_k) g_tgt += pow(2.0, kf) * c_wd * w512[g];
            }
            if (g_tgt < 1e-12) g_tgt = 1e-12;
        }
        int32_t *pe = (int32_t *)malloc((size_t)G * sizeof(int32_t));
        int32_t *po = (int32_t *)malloc((size_t)G * sizeof(int32_t));
        int32_t plen_g = 0; int64_t tr_g = 0; double td_g = 0.0;
        double lam_g = dag_solve_bisect_c(G, header_bytes, gcsr.node_off, gcsr.edge_g0, gcsr.edge_opt_off, gcsr.edge_opt_cnt,
                                          gcsr.opt_r, gcsr.opt_d, NULL, g_mode, budget_bytes, g_tgt, pe, po, &plen_g, &tr_g, &td_g);
        uint8_t *keep = (uint8_t *)calloc((size_t)gcsr.n_opts, 1);
        int kept = dag_margin_prune_c(G, gcsr.node_off, gcsr.edge_g0, gcsr.edge_opt_off, gcsr.edge_opt_cnt,
                                      gcsr.opt_r, gcsr.opt_d, lam_g, 0.022, 20.0, keep);
        if (gcsr.n_opts > 0 && kept > (int)(gcsr.n_opts * 0.42)) {
            dag_margin_prune_c(G, gcsr.node_off, gcsr.edge_g0, gcsr.edge_opt_off, gcsr.edge_opt_cnt,
                               gcsr.opt_r, gcsr.opt_d, lam_g, 0.012, 10.0, keep);
        }

        tv.count = 0;
        for (int o = 0; o < gcsr.n_opts; o++) {
            if (keep[o]) {
                const EdgeOpt *eo = &gpu_es.items[gcsr.opt_es_idx[o]];
                tv_push(&tv, eo->g0, eo->g1, eo->k);
            }
        }
        for (int i = 0; i < plen_g; i++) {
            const EdgeOpt *eo = &gpu_es.items[gcsr.opt_es_idx[po[i]]];
            int cv = edge_cap_c(eo->g0, eo->g1, T_sub, peak_sub, bits);
            int kc = (eo->k > 0) ? eo->k : (int)llround(EDGE_CENTER(eo->g0, eo->g1));
            for (int d = -radius; d <= radius; d++) tv_push(&tv, eo->g0, eo->g1, clamp_k((double)kc, d, cv, min_lossy_k));
        }
        meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, stage1_prof, 0, 0, workers);

        free(keep); free(pe); free(po); csr_free(&gcsr); es_free(&gpu_es);
        free(g_st); free(g_ln); free(g_ks); free(w_f32); free(est_r); free(est_d); tv_free(&gtv);
    } else {
cpu_screen:
        /* Pure CPU AVX2: either Fixed-2048 Compat chain OR Sparse Multi-Phase DAG */
        tv.count = 0;
        for (int i = 0; i < n_base; i++) {
            int g0 = i * base_L, g1 = (g0 + base_L < G) ? (g0 + base_L) : G;
            int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
            double c_val = EDGE_CENTER(g0, g1);
            tv_push(&tv, g0, g1, cv);
            if (c_val <= min_lossy_k + 3.5) tv_push(&tv, g0, g1, 0);
            for (int d = -radius; d <= radius; d++) tv_push(&tv, g0, g1, clamp_k(c_val, d, cv, min_lossy_k));
        }
        if (!compat) {
            const int Ls[3] = {8, 6, 4};
            const int nph[3] = {1, 2, 1};
            const int phs[3][2] = {{0,0}, {0,3}, {0,0}};
            for (int li = 0; li < 3; li++) {
                int L = Ls[li];
                for (int pi = 0; pi < nph[li]; pi++) {
                    for (int g0 = phs[li][pi]; g0 < G; g0 += L) {
                        int g1 = (g0 + L < G) ? (g0 + L) : G;
                        int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
                        double c_val = EDGE_CENTER(g0, g1);
                        if (c_val <= min_lossy_k + 3.5) tv_push(&tv, g0, g1, 0);
                        for (int d = -radius; d <= radius; d++) tv_push(&tv, g0, g1, clamp_k(c_val, d, cv, min_lossy_k));
                    }
                }
            }
            for (int g0 = 0; g0 < G; g0++) {
                if (!dyn_mask[g0]) continue;
                for (int L = 1; L <= 3; L++) {
                    int g1 = (g0 + L < G) ? (g0 + L) : G;
                    int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
                    double c_val = EDGE_CENTER(g0, g1);
                    if (c_val <= min_lossy_k + 3.5) tv_push(&tv, g0, g1, 0);
                    for (int d = -radius; d <= radius; d++) tv_push(&tv, g0, g1, clamp_k(c_val, d, cv, min_lossy_k));
                }
            }
        }
        meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, stage1_prof, 0, 0, workers);
    }

    /* Stage 1.5: Solve CSR DAG + Gap-Aware Boundary & k=0 Expansion */
    int32_t *path1 = (int32_t *)malloc((size_t)G * sizeof(int32_t));
    int plen1 = 0;
    int64_t tr1 = 0; double td1 = 0.0;
    double lam1 = solve_es_dag(&es, G, header_bytes, solve_mode, budget_bytes, e_ceil, path1, &plen1, &tr1, &td1);

    for (int rd = 0; rd < 5; rd++) {
        tv.count = 0;
        for (int i = 0; i < plen1; i++) {
            const EdgeOpt *eo = &es.items[path1[i]];
            int g0 = eo->g0, g1 = eo->g1, kv = eo->k;
            if (kv == 0) continue;
            int cv = edge_cap_c(g0, g1, T_sub, peak_sub, bits);
            if (kv <= min_lossy_k + 2 && es_find(&es, g0, g1, 0) < 0) tv_push(&tv, g0, g1, 0);
            int k_lo = 999, k_hi = -1, k_prev_hi = -1;
            for (int k2 = 1; k2 <= cv; k2++) {
                if (es_find(&es, g0, g1, k2) >= 0) {
                    if (k2 < k_lo) k_lo = k2;
                    k_prev_hi = k_hi;
                    k_hi = k2;
                }
            }
            if (kv == cv && k_prev_hi > 0 && (cv - k_prev_hi) > 1) {
                int lo_g = k_prev_hi + 1, hi_g = cv - 1;
                int st_g = (hi_g - lo_g + 1) / 4; if (st_g < 1) st_g = 1;
                for (int nk = lo_g; nk <= hi_g; nk += st_g) tv_push(&tv, g0, g1, nk);
                tv_push(&tv, g0, g1, hi_g);
            } else if (kv == k_lo && kv > min_lossy_k) {
                for (int s = 1; s <= 3; s++) { int nk = kv - s; tv_push(&tv, g0, g1, (nk >= min_lossy_k) ? nk : 0); }
            } else if (kv == k_hi && kv < cv) {
                for (int s = 1; s <= 3; s++) { int nk = kv + s; if (nk > cv) nk = cv; tv_push(&tv, g0, g1, nk); }
            } else {
                int kn = (kv - 1 >= min_lossy_k) ? (kv - 1) : 0;
                if (es_find(&es, g0, g1, kn) < 0) tv_push(&tv, g0, g1, kn);
                if (kv + 1 <= cv && es_find(&es, g0, g1, kv + 1) < 0) tv_push(&tv, g0, g1, kv + 1);
            }
        }
        if (tv.count == 0) break;
        meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, stage1_prof, 0, 0, workers);
        lam1 = solve_es_dag(&es, G, header_bytes, solve_mode, budget_bytes, e_ceil, path1, &plen1, &tr1, &td1);
    }

    /* Handle --max-bitrate cap in SNR mode cleanly with ZERO Stage 1 rework! */
    if (solve_mode == 2 && opts->max_bytes > 0 && tr1 > opts->max_bytes) {
        solve_mode = 0;
        budget_bytes = opts->max_bytes;
        res->capped_by_max_bitrate = 1;
        lam1 = solve_es_dag(&es, G, header_bytes, 0, budget_bytes, 0.0, path1, &plen1, &tr1, &td1);
    }

    /* =====================================================================
     * STAGE 2: Upgrade path1 {kk, kk-1} to full 6-window prof=1 + Iterative Joint Polish
     * ===================================================================== */
    tv.count = 0;
    for (int i = 0; i < plen1; i++) {
        const EdgeOpt *eo = &es.items[path1[i]];
        tv_push(&tv, eo->g0, eo->g1, eo->k);
        if (eo->k > 0) {
            int kf = (eo->k - 1 >= min_lossy_k) ? (eo->k - 1) : 0;
            tv_push(&tv, eo->g0, eo->g1, kf);
        }
    }
    meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 1, 1, 1, workers);
    lam1 = solve_es_dag(&es, G, header_bytes, solve_mode, budget_bytes, e_ceil, path1, &plen1, &tr1, &td1);

    for (int rd = 0; rd < 2; rd++) {
        tv.count = 0;
        for (int i = 0; i < plen1; i++) {
            const EdgeOpt *eo = &es.items[path1[i]];
            if (!eo->prof1_done) tv_push(&tv, eo->g0, eo->g1, eo->k);
            if (eo->k > 0) {
                int kn = (eo->k - 1 >= min_lossy_k) ? (eo->k - 1) : 0;
                int idn = es_find(&es, eo->g0, eo->g1, kn);
                if (idn < 0 || !es.items[idn].prof1_done) tv_push(&tv, eo->g0, eo->g1, kn);
            }
        }
        if (tv.count == 0) break;
        meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 1, 1, 1, workers);
        lam1 = solve_es_dag(&es, G, header_bytes, solve_mode, budget_bytes, e_ceil, path1, &plen1, &tr1, &td1);
    }

    int tonal_rich = 0;
    if (opts->use_joint) {
        int64_t r_before = 0;
        tv.count = 0;
        for (int i = 0; i < plen1; i++) {
            const EdgeOpt *eo = &es.items[path1[i]];
            r_before += eo->r;
            tv_push(&tv, eo->g0, eo->g1, eo->k);
        }
        meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 0, 1, 1, workers);
        int64_t r_after0 = 0;
        for (int i = 0; i < plen1; i++) r_after0 += es.items[path1[i]].r;
        int64_t saved0 = r_before - r_after0;

        if (plen1 <= 300) {
            meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 2, 1, 1, workers);
            int64_t r_after2 = 0;
            for (int i = 0; i < plen1; i++) r_after2 += es.items[path1[i]].r;
            tonal_rich = ((r_before - r_after2) >= (int64_t)(0.0025 * (double)tr1));
        } else {
            int stride = (plen1 > 500) ? 10 : 5;
            TaskVec p2v; tv_init(&p2v, plen1 / stride + 16);
            int64_t p2_base = 0;
            for (int i = 0; i < plen1; i += stride) {
                const EdgeOpt *eo = &es.items[path1[i]];
                p2_base += eo->r;
                tv_push(&p2v, eo->g0, eo->g1, eo->k);
            }
            meter_tasks_parallel(&es, x, n, fs, bits, w512, &p2v, 2, 1, 1, workers);
            int64_t p2_after = 0;
            for (int i = 0; i < plen1; i += stride) p2_after += es.items[path1[i]].r;
            tv_free(&p2v);
            tonal_rich = ((p2_base - p2_after) >= (int64_t)(0.0015 * (double)(p2_base ? p2_base : 1))) ||
                         (saved0 >= (int64_t)(0.0015 * (double)tr1));
            if (tonal_rich) meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 2, 1, 1, workers);
        }
        if (tonal_rich) {
            meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 3, 1, 1, workers);
            meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 4, 1, 1, workers);
            meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 5, 1, 1, workers);
        }
        for (int i = 0; i < plen1; i++) es.items[path1[i]].jnt_done = 1;
        lam1 = solve_es_dag(&es, G, header_bytes, solve_mode, budget_bytes, e_ceil, path1, &plen1, &tr1, &td1);

        /* Iterative Moved-Frame Polish (up to 2 micro-passes) */
        for (int mp = 0; mp < 2; mp++) {
            TaskVec mv; tv_init(&mv, plen1);
            TaskVec np1; tv_init(&np1, plen1 * 2);
            for (int i = 0; i < plen1; i++) {
                const EdgeOpt *eo = &es.items[path1[i]];
                if (!eo->jnt_done) {
                    tv_push(&mv, eo->g0, eo->g1, eo->k);
                    if (!eo->prof1_done) tv_push(&np1, eo->g0, eo->g1, eo->k);
                    if (eo->k > 0) {
                        int kn = (eo->k - 1 >= min_lossy_k) ? (eo->k - 1) : 0;
                        int idn = es_find(&es, eo->g0, eo->g1, kn);
                        if (idn < 0 || !es.items[idn].prof1_done) tv_push(&np1, eo->g0, eo->g1, kn);
                    }
                }
            }
            if (mv.count == 0) { tv_free(&mv); tv_free(&np1); break; }
            if (np1.count > 0) meter_tasks_parallel(&es, x, n, fs, bits, w512, &np1, 1, 1, 1, workers);
            meter_tasks_parallel(&es, x, n, fs, bits, w512, &mv, 0, 1, 1, workers);
            if (tonal_rich) {
                meter_tasks_parallel(&es, x, n, fs, bits, w512, &mv, 2, 1, 1, workers);
                meter_tasks_parallel(&es, x, n, fs, bits, w512, &mv, 3, 1, 1, workers);
                meter_tasks_parallel(&es, x, n, fs, bits, w512, &mv, 4, 1, 1, workers);
                meter_tasks_parallel(&es, x, n, fs, bits, w512, &mv, 5, 1, 1, workers);
            }
            for (int i = 0; i < mv.count; i++) {
                int id = es_find(&es, mv.data[i].g0, mv.data[i].g1, mv.data[i].k);
                if (id >= 0) es.items[id].jnt_done = 1;
            }
            tv_free(&mv); tv_free(&np1);
            lam1 = solve_es_dag(&es, G, header_bytes, solve_mode, budget_bytes, e_ceil, path1, &plen1, &tr1, &td1);
        }
    }

    /* Reprice paths containing screening-only packets before LPC-CD. */
    for (int mat = 0; mat < 6; mat++) {
        tv.count = 0;
        for (int i = 0; i < plen1; i++) {
            const EdgeOpt *eo = &es.items[path1[i]];
            if (eo->pkt == NULL) tv_push(&tv, eo->g0, eo->g1, eo->k);
        }
        if (tv.count == 0) break;
        meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 1, 0, 1, workers);
        lam1 = solve_es_dag(&es, G, header_bytes, solve_mode, budget_bytes, e_ceil, path1, &plen1, &tr1, &td1);
    }

    /* =====================================================================
     * STAGE 3: AVX2+FMA3 T_ijh-Hard-Bounded LPC-CD + Leaf Lagrangian RDO
     * ===================================================================== */
    if (plen1 <= 0) {
        snprintf(err_buf, err_cap, "No feasible path within the requested budget. Increase bitrate.");
        free(path1); free(dyn_mask); free(flux);
        tv_free(&tv); es_free(&es);
        free(w512); free(T_sub); free(peak_sub); free(base_512); free(w_pref); free(mono_dup);
        return 3;
    }
    double t_cd0 = ff_now_sec();
    int L_n = plen1;
    int32_t **cd_pcms = (int32_t **)calloc((size_t)L_n, sizeof(int32_t *));
    uint8_t **cd_pkts = (uint8_t **)calloc((size_t)L_n, sizeof(uint8_t *));
    int32_t *cd_plens = (int32_t *)calloc((size_t)L_n, sizeof(int32_t));
    int64_t *cd_rs    = (int64_t *)malloc((size_t)L_n * sizeof(int64_t));
    double *cd_ds     = (double *)malloc((size_t)L_n * sizeof(double));
    double *cd_es     = (double *)malloc((size_t)L_n * sizeof(double));
    for (int i = 0; i < L_n; i++) { cd_rs[i] = (int64_t)1e15; cd_ds[i] = 1e300; cd_es[i] = 1e300; }

    int32_t *final_choice = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
    memcpy(final_choice, path1, (size_t)L_n * sizeof(int32_t));
    uint8_t *use_cd_leaf = (uint8_t *)calloc((size_t)L_n, 1);

    if (opts->use_lpc_cd) {
        int32_t *lossy_idxs = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
        int nl = 0;
        for (int i = 0; i < L_n; i++) if (es.items[path1[i]].k > 0) lossy_idxs[nl++] = i;
        if (nl > 0) {
            int nc = (nl < workers) ? nl : workers;
            int cs = (nl + nc - 1) / nc;
            CdChunkJob *cjobs = (CdChunkJob *)calloc((size_t)nc, sizeof(CdChunkJob));
            int nj = 0;
            for (int p = 0; p < nl; p += cs) {
                cjobs[nj].idxs = lossy_idxs + p;
                cjobs[nj].count = (p + cs <= nl) ? cs : (nl - p);
                nj++;
            }
            CdRunCtx cctx = { x, n, bits, T_sub, w512, &es, path1, cjobs };
            parallel_for(nj, workers, cd_chunk_fn, &cctx);

            int n_changed = 0;
            for (int ji = 0; ji < nj; ji++) {
                int64_t pos = 0;
                for (int k = 0; k < cjobs[ji].count; k++) {
                    int li = cjobs[ji].idxs[k];
                    int32_t ns = cjobs[ji].lens[k];
                    if (cjobs[ji].out_ch[k]) {
                        cd_pcms[li] = (int32_t *)malloc((size_t)(ns * 2) * sizeof(int32_t));
                        memcpy(cd_pcms[li], cjobs[ji].packed_pcm + pos * 2, (size_t)(ns * 2) * sizeof(int32_t));
                        cd_ds[li] = cjobs[ji].out_d[k];
                        cd_es[li] = cjobs[ji].out_e[k];
                        n_changed++;
                    }
                    pos += ns;
                }
                free(cjobs[ji].packed_pcm); free(cjobs[ji].out_d); free(cjobs[ji].out_e);
                free(cjobs[ji].out_ch); free(cjobs[ji].lens);
            }
            free(cjobs);

            if (n_changed > 0) {
                /* Meter CD blocks grouped by blocksize & profile */
                int cd_profs[2] = {1, 2};
                int n_cp = (opts->use_joint && tonal_rich) ? 2 : 1;
                const int all_bs[8] = {512, 1024, 1536, 2048, 3072, 4096, 4608, 256};
                CdMeterJob *mjobs = (CdMeterJob *)calloc((size_t)(n_changed * n_cp + 64), sizeof(CdMeterJob));
                int nmj = 0;
                for (int bi = 0; bi < 8; bi++) {
                    int bs = all_bs[bi];
                    int32_t *full_l = (int32_t *)malloc((size_t)n_changed * sizeof(int32_t));
                    int32_t *tail_l = (int32_t *)malloc((size_t)n_changed * sizeof(int32_t));
                    int nf_l = 0, nt_l = 0;
                    for (int li = 0; li < L_n; li++) {
                        if (!cd_pcms[li]) continue;
                        const EdgeOpt *eo = &es.items[path1[li]];
                        if ((eo->g1 - eo->g0) * 512 == bs) {
                            if (eo->ns == bs) full_l[nf_l++] = li;
                            else tail_l[nt_l++] = li;
                        }
                    }
                    for (int pi = 0; pi < n_cp; pi++) {
                        if (nf_l > 0) {
                            int nch = nf_l / 8; if (nch < 1) nch = 1; if (nch > workers) nch = workers;
                            int csz = (nf_l + nch - 1) / nch;
                            for (int p = 0; p < nf_l; p += csz) {
                                int cnt = (p + csz <= nf_l) ? csz : (nf_l - p);
                                mjobs[nmj].bs = bs; mjobs[nmj].prof = cd_profs[pi];
                                mjobs[nmj].leaf_idxs = (int32_t *)malloc((size_t)cnt * sizeof(int32_t));
                                memcpy(mjobs[nmj].leaf_idxs, full_l + p, (size_t)cnt * sizeof(int32_t));
                                mjobs[nmj].count = cnt; nmj++;
                            }
                        }
                        for (int p = 0; p < nt_l; p++) {
                            mjobs[nmj].bs = bs; mjobs[nmj].prof = cd_profs[pi];
                            mjobs[nmj].leaf_idxs = (int32_t *)malloc(sizeof(int32_t));
                            mjobs[nmj].leaf_idxs[0] = tail_l[p]; mjobs[nmj].count = 1; nmj++;
                        }
                    }
                    free(full_l); free(tail_l);
                }
                CdMeterCtx mctx = { fs, bits, &es, path1, cd_pcms, mjobs };
                parallel_for(nmj, workers, cd_meter_fn, &mctx);
                for (int ji = 0; ji < nmj; ji++) {
                    for (int k = 0; k < mjobs[ji].count; k++) {
                        int li = mjobs[ji].leaf_idxs[k];
                        if (mjobs[ji].out_vl[k] < cd_rs[li]) {
                            cd_rs[li] = mjobs[ji].out_vl[k];
                            free(cd_pkts[li]);
                            cd_plens[li] = mjobs[ji].plen[k];
                            cd_pkts[li] = (uint8_t *)malloc((size_t)cd_plens[li]);
                            memcpy(cd_pkts[li], mjobs[ji].pbuf + mjobs[ji].poff[k], (size_t)cd_plens[li]);
                        }
                    }
                    free(mjobs[ji].leaf_idxs); free(mjobs[ji].out_vl);
                    free(mjobs[ji].pbuf); free(mjobs[ji].poff); free(mjobs[ji].plen);
                }
                free(mjobs);

                /* Leaf-level Lagrangian RDO across all cached k options for each leaf + CD option! */
                int32_t *leaf_off = (int32_t *)malloc((size_t)(L_n + 1) * sizeof(int32_t));
                int max_opts_tot = L_n * 42;
                int64_t *lr = (int64_t *)malloc((size_t)max_opts_tot * sizeof(int64_t));
                double *ld  = (double *)malloc((size_t)max_opts_tot * sizeof(double));
                double *le  = (double *)malloc((size_t)max_opts_tot * sizeof(double));
                int32_t *lmap = (int32_t *)malloc((size_t)max_opts_tot * sizeof(int32_t)); /* >=0 es idx, -1 CD */
                int lo_pos = 0;
                for (int li = 0; li < L_n; li++) {
                    leaf_off[li] = lo_pos;
                    const EdgeOpt *cur = &es.items[path1[li]];
                    int cv = edge_cap_c(cur->g0, cur->g1, T_sub, peak_sub, bits);
                    for (int k2 = 0; k2 <= cv; k2++) {
                        int id = es_find(&es, cur->g0, cur->g1, k2);
                        if (id >= 0) {
                            lr[lo_pos] = es.items[id].r; ld[lo_pos] = es.items[id].d; le[lo_pos] = es.items[id].e;
                            lmap[lo_pos] = id; lo_pos++;
                        }
                    }
                    if (cd_pkts[li] != NULL) {
                        lr[lo_pos] = cd_rs[li]; ld[lo_pos] = cd_ds[li]; le[lo_pos] = cd_es[li];
                        lmap[lo_pos] = -1; lo_pos++;
                    }
                }
                leaf_off[L_n] = lo_pos;

                int32_t *ch = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
                int32_t *best_ch = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
                int64_t best_r = (int64_t)1e15; double best_d = 1e300; int have_b = 0;

                #define EVAL_LEAF_LAM(LVAL, TR_O, TD_O, TE_O) do { \
                    int64_t _tr = header_bytes; double _td = 0.0, _te = 0.0; \
                    for (int _li = 0; _li < L_n; _li++) { \
                        int _bo = leaf_off[_li]; double _bc = ld[_bo] + (LVAL) * (double)lr[_bo]; \
                        for (int _o = _bo + 1; _o < leaf_off[_li + 1]; _o++) { \
                            double _c = ld[_o] + (LVAL) * (double)lr[_o]; \
                            if (_c < _bc) { _bc = _c; _bo = _o; } \
                        } \
                        ch[_li] = _bo; _tr += lr[_bo]; _td += ld[_bo]; _te += le[_bo]; \
                    } \
                    (TR_O) = _tr; (TD_O) = _td; (TE_O) = _te; \
                } while (0)

                if (solve_mode == 0) {
                    double lo_l = 0.0, hi_l = (lam1 * 4.0 > 1e-12) ? lam1 * 4.0 : 1e-12;
                    while (hi_l <= 1e14) {
                        int64_t tr; double td, te; EVAL_LEAF_LAM(hi_l, tr, td, te);
                        if (tr <= budget_bytes) { have_b = 1; best_r = tr; best_d = td; memcpy(best_ch, ch, (size_t)L_n * sizeof(int32_t)); break; }
                        hi_l *= 2.0;
                    }
                    for (int it = 0; it < 44; it++) {
                        double mid = 0.5 * (lo_l + hi_l);
                        int64_t tr; double td, te; EVAL_LEAF_LAM(mid, tr, td, te);
                        if (tr <= budget_bytes) {
                            hi_l = mid;
                            if (!have_b || td < best_d || (td == best_d && tr < best_r)) {
                                have_b = 1; best_r = tr; best_d = td; memcpy(best_ch, ch, (size_t)L_n * sizeof(int32_t));
                            }
                        } else lo_l = mid;
                    }
                    if (have_b) {
                        /* Greedy slack spend */
                        int64_t slack = budget_bytes - best_r;
                        if (slack > 0) {
                            SlackCand *sc = (SlackCand *)malloc((size_t)lo_pos * sizeof(SlackCand));
                            int nsc = 0;
                            for (int li = 0; li < L_n; li++) {
                                int c0 = best_ch[li];
                                for (int o = leaf_off[li]; o < leaf_off[li + 1]; o++) {
                                    int64_t dr = lr[o] - lr[c0]; double dd = ld[c0] - ld[o];
                                    if (dr > 0 && dr <= slack && dd > 0.0) {
                                        sc[nsc].ratio = dd / (double)dr; sc[nsc].idx = li; sc[nsc].opt = o; sc[nsc].dr = dr; sc[nsc].dm = 0.0; nsc++;
                                    }
                                }
                            }
                            qsort(sc, (size_t)nsc, sizeof(SlackCand), cmp_slack_desc);
                            uint8_t *used = (uint8_t *)calloc((size_t)L_n, 1);
                            for (int i = 0; i < nsc; i++) {
                                if (!used[sc[i].idx] && sc[i].dr <= slack) {
                                    best_ch[sc[i].idx] = sc[i].opt; slack -= sc[i].dr; used[sc[i].idx] = 1;
                                }
                            }
                            free(used); free(sc);
                        }
                        double fd = 0.0; for (int li = 0; li < L_n; li++) fd += ld[best_ch[li]];
                        if (fd <= td1 * (1.0 + 1e-12)) {
                            for (int li = 0; li < L_n; li++) {
                                if (lmap[best_ch[li]] == -1) { use_cd_leaf[li] = 1; res->cd_used++; }
                                else final_choice[li] = lmap[best_ch[li]];
                            }
                        }
                    }
                } else {
                    /* SNR mode (minimize R subject to E <= e_ceil) */
                    double lo_l = 0.0, hi_l = (lam1 * 0.25 > 1e-12) ? lam1 * 0.25 : 1e-12;
                    int64_t tr0; double td0, te0; EVAL_LEAF_LAM(0.0, tr0, td0, te0);
                    have_b = 1; best_r = tr0; best_d = td0; memcpy(best_ch, ch, (size_t)L_n * sizeof(int32_t));
                    while (hi_l <= 1e14) {
                        int64_t tr; double td, te; EVAL_LEAF_LAM(hi_l, tr, td, te);
                        if (te <= e_ceil) {
                            if (tr < best_r || (tr == best_r && td < best_d)) { best_r = tr; best_d = td; memcpy(best_ch, ch, (size_t)L_n * sizeof(int32_t)); }
                            lo_l = hi_l; hi_l *= 2.0;
                        } else break;
                    }
                    for (int it = 0; it < 48; it++) {
                        double mid = 0.5 * (lo_l + hi_l);
                        int64_t tr; double td, te; EVAL_LEAF_LAM(mid, tr, td, te);
                        if (te <= e_ceil) {
                            lo_l = mid;
                            if (tr < best_r || (tr == best_r && td < best_d)) { best_r = tr; best_d = td; memcpy(best_ch, ch, (size_t)L_n * sizeof(int32_t)); }
                        } else hi_l = mid;
                    }
                    double cur_e = 0.0; for (int li = 0; li < L_n; li++) cur_e += le[best_ch[li]];
                    double e_slack = e_ceil - cur_e;
                    if (e_slack > 0.0) {
                        SlackCand *sc = (SlackCand *)malloc((size_t)lo_pos * sizeof(SlackCand));
                        int nsc = 0;
                        for (int li = 0; li < L_n; li++) {
                            int c0 = best_ch[li];
                            for (int o = leaf_off[li]; o < leaf_off[li + 1]; o++) {
                                int64_t dr = lr[c0] - lr[o]; double dd = ld[o] - ld[c0]; double de = le[o] - le[c0];
                                if (dr > 0 && de <= e_slack) {
                                    sc[nsc].ratio = (double)dr / fmax(dd, 1e-30); sc[nsc].idx = li; sc[nsc].opt = o; sc[nsc].dr = dr; sc[nsc].dm = de; nsc++;
                                }
                            }
                        }
                        qsort(sc, (size_t)nsc, sizeof(SlackCand), cmp_slack_desc);
                        uint8_t *used = (uint8_t *)calloc((size_t)L_n, 1);
                        for (int i = 0; i < nsc; i++) {
                            if (!used[sc[i].idx] && sc[i].dm <= e_slack) {
                                best_ch[sc[i].idx] = sc[i].opt; e_slack -= sc[i].dm; used[sc[i].idx] = 1;
                            }
                        }
                        free(used); free(sc);
                    }
                    int64_t fr = header_bytes; double fe = 0.0;
                    for (int li = 0; li < L_n; li++) { fr += lr[best_ch[li]]; fe += le[best_ch[li]]; }
                    if (fe <= e_ceil && fr <= tr1) {
                        for (int li = 0; li < L_n; li++) {
                            if (lmap[best_ch[li]] == -1) { use_cd_leaf[li] = 1; res->cd_used++; }
                            else final_choice[li] = lmap[best_ch[li]];
                        }
                    }
                }
                free(ch); free(best_ch); free(leaf_off); free(lr); free(ld); free(le); free(lmap);
            }
        }
        free(lossy_idxs);
    }
    res->cd_s = ff_now_sec() - t_cd0;

    if (solve_mode == 2 && opts->max_bytes > 0) {
        budget_bytes = opts->max_bytes;
        solve_mode = 0; /* Enforce the cap even if the initial SNR path fit. */
    }
    /* Repair the true byte cost, using only already encoded alternatives. */
    for (int mat_l = 0; mat_l < 4; mat_l++) {
        tv.count = 0;
        for (int li = 0; li < L_n; li++) {
            if (!use_cd_leaf[li] && es.items[final_choice[li]].pkt == NULL) {
                const EdgeOpt *eo = &es.items[final_choice[li]];
                tv_push(&tv, eo->g0, eo->g1, eo->k);
            }
        }
        if (tv.count > 0) {
            meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, 1, 0, 1, workers);
            tv.count = 0;
            for (int li = 0; li < L_n; li++) {
                if (!use_cd_leaf[li] && es.items[final_choice[li]].pkt == NULL) {
                    const EdgeOpt *eo = &es.items[final_choice[li]];
                    tv_push(&tv, eo->g0, eo->g1, eo->k);
                }
            }
            if (tv.count > 0) meter_tasks_parallel(&es, x, n, fs, bits, w512, &tv, stage1_prof, 0, 1, workers);
        }
        if (solve_mode != 0) break;
        int64_t act_tot = header_bytes;
        for (int li = 0; li < L_n; li++) {
            act_tot += use_cd_leaf[li] ? cd_rs[li] : es.items[final_choice[li]].r;
        }
        if (act_tot <= budget_bytes) break;
        if (opts->mode == 2) res->capped_by_max_bitrate = 1;
        int64_t excess = act_tot - budget_bytes;
        if (!res->repair_excess_bytes) res->repair_excess_bytes = excess;
        while (excess > 0) {
            int best_li = -1, best_id = -1;
            double best_pen = 1e300;
            int64_t best_save = 0;
            for (int li = 0; li < L_n; li++) {
                int64_t cur_r = use_cd_leaf[li] ? cd_rs[li] : es.items[final_choice[li]].r;
                double  cur_d = use_cd_leaf[li] ? cd_ds[li] : es.items[final_choice[li]].d;
                const EdgeOpt *p_eo = &es.items[path1[li]];
                int cv = edge_cap_c(p_eo->g0, p_eo->g1, T_sub, peak_sub, bits);
                for (int k2 = 0; k2 <= cv; k2++) {
                    int id = es_find(&es, p_eo->g0, p_eo->g1, k2);
                    if (id >= 0 && es.items[id].pkt != NULL && es.items[id].r < cur_r) {
                        int64_t sv = cur_r - es.items[id].r;
                        double dd = (es.items[id].d > cur_d) ? (es.items[id].d - cur_d) : 0.0;
                        /* The final pass cannot spend surplus bytes. Among swaps
                         * that close the deficit, prefer the smallest increase in D. */
                        int64_t useful = sv < excess ? sv : excess;
                        double pen = dd / (double)useful;
                        if (pen < best_pen) { best_pen = pen; best_li = li; best_id = id; best_save = sv; }
                    }
                }
            }
            if (best_li < 0) break;
            if (use_cd_leaf[best_li]) { use_cd_leaf[best_li] = 0; if (res->cd_used > 0) res->cd_used--; }
            final_choice[best_li] = best_id;
            excess -= best_save;
        }
        if (excess > 0) {
            memcpy(final_choice, path1, (size_t)L_n * sizeof(int32_t));
            memset(use_cd_leaf, 0, (size_t)L_n);
            res->cd_used = 0;
            /* The next pass also materializes any uncached fallback. */
        }
    }

    /* =====================================================================
     * STAGE 4: Single-Call AVX2 Final Quantize + Pure-C Reframe + RFC 1321 MD5
     * ===================================================================== */
    for (int li = 0; li < L_n; li++) {
        if (use_cd_leaf[li] ? !cd_pkts[li] : !es.items[final_choice[li]].pkt) {
            snprintf(err_buf, err_cap, "Could not materialize a complete frame path.");
            for (int i = 0; i < L_n; ++i) { free(cd_pcms[i]); free(cd_pkts[i]); }
            free(cd_pcms); free(cd_pkts); free(cd_plens); free(cd_rs); free(cd_ds); free(cd_es);
            free(final_choice); free(use_cd_leaf); free(path1); free(dyn_mask); free(flux);
            tv_free(&tv); es_free(&es);
            free(w512); free(T_sub); free(peak_sub); free(base_512); free(w_pref); free(mono_dup);
            return 3;
        }
    }
    int32_t *y_pcm = (int32_t *)malloc((size_t)n * 2 * sizeof(int32_t));
    int64_t *q_st = (int64_t *)malloc((size_t)L_n * sizeof(int64_t));
    int32_t *q_ln = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
    int32_t *q_ks = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
    int32_t *q_li = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
    int nq = 0; int64_t q_tot_s = 0;

    int64_t *in_off = (int64_t *)malloc((size_t)L_n * sizeof(int64_t));
    int32_t *in_len = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
    int64_t *s_nums = (int64_t *)malloc((size_t)L_n * sizeof(int64_t));
    int32_t *f_smps = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
    int32_t *f_lens = (int32_t *)malloc((size_t)L_n * sizeof(int32_t));
    int64_t tot_in = 0, spos = 0;

    for (int li = 0; li < L_n; li++) {
        const EdgeOpt *eo = &es.items[final_choice[li]];
        int32_t ns = eo->ns;
        s_nums[li] = spos; f_smps[li] = ns;
        if (use_cd_leaf[li]) {
            memcpy(y_pcm + spos * 2, cd_pcms[li], (size_t)(ns * 2) * sizeof(int32_t));
            in_off[li] = tot_in; in_len[li] = cd_plens[li]; tot_in += cd_plens[li];
            f_lens[li] = (int32_t)cd_rs[li];
        } else {
            q_st[nq] = spos; q_ln[nq] = ns; q_ks[nq] = eo->k; q_li[nq] = li;
            q_tot_s += ns; nq++;
            in_off[li] = tot_in; in_len[li] = eo->pkt_len; tot_in += eo->pkt_len;
            f_lens[li] = (int32_t)eo->r;
        }
        spos += ns;
    }
    if (nq > 0) {
        int32_t *q_pk = (int32_t *)malloc((size_t)(q_tot_s * 2) * sizeof(int32_t));
        double *q_od = (double *)malloc((size_t)nq * sizeof(double));
        quantize_edges_batch_avx2(x, n, bits, q_st, q_ln, q_ks, nq, w512, q_pk, q_od, NULL);
        int64_t pin = 0;
        for (int i = 0; i < nq; i++) {
            memcpy(y_pcm + q_st[i] * 2, q_pk + pin * 2, (size_t)(q_ln[i] * 2) * sizeof(int32_t));
            pin += q_ln[i];
        }
        free(q_pk); free(q_od);
    }

    uint8_t *in_blob = (uint8_t *)malloc((size_t)tot_in);
    for (int li = 0; li < L_n; li++) {
        if (use_cd_leaf[li]) memcpy(in_blob + in_off[li], cd_pkts[li], (size_t)cd_plens[li]);
        else memcpy(in_blob + in_off[li], es.items[final_choice[li]].pkt, (size_t)es.items[final_choice[li]].pkt_len);
    }

    int64_t out_cap = tot_in + (int64_t)L_n * 8 + 128;
    uint8_t *out_frames = (uint8_t *)malloc((size_t)out_cap);
    int64_t out_tot = 0; int32_t min_l = 0, max_l = 0;
    int rc_rf = compat
        ? reframe_fixed_batch_c(in_blob, in_off, in_len, L_n, out_frames, out_cap, &out_tot, &min_l, &max_l, f_lens)
        : reframe_variable_batch_c(in_blob, in_off, in_len, s_nums, L_n, out_frames, out_cap, &out_tot, &min_l, &max_l);
    if (rc_rf != 0) {
        snprintf(err_buf, err_cap, "reframe batch failed (%d)", rc_rf);
        return 3;
    }

    uint8_t md5[16];
    ff_md5_pcm(y_pcm, n, 2, bits, md5);
    int32_t min_bs = 65535, max_bs = 0;
    if (compat) {
        /* RFC 9639 Section 8.2: fixed-blocksize stream MUST have min_blocksize == max_blocksize */
        int32_t fb = (L_n > 0) ? f_smps[0] : 2048;
        if (fb < 16) fb = 16;
        min_bs = fb;
        max_bs = fb;
    } else {
        int non_last = (L_n > 1) ? (L_n - 1) : L_n;
        for (int i = 0; i < non_last; i++) if (f_smps[i] < min_bs) min_bs = f_smps[i];
        if (min_bs < 16) min_bs = 16;
        for (int i = 0; i < L_n; i++) if (f_smps[i] > max_bs) max_bs = f_smps[i];
    }

    res->flac_len = 42 + (size_t)out_tot;
    res->flac_buf = (uint8_t *)malloc(res->flac_len);
    build_base_flac_header(res->flac_buf, fs, 2, bits, n, min_bs, max_bs, min_l, max_l, md5);
    memcpy(res->flac_buf + 42, out_frames, (size_t)out_tot);
    res->frame_lens = f_lens;
    res->frame_samples = f_smps;
    res->n_frames = L_n;
    res->seconds = ff_now_sec() - t0;

    for (int i = 0; i < L_n; i++) { free(cd_pcms[i]); free(cd_pkts[i]); }
    free(cd_pcms); free(cd_pkts); free(cd_plens); free(cd_rs); free(cd_ds); free(cd_es);
    free(final_choice); free(use_cd_leaf); free(path1);
    free(y_pcm); free(q_st); free(q_ln); free(q_ks); free(q_li);
    free(in_off); free(in_len); free(s_nums); free(in_blob); free(out_frames);
    free(dyn_mask); free(flux);
    tv_free(&tv); es_free(&es);
    free(w512); free(T_sub); free(peak_sub); free(base_512); free(w_pref); free(mono_dup);
    return 0;
}

void ff_encode_result_free(FfEncodeResult *res) {
    if (!res) return;
    free(res->flac_buf); res->flac_buf = NULL;
    free(res->frame_lens); res->frame_lens = NULL;
    free(res->frame_samples); res->frame_samples = NULL;
}
