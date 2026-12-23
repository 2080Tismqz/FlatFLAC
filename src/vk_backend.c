/* FlatFLAC Zero-SDK Vulkan 1.1 Compute Backend (dynamically loads vulkan-1.dll / libvulkan.so.1).
 * Compiles with standard gcc / zig cc without installing the Vulkan SDK.
 */
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#ifdef _WIN32
#include <windows.h>
#define API __declspec(dllexport)
#define VKAPI_PTR __stdcall
static void *vk_dlopen(void) { return (void *)LoadLibraryA("vulkan-1.dll"); }
static void *vk_dlsym(void *h, const char *s) { return (void *)GetProcAddress((HMODULE)h, s); }
#else
#include <dlfcn.h>
#define API __attribute__((visibility("default")))
#define VKAPI_PTR
static void *vk_dlopen(void) {
    void *h = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    return h ? h : dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
}
static void *vk_dlsym(void *h, const char *s) { return dlsym(h, s); }
#endif

/* Minimal Vulkan 1.1 ABI definitions (spec-guaranteed fixed C layout) */
typedef uint32_t VkFlags;
typedef uint32_t VkBool32;
typedef uint64_t VkDeviceSize;
typedef int32_t VkResult;

typedef struct VkInstance_T *VkInstance;
typedef struct VkPhysicalDevice_T *VkPhysicalDevice;
typedef struct VkDevice_T *VkDevice;
typedef struct VkQueue_T *VkQueue;
typedef struct VkCommandBuffer_T *VkCommandBuffer;
typedef uint64_t VkBuffer;
typedef uint64_t VkDeviceMemory;
typedef uint64_t VkShaderModule;
typedef uint64_t VkDescriptorSetLayout;
typedef uint64_t VkPipelineLayout;
typedef uint64_t VkPipeline;
typedef uint64_t VkDescriptorPool;
typedef uint64_t VkDescriptorSet;
typedef uint64_t VkCommandPool;
typedef uint64_t VkFence;
typedef uint64_t VkPipelineCache;

enum {
    VK_SUCCESS = 0,
    VK_STRUCTURE_TYPE_APPLICATION_INFO = 0,
    VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO = 1,
    VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO = 2,
    VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO = 3,
    VK_STRUCTURE_TYPE_SUBMIT_INFO = 4,
    VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO = 5,
    VK_STRUCTURE_TYPE_FENCE_CREATE_INFO = 8,
    VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO = 12,
    VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO = 16,
    VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO = 18,
    VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO = 29,
    VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO = 30,
    VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO = 32,
    VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO = 33,
    VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO = 34,
    VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET = 35,
    VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO = 39,
    VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO = 40,
    VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO = 42,

    VK_QUEUE_COMPUTE_BIT = 0x00000002,
    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT = 0x00000001,
    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT = 0x00000002,
    VK_MEMORY_PROPERTY_HOST_COHERENT_BIT = 0x00000004,
    VK_BUFFER_USAGE_TRANSFER_SRC_BIT = 0x00000001,
    VK_BUFFER_USAGE_TRANSFER_DST_BIT = 0x00000002,
    VK_BUFFER_USAGE_STORAGE_BUFFER_BIT = 0x00000020,
    VK_SHARING_MODE_EXCLUSIVE = 0,
    VK_DESCRIPTOR_TYPE_STORAGE_BUFFER = 7,
    VK_SHADER_STAGE_COMPUTE_BIT = 0x00000020,
    VK_PIPELINE_BIND_POINT_COMPUTE = 1,
    VK_COMMAND_BUFFER_LEVEL_PRIMARY = 0,
    VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT = 0x00000001,
    VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT = 0x00000002,
    VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU = 2,
};

typedef struct {
    uint32_t sType; const void *pNext;
    const char *pApplicationName; uint32_t applicationVersion;
    const char *pEngineName; uint32_t engineVersion;
    uint32_t apiVersion;
} VkApplicationInfo;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    const VkApplicationInfo *pApplicationInfo;
    uint32_t enabledLayerCount; const char *const *ppEnabledLayerNames;
    uint32_t enabledExtensionCount; const char *const *ppEnabledExtensionNames;
} VkInstanceCreateInfo;

