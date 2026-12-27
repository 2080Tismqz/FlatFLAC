/* FlatFLAC Track A Zero-SDK Multi-Blocksize (256..4608) Vulkan 1.1 Compute Host DLL
 * v2 DEVICE_LOCAL GDDR5 VRAM Edition:
 *   - All 5 input buffers (pcm, starts, lens, ks, w512) reside in DEVICE_LOCAL GDDR5 VRAM (112 GB/s + L2!)
 *     uploaded ONCE per track via persistent host-visible staging buffer + vkCmdCopyBuffer (< 8 ms!)
 *   - Persistent grow-only staging + device buffers (zero per-track vkAllocateMemory / vkFreeMemory!)
 *   - Automatic <=32768-workgroup dispatch chunking (safe for 150k+ task albums & Windows TDR!)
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
    VK_STRUCTURE_TYPE_MEMORY_BARRIER = 46,

    VK_QUEUE_COMPUTE_BIT = 0x00000002,
    VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT = 0x00000001,
    VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT = 0x00000002,
    VK_ACCESS_SHADER_WRITE_BIT = 0x40,
    VK_ACCESS_HOST_READ_BIT = 0x2000,
    VK_PIPELINE_STAGE_HOST_BIT = 0x4000,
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
    VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT = 0x00000800,
    VK_PIPELINE_STAGE_TRANSFER_BIT = 0x00001000,
    VK_ACCESS_SHADER_READ_BIT = 0x00000020,
    VK_ACCESS_TRANSFER_WRITE_BIT = 0x00001000,
};

typedef struct { uint32_t sType; const void *pNext; const char *pApplicationName; uint32_t applicationVersion; const char *pEngineName; uint32_t engineVersion; uint32_t apiVersion; } VkApplicationInfo;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; const VkApplicationInfo *pApplicationInfo; uint32_t enabledLayerCount; const char *const *ppEnabledLayerNames; uint32_t enabledExtensionCount; const char *const *ppEnabledExtensionNames; } VkInstanceCreateInfo;
typedef struct { uint32_t queueFlags; uint32_t queueCount; uint32_t timestampValidBits; uint32_t minImageTransferGranularity[3]; } VkQueueFamilyProperties;
typedef struct { uint32_t apiVersion; uint32_t driverVersion; uint32_t vendorID; uint32_t deviceID; uint32_t deviceType; char deviceName[256]; uint8_t pipelineCacheUUID[16]; uint8_t limits_and_sparse[1024]; } VkPhysicalDeviceProperties;
typedef struct { uint32_t propertyFlags; uint32_t heapIndex; } VkMemoryType;
typedef struct { VkDeviceSize size; VkFlags flags; } VkMemoryHeap;
typedef struct { uint32_t memoryTypeCount; VkMemoryType memoryTypes[32]; uint32_t memoryHeapCount; VkMemoryHeap memoryHeaps[16]; } VkPhysicalDeviceMemoryProperties;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; uint32_t queueFamilyIndex; uint32_t queueCount; const float *pQueuePriorities; } VkDeviceQueueCreateInfo;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; uint32_t queueCreateInfoCount; const VkDeviceQueueCreateInfo *pQueueCreateInfos; uint32_t enabledLayerCount; const char *const *ppEnabledLayerNames; uint32_t enabledExtensionCount; const char *const *ppEnabledExtensionNames; const void *pEnabledFeatures; } VkDeviceCreateInfo;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; size_t codeSize; const uint32_t *pCode; } VkShaderModuleCreateInfo;
typedef struct { uint32_t binding; uint32_t descriptorType; uint32_t descriptorCount; VkFlags stageFlags; const void *pImmutableSamplers; } VkDescriptorSetLayoutBinding;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; uint32_t bindingCount; const VkDescriptorSetLayoutBinding *pBindings; } VkDescriptorSetLayoutCreateInfo;
typedef struct { VkFlags stageFlags; uint32_t offset; uint32_t size; } VkPushConstantRange;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; uint32_t setLayoutCount; const VkDescriptorSetLayout *pSetLayouts; uint32_t pushConstantRangeCount; const VkPushConstantRange *pPushConstantRanges; } VkPipelineLayoutCreateInfo;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; VkFlags stage; VkShaderModule module; const char *pName; const void *pSpecializationInfo; } VkPipelineShaderStageCreateInfo;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; VkPipelineShaderStageCreateInfo stage; VkPipelineLayout layout; VkPipeline basePipelineHandle; int32_t basePipelineIndex; } VkComputePipelineCreateInfo;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; VkDeviceSize size; VkFlags usage; uint32_t sharingMode; uint32_t queueFamilyIndexCount; const uint32_t *pQueueFamilyIndices; } VkBufferCreateInfo;
typedef struct { VkDeviceSize size; VkDeviceSize alignment; uint32_t memoryTypeBits; } VkMemoryRequirements;
typedef struct { uint32_t sType; const void *pNext; VkDeviceSize allocationSize; uint32_t memoryTypeIndex; } VkMemoryAllocateInfo;
typedef struct { uint32_t type; uint32_t descriptorCount; } VkDescriptorPoolSize;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; uint32_t maxSets; uint32_t poolSizeCount; const VkDescriptorPoolSize *pPoolSizes; } VkDescriptorPoolCreateInfo;
typedef struct { uint32_t sType; const void *pNext; VkDescriptorPool descriptorPool; uint32_t descriptorSetCount; const VkDescriptorSetLayout *pSetLayouts; } VkDescriptorSetAllocateInfo;
typedef struct { VkBuffer buffer; VkDeviceSize offset; VkDeviceSize range; } VkDescriptorBufferInfo;
typedef struct { uint32_t sType; const void *pNext; VkDescriptorSet dstSet; uint32_t dstBinding; uint32_t dstArrayElement; uint32_t descriptorCount; uint32_t descriptorType; const void *pImageInfo; const VkDescriptorBufferInfo *pBufferInfo; const void *pTexelBufferView; } VkWriteDescriptorSet;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; uint32_t queueFamilyIndex; } VkCommandPoolCreateInfo;
typedef struct { uint32_t sType; const void *pNext; VkCommandPool commandPool; uint32_t level; uint32_t commandBufferCount; } VkCommandBufferAllocateInfo;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; const void *pInheritanceInfo; } VkCommandBufferBeginInfo;
typedef struct { uint32_t sType; const void *pNext; uint32_t waitSemaphoreCount; const uint64_t *pWaitSemaphores; const VkFlags *pWaitDstStageMask; uint32_t commandBufferCount; const VkCommandBuffer *pCommandBuffers; uint32_t signalSemaphoreCount; const uint64_t *pSignalSemaphores; } VkSubmitInfo;
typedef struct { uint32_t sType; const void *pNext; VkFlags flags; } VkFenceCreateInfo;
typedef struct { VkDeviceSize srcOffset; VkDeviceSize dstOffset; VkDeviceSize size; } VkBufferCopy;
typedef struct { uint32_t sType; const void *pNext; VkFlags srcAccessMask; VkFlags dstAccessMask; } VkMemoryBarrier;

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
typedef void (VKAPI_PTR *PFN_vkCmdCopyBuffer)(VkCommandBuffer, VkBuffer, VkBuffer, uint32_t, const VkBufferCopy *);
typedef void (VKAPI_PTR *PFN_vkCmdPipelineBarrier)(VkCommandBuffer, VkFlags, VkFlags, VkFlags, uint32_t, const VkMemoryBarrier *, uint32_t, const void *, uint32_t, const void *);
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

#define N_BUFS 7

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

    /* Persistent grow-only GPU buffers:
     *   bufs[0..4] = DEVICE_LOCAL GDDR5 VRAM (read by all workgroups at 112 GB/s + L2!)
     *   bufs[5..6] = HOST_VISIBLE | HOST_COHERENT (written once per workgroup by lid==0)
     *   stg_buf    = single persistent HOST_VISIBLE staging buffer for uploading bufs[0..4]!
     */
    VkBuffer bufs[N_BUFS];
    VkDeviceMemory mems[N_BUFS];
    VkDeviceSize caps[N_BUFS];
    void *mapped[N_BUFS];

    VkBuffer stg_buf;
    VkDeviceMemory stg_mem;
    VkDeviceSize stg_cap;
    void *stg_mapped;
    int desc_dirty;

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
    PFN_vkCmdCopyBuffer CmdCopyBuffer;
    PFN_vkCmdPipelineBarrier CmdPipelineBarrier;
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
} DagVkCtx;

