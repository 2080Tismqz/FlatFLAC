/* FlatFLAC Track A Zero-SDK Multi-Blocksize (256..4608) OpenCL 1.2+ Compute Host
 * Dynamically loads OpenCL.dll / libOpenCL.so.1; mirrors flatflac_dag_vk.c API!
 */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#ifdef _WIN32
#include <windows.h>
#define CL_CALL __stdcall
static void *cl_dlopen(void) { return (void *)LoadLibraryA("OpenCL.dll"); }
static void *cl_dlsym(void *h, const char *s) { return (void *)GetProcAddress((HMODULE)h, s); }
#else
#include <dlfcn.h>
#define CL_CALL
static void *cl_dlopen(void) {
    void *h = dlopen("libOpenCL.so.1", RTLD_NOW | RTLD_LOCAL);
    return h ? h : dlopen("libOpenCL.so", RTLD_NOW | RTLD_LOCAL);
}
static void *cl_dlsym(void *h, const char *s) { return dlsym(h, s); }
#endif

typedef int32_t cl_int;
typedef uint32_t cl_uint;
typedef uint64_t cl_ulong;
typedef void *cl_platform_id;
typedef void *cl_device_id;
typedef void *cl_context;
typedef void *cl_command_queue;
typedef void *cl_mem;
typedef void *cl_program;
typedef void *cl_kernel;

enum {
    CL_DEVICE_TYPE_GPU = 4,
    CL_DEVICE_NAME = 0x102B,
    CL_DEVICE_MAX_COMPUTE_UNITS = 0x1002,
    CL_MEM_WRITE_ONLY = 2,
    CL_MEM_READ_ONLY = 4,
    CL_MEM_COPY_HOST_PTR = 32,
};

typedef cl_int (CL_CALL *pfn_GetPlatformIDs)(cl_uint, cl_platform_id *, cl_uint *);
typedef cl_int (CL_CALL *pfn_GetDeviceIDs)(cl_platform_id, cl_ulong, cl_uint, cl_device_id *, cl_uint *);
typedef cl_int (CL_CALL *pfn_GetDeviceInfo)(cl_device_id, cl_uint, size_t, void *, size_t *);
typedef cl_context (CL_CALL *pfn_CreateContext)(const void *, cl_uint, const cl_device_id *, void *, void *, cl_int *);
typedef cl_command_queue (CL_CALL *pfn_CreateCommandQueue)(cl_context, cl_device_id, cl_ulong, cl_int *);
typedef cl_program (CL_CALL *pfn_CreateProgramWithSource)(cl_context, cl_uint, const char **, const size_t *, cl_int *);
typedef cl_int (CL_CALL *pfn_BuildProgram)(cl_program, cl_uint, const cl_device_id *, const char *, void *, void *);
typedef cl_kernel (CL_CALL *pfn_CreateKernel)(cl_program, const char *, cl_int *);
typedef cl_mem (CL_CALL *pfn_CreateBuffer)(cl_context, cl_ulong, size_t, void *, cl_int *);
typedef cl_int (CL_CALL *pfn_SetKernelArg)(cl_kernel, cl_uint, size_t, const void *);
typedef cl_int (CL_CALL *pfn_EnqueueNDRangeKernel)(cl_command_queue, cl_kernel, cl_uint, const size_t *, const size_t *, const size_t *, cl_uint, const void *, void *);
typedef cl_int (CL_CALL *pfn_EnqueueReadBuffer)(cl_command_queue, cl_mem, cl_uint, size_t, size_t, void *, cl_uint, const void *, void *);
typedef cl_int (CL_CALL *pfn_Finish)(cl_command_queue);
typedef cl_int (CL_CALL *pfn_ReleaseMemObject)(cl_mem);
typedef cl_int (CL_CALL *pfn_ReleaseKernel)(cl_kernel);
typedef cl_int (CL_CALL *pfn_ReleaseProgram)(cl_program);
typedef cl_int (CL_CALL *pfn_ReleaseCommandQueue)(cl_command_queue);
typedef cl_int (CL_CALL *pfn_ReleaseContext)(cl_context);

typedef struct {
    void *dll;
    cl_device_id dev;
    cl_context ctx;
    cl_command_queue q;
    cl_program prog;
    cl_kernel kern;
    char dev_name[256];

    pfn_CreateBuffer CreateBuffer;
    pfn_SetKernelArg SetKernelArg;
    pfn_EnqueueNDRangeKernel EnqueueNDRangeKernel;
    pfn_EnqueueReadBuffer EnqueueReadBuffer;
    pfn_Finish Finish;
    pfn_ReleaseMemObject ReleaseMemObject;
    pfn_ReleaseKernel ReleaseKernel;
    pfn_ReleaseProgram ReleaseProgram;
    pfn_ReleaseCommandQueue ReleaseCommandQueue;
    pfn_ReleaseContext ReleaseContext;
} DagOclCtx;