typedef struct {
    uint32_t queueFlags; uint32_t queueCount;
    uint32_t timestampValidBits;
    uint32_t minImageTransferGranularity[3];
} VkQueueFamilyProperties;

typedef struct {
    uint32_t apiVersion; uint32_t driverVersion;
    uint32_t vendorID; uint32_t deviceID;
    uint32_t deviceType;
    char deviceName[256];
    uint8_t pipelineCacheUUID[16];
    uint8_t limits_and_sparse[1024]; /* oversized safe tail for VkPhysicalDeviceProperties */
} VkPhysicalDeviceProperties;

typedef struct { uint32_t propertyFlags; uint32_t heapIndex; } VkMemoryType;
typedef struct { VkDeviceSize size; VkFlags flags; } VkMemoryHeap;
typedef struct {
    uint32_t memoryTypeCount; VkMemoryType memoryTypes[32];
    uint32_t memoryHeapCount; VkMemoryHeap memoryHeaps[16];
} VkPhysicalDeviceMemoryProperties;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    uint32_t queueFamilyIndex; uint32_t queueCount;
    const float *pQueuePriorities;
} VkDeviceQueueCreateInfo;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    uint32_t queueCreateInfoCount; const VkDeviceQueueCreateInfo *pQueueCreateInfos;
    uint32_t enabledLayerCount; const char *const *ppEnabledLayerNames;
    uint32_t enabledExtensionCount; const char *const *ppEnabledExtensionNames;
    const void *pEnabledFeatures;
} VkDeviceCreateInfo;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    size_t codeSize; const uint32_t *pCode;
} VkShaderModuleCreateInfo;

typedef struct {
    uint32_t binding; uint32_t descriptorType; uint32_t descriptorCount;
    VkFlags stageFlags; const void *pImmutableSamplers;
} VkDescriptorSetLayoutBinding;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    uint32_t bindingCount; const VkDescriptorSetLayoutBinding *pBindings;
} VkDescriptorSetLayoutCreateInfo;

typedef struct { VkFlags stageFlags; uint32_t offset; uint32_t size; } VkPushConstantRange;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    uint32_t setLayoutCount; const VkDescriptorSetLayout *pSetLayouts;
    uint32_t pushConstantRangeCount; const VkPushConstantRange *pPushConstantRanges;
} VkPipelineLayoutCreateInfo;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    VkFlags stage; VkShaderModule module; const char *pName;
    const void *pSpecializationInfo;
} VkPipelineShaderStageCreateInfo;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    VkPipelineShaderStageCreateInfo stage;
    VkPipelineLayout layout;
    VkPipeline basePipelineHandle; int32_t basePipelineIndex;
} VkComputePipelineCreateInfo;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    VkDeviceSize size; VkFlags usage; uint32_t sharingMode;
    uint32_t queueFamilyIndexCount; const uint32_t *pQueueFamilyIndices;
} VkBufferCreateInfo;

typedef struct { VkDeviceSize size; VkDeviceSize alignment; uint32_t memoryTypeBits; } VkMemoryRequirements;

typedef struct {
    uint32_t sType; const void *pNext;
    VkDeviceSize allocationSize; uint32_t memoryTypeIndex;
} VkMemoryAllocateInfo;

typedef struct { uint32_t type; uint32_t descriptorCount; } VkDescriptorPoolSize;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    uint32_t maxSets; uint32_t poolSizeCount; const VkDescriptorPoolSize *pPoolSizes;
} VkDescriptorPoolCreateInfo;

typedef struct {
    uint32_t sType; const void *pNext;
    VkDescriptorPool descriptorPool; uint32_t descriptorSetCount;
    const VkDescriptorSetLayout *pSetLayouts;
} VkDescriptorSetAllocateInfo;

typedef struct { VkBuffer buffer; VkDeviceSize offset; VkDeviceSize range; } VkDescriptorBufferInfo;