static int find_mem_type(const VkPhysicalDeviceMemoryProperties *mp, uint32_t bits, uint32_t flags) {
    for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
        if ((bits & (1u << i)) && ((mp->memoryTypes[i].propertyFlags & flags) == flags)) return (int)i;
    }
    return -1;
}

static int ensure_gpu_buf(DagVkCtx *c, int idx, VkDeviceSize need, int device_local) {
    if (need < 256) need = 256;
    if (c->bufs[idx] && c->caps[idx] >= need) return 0;
    if (c->mapped[idx]) { c->UnmapMemory(c->dev, c->mems[idx]); c->mapped[idx] = NULL; }
    if (c->bufs[idx]) { c->DestroyBuffer(c->dev, c->bufs[idx], NULL); c->bufs[idx] = 0; }
    if (c->mems[idx]) { c->FreeMemory(c->dev, c->mems[idx], NULL); c->mems[idx] = 0; }

    VkDeviceSize alloc_sz = need + (need >> 2);
    VkFlags usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | (device_local ? VK_BUFFER_USAGE_TRANSFER_DST_BIT : 0u);
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, alloc_sz, usage, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (c->CreateBuffer(c->dev, &bi, NULL, &c->bufs[idx]) != VK_SUCCESS) return -1;
    VkMemoryRequirements req;
    c->GetBufferMemoryRequirements(c->dev, c->bufs[idx], &req);
    int mt = -1;
    if (device_local) {
        mt = find_mem_type(&c->mem_props, req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    }
    if (mt < 0) {
        mt = find_mem_type(&c->mem_props, req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        device_local = 0;
    }
    if (mt < 0) return -2;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, (uint32_t)mt };
    if (c->AllocateMemory(c->dev, &ai, NULL, &c->mems[idx]) != VK_SUCCESS) return -3;
    if (c->BindBufferMemory(c->dev, c->bufs[idx], c->mems[idx], 0) != VK_SUCCESS) return -4;
    if (!device_local) {
        if (c->MapMemory(c->dev, c->mems[idx], 0, alloc_sz, 0, &c->mapped[idx]) != VK_SUCCESS) return -5;
    }
    c->caps[idx] = alloc_sz;
    c->desc_dirty = 1;
    return 0;
}

static int ensure_staging(DagVkCtx *c, VkDeviceSize need) {
    if (need < 4096) need = 4096;
    if (c->stg_buf && c->stg_cap >= need) return 0;
    if (c->stg_mapped) { c->UnmapMemory(c->dev, c->stg_mem); c->stg_mapped = NULL; }
    if (c->stg_buf) { c->DestroyBuffer(c->dev, c->stg_buf, NULL); c->stg_buf = 0; }
    if (c->stg_mem) { c->FreeMemory(c->dev, c->stg_mem, NULL); c->stg_mem = 0; }

    VkDeviceSize alloc_sz = need + (need >> 2);
    VkBufferCreateInfo bi = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, NULL, 0, alloc_sz, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, NULL };
    if (c->CreateBuffer(c->dev, &bi, NULL, &c->stg_buf) != VK_SUCCESS) return -1;
    VkMemoryRequirements req;
    c->GetBufferMemoryRequirements(c->dev, c->stg_buf, &req);
    int mt = find_mem_type(&c->mem_props, req.memoryTypeBits, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
    if (mt < 0) return -2;
    VkMemoryAllocateInfo ai = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, NULL, req.size, (uint32_t)mt };
    if (c->AllocateMemory(c->dev, &ai, NULL, &c->stg_mem) != VK_SUCCESS) return -3;
    if (c->BindBufferMemory(c->dev, c->stg_buf, c->stg_mem, 0) != VK_SUCCESS) return -4;
    if (c->MapMemory(c->dev, c->stg_mem, 0, alloc_sz, 0, &c->stg_mapped) != VK_SUCCESS) return -5;
    c->stg_cap = alloc_sz;
    return 0;
}