static int is_discrete_name(const char *s) {
    char lo[256];
    size_t n = strlen(s); if (n > 255) n = 255;
    for (size_t i = 0; i < n; i++) lo[i] = (char)tolower((unsigned char)s[i]);
    lo[n] = 0;
    return strstr(lo, "nvidia") || strstr(lo, "quadro") || strstr(lo, "geforce") ||
           strstr(lo, "rtx") || strstr(lo, "gtx") || strstr(lo, "radeon") || strstr(lo, "amd");
}

void *ocl_dag_create(int device_idx, const char *src, size_t src_len, char *out_name, int name_cap) {
    void *dll = cl_dlopen();
    if (!dll) return NULL;
    #define LOADCL(f, t) t f = (t)cl_dlsym(dll, "cl" #f); if (!f) return NULL;
    LOADCL(GetPlatformIDs, pfn_GetPlatformIDs);
    LOADCL(GetDeviceIDs, pfn_GetDeviceIDs);
    LOADCL(GetDeviceInfo, pfn_GetDeviceInfo);
    LOADCL(CreateContext, pfn_CreateContext);
    LOADCL(CreateCommandQueue, pfn_CreateCommandQueue);
    LOADCL(CreateProgramWithSource, pfn_CreateProgramWithSource);
    LOADCL(BuildProgram, pfn_BuildProgram);
    LOADCL(CreateKernel, pfn_CreateKernel);

    cl_uint nplat = 0;
    if (GetPlatformIDs(0, NULL, &nplat) != 0 || nplat == 0) return NULL;
    if (nplat > 16) nplat = 16;
    cl_platform_id plats[16];
    GetPlatformIDs(nplat, plats, NULL);

    cl_device_id devs[32];
    char names[32][256];
    cl_uint cus[32];
    int ndev = 0;
    for (cl_uint p = 0; p < nplat && ndev < 32; p++) {
        cl_uint nd = 0;
        if (GetDeviceIDs(plats[p], CL_DEVICE_TYPE_GPU, 0, NULL, &nd) != 0 || nd == 0) continue;
        if (nd > 16) nd = 16;
        cl_device_id tmp[16];
        GetDeviceIDs(plats[p], CL_DEVICE_TYPE_GPU, nd, tmp, NULL);
        for (cl_uint i = 0; i < nd && ndev < 32; i++) {
            devs[ndev] = tmp[i];
            memset(names[ndev], 0, 256);
            GetDeviceInfo(tmp[i], CL_DEVICE_NAME, 255, names[ndev], NULL);
            cus[ndev] = 1;
            GetDeviceInfo(tmp[i], CL_DEVICE_MAX_COMPUTE_UNITS, sizeof(cl_uint), &cus[ndev], NULL);
            ndev++;
        }
    }
    if (ndev == 0 || device_idx < 0 || device_idx >= ndev) return NULL;
    int ord[32];
    for (int i = 0; i < ndev; i++) ord[i] = i;
    for (int i = 0; i < ndev; i++) {
        for (int j = i + 1; j < ndev; j++) {
            int di = is_discrete_name(names[ord[i]]), dj = is_discrete_name(names[ord[j]]);
            if (dj > di || (dj == di && cus[ord[j]] > cus[ord[i]])) {
                int t = ord[i]; ord[i] = ord[j]; ord[j] = t;
            }
        }
    }
    int pick = ord[device_idx];

    DagOclCtx *c = (DagOclCtx *)calloc(1, sizeof(DagOclCtx));
    if (!c) return NULL;
    c->dll = dll;
    c->dev = devs[pick];
    strncpy(c->dev_name, names[pick], 255);
    if (out_name && name_cap > 0) { strncpy(out_name, c->dev_name, (size_t)name_cap - 1); out_name[name_cap - 1] = 0; }

    #define LOADCC(f, t) c->f = (t)cl_dlsym(dll, "cl" #f); if (!c->f) { free(c); return NULL; }
    LOADCC(CreateBuffer, pfn_CreateBuffer);
    LOADCC(SetKernelArg, pfn_SetKernelArg);
    LOADCC(EnqueueNDRangeKernel, pfn_EnqueueNDRangeKernel);
    LOADCC(EnqueueReadBuffer, pfn_EnqueueReadBuffer);
    LOADCC(Finish, pfn_Finish);
    LOADCC(ReleaseMemObject, pfn_ReleaseMemObject);
    LOADCC(ReleaseKernel, pfn_ReleaseKernel);
    LOADCC(ReleaseProgram, pfn_ReleaseProgram);
    LOADCC(ReleaseCommandQueue, pfn_ReleaseCommandQueue);
    LOADCC(ReleaseContext, pfn_ReleaseContext);

    cl_int err = 0;
    c->ctx = CreateContext(NULL, 1, &c->dev, NULL, NULL, &err);
    if (err != 0 || !c->ctx) { free(c); return NULL; }
    c->q = CreateCommandQueue(c->ctx, c->dev, 0, &err);
    if (err != 0 || !c->q) { c->ReleaseContext(c->ctx); free(c); return NULL; }
    const char *srcs[1] = { src };
    size_t lens[1] = { src_len };
    c->prog = CreateProgramWithSource(c->ctx, 1, srcs, lens, &err);
    if (err != 0 || !c->prog) { c->ReleaseCommandQueue(c->q); c->ReleaseContext(c->ctx); free(c); return NULL; }
    if (BuildProgram(c->prog, 1, &c->dev, "-cl-fast-relaxed-math", NULL, NULL) != 0) {
        c->ReleaseProgram(c->prog); c->ReleaseCommandQueue(c->q); c->ReleaseContext(c->ctx); free(c); return NULL;
    }
    c->kern = CreateKernel(c->prog, "estimate_dag_edges", &err);
    if (err != 0 || !c->kern) {
        c->ReleaseProgram(c->prog); c->ReleaseCommandQueue(c->q); c->ReleaseContext(c->ctx); free(c); return NULL;
    }
    return c;
}