typedef struct {
    uint32_t sType; const void *pNext;
    VkDescriptorSet dstSet; uint32_t dstBinding; uint32_t dstArrayElement;
    uint32_t descriptorCount; uint32_t descriptorType;
    const void *pImageInfo; const VkDescriptorBufferInfo *pBufferInfo; const void *pTexelBufferView;
} VkWriteDescriptorSet;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    uint32_t queueFamilyIndex;
} VkCommandPoolCreateInfo;

typedef struct {
    uint32_t sType; const void *pNext;
    VkCommandPool commandPool; uint32_t level; uint32_t commandBufferCount;
} VkCommandBufferAllocateInfo;

typedef struct {
    uint32_t sType; const void *pNext; VkFlags flags;
    const void *pInheritanceInfo;
} VkCommandBufferBeginInfo;

typedef struct {
    uint32_t sType; const void *pNext;
    uint32_t waitSemaphoreCount; const uint64_t *pWaitSemaphores; const VkFlags *pWaitDstStageMask;
    uint32_t commandBufferCount; const VkCommandBuffer *pCommandBuffers;
    uint32_t signalSemaphoreCount; const uint64_t *pSignalSemaphores;
} VkSubmitInfo;

typedef struct { uint32_t sType; const void *pNext; VkFlags flags; } VkFenceCreateInfo;
typedef struct { VkDeviceSize srcOffset; VkDeviceSize dstOffset; VkDeviceSize size; } VkBufferCopy;