API void *vk_dag_create(int device_idx, const uint32_t *spv, size_t spv_bytes, char *out_name, int name_cap) {
    void *dll = vk_dlopen();
    if (!dll) return NULL;
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)vk_dlsym(dll, "vkGetInstanceProcAddr");
    if (!gipa) return NULL;
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    if (!CreateInstance) return NULL;

    DagVkCtx *c = (DagVkCtx *)calloc(1, sizeof(DagVkCtx));
    if (!c) return NULL;
    c->dll = dll;
    c->desc_dirty = 1;

    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "FlatFLAC-DAG", 1, "FlatFLAC-DAG", 1, (1u << 22) | (1u << 12) };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    if (CreateInstance(&ici, NULL, &c->inst) != VK_SUCCESS) { free(c); return NULL; }

    #define LOAD(n) PFN_vk##n n = (PFN_vk##n)gipa(c->inst, "vk" #n)
    #define LOADC(n) c->n = (PFN_vk##n)gipa(c->inst, "vk" #n)
    LOAD(EnumeratePhysicalDevices); LOAD(GetPhysicalDeviceProperties);
    LOAD(GetPhysicalDeviceQueueFamilyProperties); LOAD(GetPhysicalDeviceMemoryProperties);
    LOAD(CreateDevice); LOAD(GetDeviceQueue); LOAD(CreateShaderModule);
    LOAD(CreateDescriptorSetLayout); LOAD(CreatePipelineLayout); LOAD(CreateComputePipelines);
    LOAD(CreateDescriptorPool); LOAD(AllocateDescriptorSets); LOAD(CreateCommandPool);
    LOAD(AllocateCommandBuffers); LOAD(CreateFence);

    LOADC(DestroyInstance); LOADC(DestroyDevice); LOADC(DestroyShaderModule);
    LOADC(DestroyDescriptorSetLayout); LOADC(DestroyPipelineLayout); LOADC(DestroyPipeline);
    LOADC(DestroyDescriptorPool); LOADC(UpdateDescriptorSets); LOADC(DestroyCommandPool);
    LOADC(BeginCommandBuffer); LOADC(EndCommandBuffer); LOADC(ResetCommandBuffer);
    LOADC(CmdBindPipeline); LOADC(CmdBindDescriptorSets); LOADC(CmdPushConstants); LOADC(CmdDispatch);
    LOADC(CmdCopyBuffer); LOADC(CmdPipelineBarrier);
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

    VkDescriptorSetLayoutBinding binds[N_BUFS];
    for (uint32_t i = 0; i < N_BUFS; i++) {
        binds[i].binding = i; binds[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        binds[i].descriptorCount = 1; binds[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT; binds[i].pImmutableSamplers = NULL;
    }
    VkDescriptorSetLayoutCreateInfo dslci = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, N_BUFS, binds };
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

    VkDescriptorPoolSize dps = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, N_BUFS };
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