int ocl_dag_estimate_edges(
    void *ctx_ptr,
    const int32_t *pcm,
    int32_t n_samples,
    const int32_t *starts,
    const int32_t *lens,
    const int32_t *ks,
    const float *w512,
    int32_t n_512,
    int32_t n_tasks,
    int32_t bits,
    uint32_t *out_bytes,
    float *out_wd
) {
    DagOclCtx *c = (DagOclCtx *)ctx_ptr;
    if (!c || n_tasks <= 0 || n_samples <= 0) return -1;
    cl_int err = 0;
    cl_mem b_pcm = c->CreateBuffer(c->ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, (size_t)n_samples * 2 * sizeof(int32_t), (void *)pcm, &err);
    cl_mem b_st  = c->CreateBuffer(c->ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, (size_t)n_tasks * sizeof(int32_t), (void *)starts, &err);
    cl_mem b_ln  = c->CreateBuffer(c->ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, (size_t)n_tasks * sizeof(int32_t), (void *)lens, &err);
    cl_mem b_ks  = c->CreateBuffer(c->ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, (size_t)n_tasks * sizeof(int32_t), (void *)ks, &err);
    cl_mem b_w   = c->CreateBuffer(c->ctx, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, (size_t)n_512 * sizeof(float), (void *)w512, &err);
    cl_mem b_or  = c->CreateBuffer(c->ctx, CL_MEM_WRITE_ONLY, (size_t)n_tasks * sizeof(uint32_t), NULL, &err);
    cl_mem b_od  = c->CreateBuffer(c->ctx, CL_MEM_WRITE_ONLY, (size_t)n_tasks * sizeof(float), NULL, &err);
    int rc = 0;
    if (!b_pcm || !b_st || !b_ln || !b_ks || !b_w || !b_or || !b_od) { rc = -2; goto done; }

    if (c->SetKernelArg(c->kern, 0, sizeof(cl_mem), &b_pcm) != 0) { rc = -6; goto done; }
    if (c->SetKernelArg(c->kern, 1, sizeof(cl_mem), &b_st) != 0) { rc = -6; goto done; }
    if (c->SetKernelArg(c->kern, 2, sizeof(cl_mem), &b_ln) != 0) { rc = -6; goto done; }
    if (c->SetKernelArg(c->kern, 3, sizeof(cl_mem), &b_ks) != 0) { rc = -6; goto done; }
    if (c->SetKernelArg(c->kern, 4, sizeof(cl_mem), &b_w) != 0) { rc = -6; goto done; }
    if (c->SetKernelArg(c->kern, 5, sizeof(int32_t), &n_tasks) != 0) { rc = -6; goto done; }
    if (c->SetKernelArg(c->kern, 6, sizeof(int32_t), &bits) != 0) { rc = -6; goto done; }
    if (c->SetKernelArg(c->kern, 7, sizeof(cl_mem), &b_or) != 0) { rc = -6; goto done; }
    if (c->SetKernelArg(c->kern, 8, sizeof(cl_mem), &b_od) != 0) { rc = -6; goto done; }

    size_t lsz = 128;
    size_t gsz = (size_t)n_tasks * lsz;
    if (c->EnqueueNDRangeKernel(c->q, c->kern, 1, NULL, &gsz, &lsz, 0, NULL, NULL) != 0) { rc = -3; goto done; }
    /* In-order queue: wait only on the second read. */
    if (c->EnqueueReadBuffer(c->q, b_or, 0, 0, (size_t)n_tasks * sizeof(uint32_t), out_bytes, 0, NULL, NULL) != 0) { rc = -4; goto done; }
    if (c->EnqueueReadBuffer(c->q, b_od, 1, 0, (size_t)n_tasks * sizeof(float), out_wd, 0, NULL, NULL) != 0) { c->Finish(c->q); rc = -5; goto done; }

done:
    if (b_pcm) c->ReleaseMemObject(b_pcm);
    if (b_st)  c->ReleaseMemObject(b_st);
    if (b_ln)  c->ReleaseMemObject(b_ln);
    if (b_ks)  c->ReleaseMemObject(b_ks);
    if (b_w)   c->ReleaseMemObject(b_w);
    if (b_or)  c->ReleaseMemObject(b_or);
    if (b_od)  c->ReleaseMemObject(b_od);
    return rc;
}