/* Function pointer types */
typedef void *(VKAPI_PTR *PFN_vkGetInstanceProcAddr)(VkInstance, const char *);
typedef VkResult (VKAPI_PTR *PFN_vkCreateInstance)(const VkInstanceCreateInfo *, const void *, VkInstance *);
typedef void (VKAPI_PTR *PFN_vkDestroyInstance)(VkInstance, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkEnumeratePhysicalDevices)(VkInstance, uint32_t *, VkPhysicalDevice *);
typedef void (VKAPI_PTR *PFN_vkGetPhysicalDeviceProperties)(VkPhysicalDevice, VkPhysicalDeviceProperties *);
typedef void (VKAPI_PTR *PFN_vkGetPhysicalDeviceQueueFamilyProperties)(VkPhysicalDevice, uint32_t *, VkQueueFamilyProperties *);
typedef void (VKAPI_PTR *PFN_vkGetPhysicalDeviceMemoryProperties)(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties *);
typedef VkResult (VKAPI_PTR *PFN_vkCreateDevice)(VkPhysicalDevice, const VkDeviceCreateInfo *, const void *, VkDevice *);
typedef void (VKAPI_PTR *PFN_vkDestroyDevice)(VkDevice, const void *);
typedef void (VKAPI_PTR *PFN_vkGetDeviceQueue)(VkDevice, uint32_t, uint32_t, VkQueue *);
typedef VkResult (VKAPI_PTR *PFN_vkCreateShaderModule)(VkDevice, const VkShaderModuleCreateInfo *, const void *, VkShaderModule *);
typedef void (VKAPI_PTR *PFN_vkDestroyShaderModule)(VkDevice, VkShaderModule, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkCreateDescriptorSetLayout)(VkDevice, const VkDescriptorSetLayoutCreateInfo *, const void *, VkDescriptorSetLayout *);
typedef void (VKAPI_PTR *PFN_vkDestroyDescriptorSetLayout)(VkDevice, VkDescriptorSetLayout, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkCreatePipelineLayout)(VkDevice, const VkPipelineLayoutCreateInfo *, const void *, VkPipelineLayout *);
typedef void (VKAPI_PTR *PFN_vkDestroyPipelineLayout)(VkDevice, VkPipelineLayout, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkCreateComputePipelines)(VkDevice, VkPipelineCache, uint32_t, const VkComputePipelineCreateInfo *, const void *, VkPipeline *);
typedef void (VKAPI_PTR *PFN_vkDestroyPipeline)(VkDevice, VkPipeline, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkCreateDescriptorPool)(VkDevice, const VkDescriptorPoolCreateInfo *, const void *, VkDescriptorPool *);
typedef void (VKAPI_PTR *PFN_vkDestroyDescriptorPool)(VkDevice, VkDescriptorPool, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkAllocateDescriptorSets)(VkDevice, const VkDescriptorSetAllocateInfo *, VkDescriptorSet *);
typedef void (VKAPI_PTR *PFN_vkUpdateDescriptorSets)(VkDevice, uint32_t, const VkWriteDescriptorSet *, uint32_t, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkCreateCommandPool)(VkDevice, const VkCommandPoolCreateInfo *, const void *, VkCommandPool *);
typedef void (VKAPI_PTR *PFN_vkDestroyCommandPool)(VkDevice, VkCommandPool, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkAllocateCommandBuffers)(VkDevice, const VkCommandBufferAllocateInfo *, VkCommandBuffer *);
typedef VkResult (VKAPI_PTR *PFN_vkBeginCommandBuffer)(VkCommandBuffer, const VkCommandBufferBeginInfo *);
typedef VkResult (VKAPI_PTR *PFN_vkEndCommandBuffer)(VkCommandBuffer);
typedef VkResult (VKAPI_PTR *PFN_vkResetCommandBuffer)(VkCommandBuffer, VkFlags);
typedef void (VKAPI_PTR *PFN_vkCmdBindPipeline)(VkCommandBuffer, uint32_t, VkPipeline);
typedef void (VKAPI_PTR *PFN_vkCmdBindDescriptorSets)(VkCommandBuffer, uint32_t, VkPipelineLayout, uint32_t, uint32_t, const VkDescriptorSet *, uint32_t, const uint32_t *);
typedef void (VKAPI_PTR *PFN_vkCmdPushConstants)(VkCommandBuffer, VkPipelineLayout, VkFlags, uint32_t, uint32_t, const void *);
typedef void (VKAPI_PTR *PFN_vkCmdDispatch)(VkCommandBuffer, uint32_t, uint32_t, uint32_t);
typedef VkResult (VKAPI_PTR *PFN_vkQueueSubmit)(VkQueue, uint32_t, const VkSubmitInfo *, VkFence);
typedef VkResult (VKAPI_PTR *PFN_vkCreateFence)(VkDevice, const VkFenceCreateInfo *, const void *, VkFence *);
typedef void (VKAPI_PTR *PFN_vkDestroyFence)(VkDevice, VkFence, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkWaitForFences)(VkDevice, uint32_t, const VkFence *, VkBool32, uint64_t);
typedef VkResult (VKAPI_PTR *PFN_vkResetFences)(VkDevice, uint32_t, const VkFence *);
typedef VkResult (VKAPI_PTR *PFN_vkCreateBuffer)(VkDevice, const VkBufferCreateInfo *, const void *, VkBuffer *);
typedef void (VKAPI_PTR *PFN_vkDestroyBuffer)(VkDevice, VkBuffer, const void *);
typedef void (VKAPI_PTR *PFN_vkGetBufferMemoryRequirements)(VkDevice, VkBuffer, VkMemoryRequirements *);
typedef VkResult (VKAPI_PTR *PFN_vkAllocateMemory)(VkDevice, const VkMemoryAllocateInfo *, const void *, VkDeviceMemory *);
typedef void (VKAPI_PTR *PFN_vkFreeMemory)(VkDevice, VkDeviceMemory, const void *);
typedef VkResult (VKAPI_PTR *PFN_vkBindBufferMemory)(VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize);
typedef VkResult (VKAPI_PTR *PFN_vkMapMemory)(VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize, VkFlags, void **);
typedef void (VKAPI_PTR *PFN_vkUnmapMemory)(VkDevice, VkDeviceMemory);