API int vk_dag_estimate_edges(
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
    DagVkCtx *c = (DagVkCtx *)ctx_ptr;
    if (!c || n_tasks <= 0 || n_samples <= 0) return -1;

    VkDeviceSize sz[N_BUFS] = {
        (VkDeviceSize)n_samples * 2 * sizeof(int32_t),
        (VkDeviceSize)n_tasks * sizeof(int32_t),
        (VkDeviceSize)n_tasks * sizeof(int32_t),
        (VkDeviceSize)n_tasks * sizeof(int32_t),
        (VkDeviceSize)n_512 * sizeof(float),
        (VkDeviceSize)n_tasks * sizeof(uint32_t),
        (VkDeviceSize)n_tasks * sizeof(float),
    };
    const void *srcs[5] = { pcm, starts, lens, ks, w512 };
    for (int i = 0; i < 5; i++) {
        if (ensure_gpu_buf(c, i, sz[i], 1) != 0) return -10 - i;
    }
    for (int i = 5; i < N_BUFS; i++) {
        if (ensure_gpu_buf(c, i, sz[i], 0) != 0) return -10 - i;
    }

    /* Pack all 5 input arrays into ONE persistent host staging buffer (256-byte aligned) */
    VkDeviceSize stg_off[5];
    VkDeviceSize tot_stg = 0;
    for (int i = 0; i < 5; i++) {
        tot_stg = (tot_stg + 255ULL) & ~255ULL;
        stg_off[i] = tot_stg;
        tot_stg += sz[i];
    }
    if (ensure_staging(c, tot_stg) != 0) return -20;
    for (int i = 0; i < 5; i++) {
        memcpy((uint8_t *)c->stg_mapped + stg_off[i], srcs[i], (size_t)sz[i]);
    }

    if (c->desc_dirty) {
        VkDescriptorBufferInfo dbis[N_BUFS];
        VkWriteDescriptorSet writes[N_BUFS];
        for (int i = 0; i < N_BUFS; i++) {
            dbis[i].buffer = c->bufs[i]; dbis[i].offset = 0; dbis[i].range = c->caps[i];
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET; writes[i].pNext = NULL;
            writes[i].dstSet = c->dset; writes[i].dstBinding = (uint32_t)i; writes[i].dstArrayElement = 0;
            writes[i].descriptorCount = 1; writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[i].pImageInfo = NULL; writes[i].pBufferInfo = &dbis[i]; writes[i].pTexelBufferView = NULL;
        }
        c->UpdateDescriptorSets(c->dev, N_BUFS, writes, 0, NULL);
        c->desc_dirty = 0;
    }

    /* Upload staging -> DEVICE_LOCAL GDDR5 VRAM ONCE, then dispatch chunks! */
    const int32_t CHUNK = 32768;
    /* Batch disjoint workgroups, keeping a bounded submission for display GPUs. */
    const int32_t batch = 4 * CHUNK;
    for (int32_t base = 0; base < n_tasks; base += batch) {

        c->ResetCommandBuffer(c->cbuf, 0);
        VkCommandBufferBeginInfo cbbi = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL };
        if (c->BeginCommandBuffer(c->cbuf, &cbbi) != VK_SUCCESS) return -30;

        if (base == 0) {
            for (int i = 0; i < 5; i++) {
                VkBufferCopy bc = { stg_off[i], 0, sz[i] };
                c->CmdCopyBuffer(c->cbuf, c->stg_buf, c->bufs[i], 1, &bc);
            }
            VkMemoryBarrier mb = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT };
            c->CmdPipelineBarrier(c->cbuf, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, NULL, 0, NULL);
        }

        c->CmdBindPipeline(c->cbuf, VK_PIPELINE_BIND_POINT_COMPUTE, c->pipe);
        c->CmdBindDescriptorSets(c->cbuf, VK_PIPELINE_BIND_POINT_COMPUTE, c->pl, 0, 1, &c->dset, 0, NULL);
        for (int32_t j = base; j < n_tasks && j < base + batch; j += CHUNK) {
            int32_t cnt = n_tasks - j;
            if (cnt > CHUNK) cnt = CHUNK;
            int32_t pc[4] = { n_tasks, bits, j, 0 };
            c->CmdPushConstants(c->cbuf, c->pl, VK_SHADER_STAGE_COMPUTE_BIT, 0, 16, pc);
            c->CmdDispatch(c->cbuf, (uint32_t)cnt, 1, 1);
        }
        VkMemoryBarrier visible = { VK_STRUCTURE_TYPE_MEMORY_BARRIER, NULL,
                                    VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_HOST_READ_BIT };
        c->CmdPipelineBarrier(c->cbuf, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_HOST_BIT,
                              0, 1, &visible, 0, NULL, 0, NULL);
        if (c->EndCommandBuffer(c->cbuf) != VK_SUCCESS) return -31;

        c->ResetFences(c->dev, 1, &c->fence);
        VkSubmitInfo si = { VK_STRUCTURE_TYPE_SUBMIT_INFO, NULL, 0, NULL, NULL, 1, &c->cbuf, 0, NULL };
        if (c->QueueSubmit(c->queue, 1, &si, c->fence) != VK_SUCCESS) return -32;
        if (c->WaitForFences(c->dev, 1, &c->fence, 1, 60000000000ULL) != VK_SUCCESS) return -33;
    }

    memcpy(out_bytes, c->mapped[5], (size_t)sz[5]);
    memcpy(out_wd, c->mapped[6], (size_t)sz[6]);
    return 0;
}