void ocl_dag_destroy(void *ctx_ptr) {
    DagOclCtx *c = (DagOclCtx *)ctx_ptr;
    if (!c) return;
    if (c->kern) c->ReleaseKernel(c->kern);
    if (c->prog) c->ReleaseProgram(c->prog);
    if (c->q) c->ReleaseCommandQueue(c->q);
    if (c->ctx) c->ReleaseContext(c->ctx);
    free(c);
}

int ocl_dag_list_devices(char out_names[][256], int max_devs) {
    if (max_devs <= 0) return 0;
    void *dll = cl_dlopen();
    if (!dll) return 0;
    pfn_GetPlatformIDs GetPlatformIDs = (pfn_GetPlatformIDs)cl_dlsym(dll, "clGetPlatformIDs");
    pfn_GetDeviceIDs GetDeviceIDs = (pfn_GetDeviceIDs)cl_dlsym(dll, "clGetDeviceIDs");
    pfn_GetDeviceInfo GetDeviceInfo = (pfn_GetDeviceInfo)cl_dlsym(dll, "clGetDeviceInfo");
    if (!GetPlatformIDs || !GetDeviceIDs || !GetDeviceInfo) return 0;
    cl_uint nplat = 0;
    if (GetPlatformIDs(0, NULL, &nplat) != 0 || nplat == 0) return 0;
    if (nplat > 16) nplat = 16;
    cl_platform_id plats[16];
    GetPlatformIDs(nplat, plats, NULL);
    char names[32][256];
    cl_uint cus[32];
    int ndev = 0;
    for (cl_uint p = 0; p < nplat && ndev < 32; p++) {
        cl_uint nd = 0;
        if (GetDeviceIDs(plats[p], CL_DEVICE_TYPE_GPU, 0, NULL, &nd) != 0 || nd == 0) continue;
        if (nd > 16) nd = 16;
        cl_device_id tmp[16];
        GetDeviceIDs(plats[p], CL_DEVICE_TYPE_GPU, nd, tmp, NULL);
        for (cl_uint i = 0; i < nd && ndev < 32; i++) {
            memset(names[ndev], 0, 256);
            GetDeviceInfo(tmp[i], CL_DEVICE_NAME, 255, names[ndev], NULL);
            cus[ndev] = 1;
            GetDeviceInfo(tmp[i], CL_DEVICE_MAX_COMPUTE_UNITS, sizeof(cl_uint), &cus[ndev], NULL);
            ndev++;
        }
    }
    int ord[32];
    for (int i = 0; i < ndev; i++) ord[i] = i;
    for (int i = 0; i < ndev; i++) {
        for (int j = i + 1; j < ndev; j++) {
            int di = is_discrete_name(names[ord[i]]), dj = is_discrete_name(names[ord[j]]);
            if (dj > di || (dj == di && cus[ord[j]] > cus[ord[i]])) {
                int t = ord[i]; ord[i] = ord[j]; ord[j] = t;
            }
        }
    }
    int out_n = (ndev < max_devs) ? ndev : max_devs;
    for (int i = 0; i < out_n; i++) {
        strncpy(out_names[i], names[ord[i]], 255);
        out_names[i][255] = 0;
    }
    return out_n;
}