typedef struct {
    void *dll;
    VkInstance inst;
    VkPhysicalDevice phys;
    VkDevice dev;
    VkQueue queue;
    uint32_t qfam;
    VkPhysicalDeviceMemoryProperties mem_props;
    VkShaderModule shader;
    VkDescriptorSetLayout dsl;
    VkPipelineLayout pl;
    VkPipeline pipe;
    VkDescriptorPool dpool;
    VkDescriptorSet dset;
    VkCommandPool cpool;
    VkCommandBuffer cbuf;
    VkFence fence;
    char dev_name[256];

    PFN_vkDestroyInstance DestroyInstance;
    PFN_vkDestroyDevice DestroyDevice;
    PFN_vkDestroyShaderModule DestroyShaderModule;
    PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout;
    PFN_vkDestroyPipelineLayout DestroyPipelineLayout;
    PFN_vkDestroyPipeline DestroyPipeline;
    PFN_vkDestroyDescriptorPool DestroyDescriptorPool;
    PFN_vkUpdateDescriptorSets UpdateDescriptorSets;
    PFN_vkDestroyCommandPool DestroyCommandPool;
    PFN_vkBeginCommandBuffer BeginCommandBuffer;
    PFN_vkEndCommandBuffer EndCommandBuffer;
    PFN_vkResetCommandBuffer ResetCommandBuffer;
    PFN_vkCmdBindPipeline CmdBindPipeline;
    PFN_vkCmdBindDescriptorSets CmdBindDescriptorSets;
    PFN_vkCmdPushConstants CmdPushConstants;
    PFN_vkCmdDispatch CmdDispatch;
    PFN_vkQueueSubmit QueueSubmit;
    PFN_vkDestroyFence DestroyFence;
    PFN_vkWaitForFences WaitForFences;
    PFN_vkResetFences ResetFences;
    PFN_vkCreateBuffer CreateBuffer;
    PFN_vkDestroyBuffer DestroyBuffer;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements;
    PFN_vkAllocateMemory AllocateMemory;
    PFN_vkFreeMemory FreeMemory;
    PFN_vkBindBufferMemory BindBufferMemory;
    PFN_vkMapMemory MapMemory;
    PFN_vkUnmapMemory UnmapMemory;
} FlatVkCtx;

static int find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, uint32_t flags) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if ((bits & (1u << i)) && ((mp->memoryTypes[i].propertyFlags & flags) == flags)) return (int)i;
    }
    return -1;
}

static int create_host_buf(FlatVkCtx *c, VkDeviceSize sz, VkBuffer *out_b, VkDeviceMemory *out_m) {
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, sz, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (c->CreateBuffer(c->dev, &bi, NULL, out_b) != VK_SUCCESS) return -1;
    VkMemoryRequirements req;
    c->GetBufferMemoryRequirements(c->dev, *out_b, &req);
    /* Prefer DEVICE_LOCAL | HOST_VISIBLE (ReBAR / unified iGPU), fallback to HOST_VISIBLE | HOST_COHERENT */
    int mt = find_mem_type(&c->mem_props, req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mt < 0) return -2;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, (uint32_t)mt };
    if (c->AllocateMemory(c->dev, &ai, NULL, out_m) != VK_SUCCESS) return -3;
    if (c->BindBufferMemory(c->dev, *out_b, *out_m, 0) != VK_SUCCESS) return -4;
    return 0;
}