API void vk_dag_destroy(void *ctx_ptr) {
    DagVkCtx *c = (DagVkCtx *)ctx_ptr;
    if (!c) return;
    if (c->stg_mapped) c->UnmapMemory(c->dev, c->stg_mem);
    if (c->stg_buf) c->DestroyBuffer(c->dev, c->stg_buf, NULL);
    if (c->stg_mem) c->FreeMemory(c->dev, c->stg_mem, NULL);
    for (int i = 0; i < N_BUFS; i++) {
        if (c->mapped[i]) c->UnmapMemory(c->dev, c->mems[i]);
        if (c->bufs[i]) c->DestroyBuffer(c->dev, c->bufs[i], NULL);
        if (c->mems[i]) c->FreeMemory(c->dev, c->mems[i], NULL);
    }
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

API int vk_dag_list_devices(char out_names[][256], int max_devs) {
    if (max_devs <= 0) return 0;
    void *dll = vk_dlopen();
    if (!dll) return 0;
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)vk_dlsym(dll, "vkGetInstanceProcAddr");
    if (!gipa) return 0;
    PFN_vkCreateInstance CreateInstance = (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance");
    if (!CreateInstance) return 0;
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "FlatFLAC", 1, "FlatFLAC", 1, (1u << 22) | (1u << 12) };
    VkInstanceCreateInfo ici = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &app, 0, NULL, 0, NULL };
    VkInstance inst = NULL;
    if (CreateInstance(&ici, NULL, &inst) != VK_SUCCESS || !inst) return 0;
    PFN_vkEnumeratePhysicalDevices EnumDevs = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties GetProps = (PFN_vkGetPhysicalDeviceProperties)gipa(inst, "vkGetPhysicalDeviceProperties");
    PFN_vkDestroyInstance DestroyInstance = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");
    uint32_t ndev = 0;
    int out_n = 0;
    if (EnumDevs && GetProps && EnumDevs(inst, &ndev, NULL) == VK_SUCCESS && ndev > 0) {
        if (ndev > 16) ndev = 16;
        VkPhysicalDevice devs[16];
        EnumDevs(inst, &ndev, devs);
        VkPhysicalDeviceProperties props[16];
        int ord[16];
        for (uint32_t i = 0; i < ndev; i++) { GetProps(devs[i], &props[i]); ord[i] = (int)i; }
        /* Match vk_dag_create sorting: discrete GPU first (deviceType==2) */
        for (uint32_t i = 0; i < ndev; i++) {
            for (uint32_t j = i + 1; j < ndev; j++) {
                int di = (props[ord[i]].deviceType == 2), dj = (props[ord[j]].deviceType == 2);
                if (dj > di) { int t = ord[i]; ord[i] = ord[j]; ord[j] = t; }
            }
        }
        out_n = ((int)ndev < max_devs) ? (int)ndev : max_devs;
        for (int i = 0; i < out_n; i++) {
            strncpy(out_names[i], props[ord[i]].deviceName, 255);
            out_names[i][255] = 0;
        }
    }
    if (DestroyInstance) DestroyInstance(inst, NULL);
    return out_n;
}