API void *vk_create_ctx(int device_idx, const uint32_t *spv, size_t spv_bytes, char *out_name, int name_cap) {
    void *dll = vk_dlopen();
    if (!dll) return NULL;
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)vk_dlsym(dll, "vkGetInstanceProcAddr");
    if (!gipa) return NULL;
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    if (!CreateInstance) return NULL;

    FlatVkCtx *c = (FlatVkCtx *)calloc(1, sizeof(FlatVkCtx));
    if (!c) return NULL;
    c->dll = dll;

    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "FlatFLAC", 1, "FlatFLAC", 1, (1u << 22) | (1u << 12) }; /* 1.1 */
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    if (CreateInstance(&ici, NULL, &c->inst) != VK_SUCCESS) { free(c); return NULL; }

    #define LOAD(n) PFN_vk##n n = (PFN_vk##n)gipa(c->inst, "vk" #n)
    #define LOADC(n) c->n = (PFN_vk##n)gipa(c->inst, "vk" #n)
    LOAD(EnumeratePhysicalDevices);
    LOAD(GetPhysicalDeviceProperties);
    LOAD(GetPhysicalDeviceQueueFamilyProperties);
    LOAD(GetPhysicalDeviceMemoryProperties);
    LOAD(CreateDevice);
    LOAD(GetDeviceQueue);
    LOAD(CreateShaderModule);
    LOAD(CreateDescriptorSetLayout);
    LOAD(CreatePipelineLayout);
    LOAD(CreateComputePipelines);
    LOAD(CreateDescriptorPool);
    LOAD(AllocateDescriptorSets);
    LOAD(CreateCommandPool);
    LOAD(AllocateCommandBuffers);
    LOAD(CreateFence);

    LOADC(DestroyInstance); LOADC(DestroyDevice); LOADC(DestroyShaderModule);
    LOADC(DestroyDescriptorSetLayout); LOADC(DestroyPipelineLayout); LOADC(DestroyPipeline);
    LOADC(DestroyDescriptorPool); LOADC(UpdateDescriptorSets); LOADC(DestroyCommandPool);
    LOADC(BeginCommandBuffer); LOADC(EndCommandBuffer); LOADC(ResetCommandBuffer);
    LOADC(CmdBindPipeline); LOADC(CmdBindDescriptorSets); LOADC(CmdPushConstants); LOADC(CmdDispatch);
    LOADC(QueueSubmit); LOADC(DestroyFence); LOADC(WaitForFences); LOADC(ResetFences);
    LOADC(CreateBuffer); LOADC(DestroyBuffer); LOADC(GetBufferMemoryRequirements);
    LOADC(AllocateMemory); LOADC(FreeMemory); LOADC(BindBufferMemory);
    LOADC(MapMemory); LOADC(UnmapMemory);

    uint32_t ndev = 0;
    EnumeratePhysicalDevices(c->inst, &ndev, NULL);
    if (ndev == 0) { c->DestroyInstance(c->inst, NULL); free(c); return NULL; }
    if (ndev > 16) ndev = 16;
    VkPhysicalDevice devs[16];
    VkPhysicalDeviceProperties props[16];
    int order[16];
    EnumeratePhysicalDevices(c->inst, &ndev, devs);
    for (uint32_t i = 0; i < ndev; i++) { GetPhysicalDeviceProperties(devs[i], &props[i]); order[i] = (int)i; }
    /* Sort discrete GPUs first */
    for (uint32_t i = 0; i < ndev; i++) {
        for (uint32_t j = i + 1; j < ndev; j++) {
            int di = props[order[i]].deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
            int dj = props[order[j]].deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU;
            if (dj > di) { int t = order[i]; order[i] = order[j]; order[j] = t; }
        }
    }
    if (device_idx < 0 || device_idx >= (int)ndev) { c->DestroyInstance(c->inst, NULL); free(c); return NULL; }
    int pick = order[device_idx];
    c->phys = devs[pick];
    strncpy(c->dev_name, props[pick].deviceName, 255);
    if (out_name && name_cap > 0) { strncpy(out_name, c->dev_name, (size_t)name_cap - 1); out_name[name_cap - 1] = 0; }
    GetPhysicalDeviceMemoryProperties(c->phys, &c->mem_props);

    uint32_t nqf = 0;
    GetPhysicalDeviceQueueFamilyProperties(c->phys, &nqf, NULL);
    if (nqf > 32) nqf = 32;
    VkQueueFamilyProperties qfp[32];
    GetPhysicalDeviceQueueFamilyProperties(c->phys, &nqf, qfp);
    int qfam = -1;
    for (uint32_t i = 0; i < nqf; i++) {
        if (qfp[i].queueFlags & VK_QUEUE_COMPUTE_BIT) { qfam = (int)i; break; }
    }
    if (qfam < 0) { c->DestroyInstance(c->inst, NULL); free(c); return NULL; }
    c->qfam = (uint32_t)qfam;

    float prio = 1.0f;
    VkDeviceQueueCreateInfo dqci = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, NULL, 0, c->qfam, 1, &prio };
    VkDeviceCreateInfo dci = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, NULL, 0, 1, &dqci, 0, NULL, 0, NULL, NULL };
    if (CreateDevice(c->phys, &dci, NULL, &c->dev) != VK_SUCCESS) { c->DestroyInstance(c->inst, NULL); free(c); return NULL; }
    GetDeviceQueue(c->dev, c->qfam, 0, &c->queue);

    VkShaderModuleCreateInfo smci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, spv_bytes, spv };
    if (CreateShaderModule(c->dev, &smci, NULL, &c->shader) != VK_SUCCESS) goto fail;

    VkDescriptorSetLayoutBinding binds[5];
    for (uint32_t i = 0; i < 5; i++) {
        binds[i].binding = i; binds[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        binds[i].descriptorCount = 1; binds[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT; binds[i].pImmutableSamplers = NULL;
    }
    VkDescriptorSetLayoutCreateInfo dslci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, 5, binds };
    if (CreateDescriptorSetLayout(c->dev, &dslci, NULL, &c->dsl) != VK_SUCCESS) goto fail;

    VkPushConstantRange pcr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, 16 };
    VkPipelineLayoutCreateInfo plci = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &c->dsl, 1, &pcr };
    if (CreatePipelineLayout(c->dev, &plci, NULL, &c->pl) != VK_SUCCESS) goto fail;

    VkComputePipelineCreateInfo cpci = {
        VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, NULL, 0,
        { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, NULL, 0, VK_SHADER_STAGE_COMPUTE_BIT, c->shader, "main", NULL },
        c->pl, 0, -1
    };
    if (CreateComputePipelines(c->dev, 0, 1, &cpci, NULL, &c->pipe) != VK_SUCCESS) goto fail;

    VkDescriptorPoolSize dps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 5 };
    VkDescriptorPoolCreateInfo dpci = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, 1, 1, &dps };
    if (CreateDescriptorPool(c->dev, &dpci, NULL, &c->dpool) != VK_SUCCESS) goto fail;

    VkDescriptorSetAllocateInfo dsai = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, c->dpool, 1, &c->dsl };
    if (AllocateDescriptorSets(c->dev, &dsai, &c->dset) != VK_SUCCESS) goto fail;

    VkCommandPoolCreateInfo cmdpci = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, c->qfam };
    if (CreateCommandPool(c->dev, &cmdpci, NULL, &c->cpool) != VK_SUCCESS) goto fail;

    VkCommandBufferAllocateInfo cbai = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, c->cpool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 };
    if (AllocateCommandBuffers(c->dev, &cbai, &c->cbuf) != VK_SUCCESS) goto fail;

    VkFenceCreateInfo fci = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, NULL, 0 };
    if (CreateFence(c->dev, &fci, NULL, &c->fence) != VK_SUCCESS) goto fail;
    return c;

fail:
    if (c->dev) c->DestroyDevice(c->dev, NULL);
    if (c->inst) c->DestroyInstance(c->inst, NULL);
    free(c);
    return NULL;
}

API int vk_estimate_rd(
    void *ctx_ptr,
    const int32_t *pcm,
    const int32_t *caps,
    const int32_t *opts,
    int32_t N,
    int32_t M,
    int32_t bits,
    int32_t is_mono,
    uint32_t *out_bytes,
    uint64_t *out_mse_u64
) {
    FlatVkCtx *c = (FlatVkCtx *)ctx_ptr;
    if (!c || N <= 0 || M <= 0) return -1;

    VkDeviceSize sz[5] = {
        (VkDeviceSize)N * 4096 * sizeof(int32_t),
        (VkDeviceSize)N * sizeof(int32_t),
        (VkDeviceSize)M * N * sizeof(int32_t),
        (VkDeviceSize)M * N * sizeof(uint32_t),
        (VkDeviceSize)M * N * 4 * sizeof(uint64_t),
    };
    const void *src_ptrs[3] = { pcm, caps, opts };
    VkBuffer bufs[5] = {0};
    VkDeviceMemory mems[5] = {0};
    int rc = 0;

    for (int i = 0; i < 5; i++) {
        if (create_host_buf(c, sz[i], &bufs[i], &mems[i]) != 0) { rc = -10 - i; goto cleanup; }
        if (i < 3) {
            void *p = NULL;
            if (c->MapMemory(c->dev, mems[i], 0, sz[i], 0, &p) != VK_SUCCESS) { rc = -20 - i; goto cleanup; }
            memcpy(p, src_ptrs[i], (size_t)sz[i]);
            c->UnmapMemory(c->dev, mems[i]);
        }
    }

    VkDescriptorBufferInfo dbis[5];
    VkWriteDescriptorSet writes[5];
    for (int i = 0; i < 5; i++) {
        dbis[i].buffer = bufs[i]; dbis[i].offset = 0; dbis[i].range = sz[i];
        writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[i].pNext = NULL;
        writes[i].dstSet = c->dset; writes[i].dstBinding = (uint32_t)i; writes[i].dstArrayElement = 0;
        writes[i].descriptorCount = 1; writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        writes[i].pImageInfo = NULL; writes[i].pBufferInfo = &dbis[i]; writes[i].pTexelBufferView = NULL;
    }
    c->UpdateDescriptorSets(c->dev, 5, writes, 0, NULL);

    c->ResetCommandBuffer(c->cbuf, 0);
    VkCommandBufferBeginInfo cbbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
    if (c->BeginCommandBuffer(c->cbuf, &cbbi) != VK_SUCCESS) { rc = -30; goto cleanup; }
    c->CmdBindPipeline(c->cbuf, VK_PIPELINE_BIND_POINT_COMPUTE, c->pipe);
    c->CmdBindDescriptorSets(c->cbuf, VK_PIPELINE_BIND_POINT_COMPUTE, c->pl, 0, 1, &c->dset, 0, NULL);
    int32_t pc[4] = { N, M, bits, is_mono };
    c->CmdPushConstants(c->cbuf, c->pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16, pc);
    c->CmdDispatch(c->cbuf, (uint32_t)(M * N), 1, 1);
    if (c->EndCommandBuffer(c->cbuf) != VK_SUCCESS) { rc = -31; goto cleanup; }

    c->ResetFences(c->dev, 1, &c->fence);
    VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &c->cbuf, 0, NULL };
    if (c->QueueSubmit(c->queue, 1, &si, c->fence) != VK_SUCCESS) { rc = -32; goto cleanup; }
    if (c->WaitForFences(c->dev, 1, &c->fence, 1, 60000000000ULL) != VK_SUCCESS) { rc = -33; goto cleanup; }

    void *p3 = NULL, *p4 = NULL;
    if (c->MapMemory(c->dev, mems[3], 0, sz[3], 0, &p3) != VK_SUCCESS) { rc = -34; goto cleanup; }
    memcpy(out_bytes, p3, (size_t)sz[3]);
    c->UnmapMemory(c->dev, mems[3]);

    if (c->MapMemory(c->dev, mems[4], 0, sz[4], 0, &p4) != VK_SUCCESS) { rc = -35; goto cleanup; }
    memcpy(out_mse_u64, p4, (size_t)sz[4]);
    c->UnmapMemory(c->dev, mems[4]);

cleanup:
    for (int i = 0; i < 5; i++) {
        if (bufs[i]) c->DestroyBuffer(c->dev, bufs[i], NULL);
        if (mems[i]) c->FreeMemory(c->dev, mems[i], NULL);
    }
    return rc;
}

API void vk_destroy_ctx(void *ctx_ptr) {
    FlatVkCtx *c = (FlatVkCtx *)ctx_ptr;
    if (!c) return;
    if (c->fence) c->DestroyFence(c->dev, c->fence, NULL);
    if (c->cpool) c->DestroyCommandPool(c->dev, c->cpool, NULL);
    if (c->dpool) c->DestroyDescriptorPool(c->dev, c->dpool, NULL);
    if (c->pipe) c->DestroyPipeline(c->dev, c->pipe, NULL);
    if (c->pl) c->DestroyPipelineLayout(c->dev, c->pl, NULL);
    if (c->dsl) c->DestroyDescriptorSetLayout(c->dev, c->dsl, NULL);
    if (c->shader) c->DestroyShaderModule(c->dev, c->shader, NULL);
    if (c->dev) c->DestroyDevice(c->dev, NULL);
    if (c->inst) c->DestroyInstance(c->inst, NULL);
    free(c);
}
