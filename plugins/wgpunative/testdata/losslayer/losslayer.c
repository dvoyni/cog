// A Vulkan layer for wgpunative's device loss test: once losslayer_lose is
// called, every call of the devices then alive that can report a lost device
// answers VK_ERROR_DEVICE_LOST instead of reaching the driver, while a device
// created later, gfx's recovered one, is passed through. The test enables it
// with VK_ADD_LAYER_PATH, the folder of losslayer.json, and
// VK_INSTANCE_LAYERS=VK_LAYER_COG_device_loss, and opens this library by its
// path to call losslayer_lose.
//
// Adapted from dvoyni/wgpu-native's tests/device_lost/layer/device_lost_layer.c,
// Copyright (c) 2021 The gfx-rs developers, under the MIT licence in
// LICENSE-wgpu-native beside this file.

#include <string.h>
#include <vulkan/vk_layer.h>
#include <vulkan/vulkan.h>

#define EXPORT __attribute__((visibility("default")))
#define SLOTS 16

// The device calls that can report a lost device, as X(name, the name of its
// extension, member, parameters, arguments).
#define DEVICE_CALLS(X)                                                                                  \
  X(vkQueueSubmit, NULL, queue_submit, (VkQueue h, uint32_t n, const VkSubmitInfo *s, VkFence f), (h, n, s, f)) \
  X(vkQueueSubmit2, "vkQueueSubmit2KHR", queue_submit2, (VkQueue h, uint32_t n, const VkSubmitInfo2 *s, VkFence f), (h, n, s, f)) \
  X(vkQueuePresentKHR, NULL, queue_present, (VkQueue h, const VkPresentInfoKHR *i), (h, i))           \
  X(vkQueueWaitIdle, NULL, queue_wait_idle, (VkQueue h), (h))                                         \
  X(vkDeviceWaitIdle, NULL, device_wait_idle, (VkDevice h), (h))                                      \
  X(vkAcquireNextImageKHR, NULL, acquire_next_image, (VkDevice h, VkSwapchainKHR c, uint64_t t, VkSemaphore s, VkFence f, uint32_t *i), (h, c, t, s, f, i)) \
  X(vkAcquireNextImage2KHR, NULL, acquire_next_image2, (VkDevice h, const VkAcquireNextImageInfoKHR *a, uint32_t *i), (h, a, i)) \
  X(vkWaitForFences, NULL, wait_for_fences, (VkDevice h, uint32_t n, const VkFence *f, VkBool32 a, uint64_t t), (h, n, f, a, t)) \
  X(vkGetFenceStatus, NULL, get_fence_status, (VkDevice h, VkFence f), (h, f))                        \
  X(vkWaitSemaphores, "vkWaitSemaphoresKHR", wait_semaphores, (VkDevice h, const VkSemaphoreWaitInfo *i, uint64_t t), (h, i, t)) \
  X(vkGetSemaphoreCounterValue, "vkGetSemaphoreCounterValueKHR", get_semaphore_counter_value, (VkDevice h, VkSemaphore s, uint64_t *v), (h, s, v))

#define MEMBER(name, extension, member, parameters, arguments) PFN_##name member;
typedef struct device_slot {
  void *key;
  VkDevice device;
  int lost;
  PFN_vkGetDeviceProcAddr get_device_proc_addr;
  DEVICE_CALLS(MEMBER)
} device_slot;

typedef struct instance_slot {
  void *key;
  PFN_vkGetInstanceProcAddr get_instance_proc_addr;
} instance_slot;

static instance_slot instances[SLOTS];
static device_slot devices[SLOTS];
static volatile int device_count;

// The loader's dispatch table, the first word of every dispatchable handle,
// keys a slot; a queue shares its device's, and a null key finds a free one.
static void *key_of(const void *handle) { return *(void *const *)handle; }
#define FIND(slots, key)                                                       \
  for (int i = 0; i < SLOTS; i++)                                              \
    if (slots[i].key == (key))                                                 \
      return &slots[i];                                                        \
  return NULL
static device_slot *find_device(void *key) { FIND(devices, key); }
static instance_slot *find_instance(void *key) { FIND(instances, key); }

// Loses every device alive once the work it was given has finished: a lost
// device runs nothing more, while wgpu-native, told its waits are over, frees
// what that work uses.
EXPORT void losslayer_lose(void) {
  for (int i = 0; i < SLOTS; i++)
    if (devices[i].key && !devices[i].lost) {
      devices[i].device_wait_idle(devices[i].device);
      devices[i].lost = 1;
    }
}

// How many devices were created through the layer: zero when the loader did
// not enable it.
EXPORT int losslayer_device_count(void) { return device_count; }

#define LOSE(name, extension, member, parameters, arguments)                   \
  static VKAPI_ATTR VkResult VKAPI_CALL layer_##name parameters {              \
    device_slot *d = find_device(key_of(h));                                   \
    return d->lost ? VK_ERROR_DEVICE_LOST : d->member arguments;               \
  }
DEVICE_CALLS(LOSE)

// The loader's link to the next layer, in a create info's chain.
#define NEXT_LINK(type, structure, info)                                       \
  type *link = (type *)(info)->pNext;                                          \
  while (link && !(link->sType == structure && link->function == VK_LAYER_LINK_INFO)) \
    link = (type *)link->pNext;                                                \
  if (!link)                                                                   \
    return VK_ERROR_INITIALIZATION_FAILED;                                     \
  PFN_vkGetInstanceProcAddr next = link->u.pLayerInfo->pfnNextGetInstanceProcAddr

static VKAPI_ATTR VkResult VKAPI_CALL layer_vkCreateInstance(const VkInstanceCreateInfo *info,
                                                             const VkAllocationCallbacks *allocator, VkInstance *instance) {
  NEXT_LINK(VkLayerInstanceCreateInfo, VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO, info);
  link->u.pLayerInfo = link->u.pLayerInfo->pNext;
  instance_slot *slot = find_instance(NULL);
  if (!slot)
    return VK_ERROR_TOO_MANY_OBJECTS;
  VkResult result = ((PFN_vkCreateInstance)next(VK_NULL_HANDLE, "vkCreateInstance"))(info, allocator, instance);
  if (result == VK_SUCCESS)
    *slot = (instance_slot){key_of(*instance), next};
  return result;
}

static VKAPI_ATTR void VKAPI_CALL layer_vkDestroyInstance(VkInstance handle, const VkAllocationCallbacks *allocator) {
  instance_slot *slot = find_instance(key_of(handle));
  PFN_vkDestroyInstance destroy = (PFN_vkDestroyInstance)slot->get_instance_proc_addr(handle, "vkDestroyInstance");
  memset(slot, 0, sizeof(*slot));
  destroy(handle, allocator);
}

static VKAPI_ATTR VkResult VKAPI_CALL layer_vkCreateDevice(VkPhysicalDevice physical, const VkDeviceCreateInfo *info,
                                                           const VkAllocationCallbacks *allocator, VkDevice *device) {
  NEXT_LINK(VkLayerDeviceCreateInfo, VK_STRUCTURE_TYPE_LOADER_DEVICE_CREATE_INFO, info);
  PFN_vkGetDeviceProcAddr next_device = link->u.pLayerInfo->pfnNextGetDeviceProcAddr;
  link->u.pLayerInfo = link->u.pLayerInfo->pNext;
  device_slot *d = find_device(NULL);
  if (!d)
    return VK_ERROR_TOO_MANY_OBJECTS;
  VkResult result = ((PFN_vkCreateDevice)next(VK_NULL_HANDLE, "vkCreateDevice"))(physical, info, allocator, device);
  if (result != VK_SUCCESS)
    return result;
  *d = (device_slot){.key = key_of(*device), .device = *device, .get_device_proc_addr = next_device};
#define RESOLVE(name, extension, member, parameters, arguments)                \
  d->member = (PFN_##name)next_device(*device, #name);                         \
  if (!d->member && extension)                                                 \
    d->member = (PFN_##name)next_device(*device, extension);
  DEVICE_CALLS(RESOLVE)
  device_count++;
  return VK_SUCCESS;
}

static VKAPI_ATTR void VKAPI_CALL layer_vkDestroyDevice(VkDevice handle, const VkAllocationCallbacks *allocator) {
  device_slot *d = find_device(key_of(handle));
  PFN_vkDestroyDevice destroy = (PFN_vkDestroyDevice)d->get_device_proc_addr(handle, "vkDestroyDevice");
  memset(d, 0, sizeof(*d));
  destroy(handle, allocator);
}

// The layer's own function named wanted, by any name it goes by; NULL for a
// call it passes on.
static PFN_vkVoidFunction intercepted(const char *wanted) {
#define INTERCEPT(name, extension, member, parameters, arguments)              \
  if (!strcmp(wanted, #name) || (extension && !strcmp(wanted, extension)))     \
    return (PFN_vkVoidFunction)layer_##name;
  DEVICE_CALLS(INTERCEPT)
  INTERCEPT(vkCreateInstance, NULL, , , )
  INTERCEPT(vkDestroyInstance, NULL, , , )
  INTERCEPT(vkCreateDevice, NULL, , , )
  INTERCEPT(vkDestroyDevice, NULL, , , )
  return NULL;
}

EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL losslayer_GetDeviceProcAddr(VkDevice device, const char *name);

EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL losslayer_GetInstanceProcAddr(VkInstance instance, const char *name) {
  if (!strcmp(name, "vkGetInstanceProcAddr"))
    return (PFN_vkVoidFunction)losslayer_GetInstanceProcAddr;
  if (!strcmp(name, "vkGetDeviceProcAddr"))
    return (PFN_vkVoidFunction)losslayer_GetDeviceProcAddr;
  PFN_vkVoidFunction own = intercepted(name);
  if (own || instance == VK_NULL_HANDLE)
    return own;
  return find_instance(key_of(instance))->get_instance_proc_addr(instance, name);
}

EXPORT VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL losslayer_GetDeviceProcAddr(VkDevice device, const char *name) {
  if (!strcmp(name, "vkGetDeviceProcAddr"))
    return (PFN_vkVoidFunction)losslayer_GetDeviceProcAddr;
  PFN_vkVoidFunction own = intercepted(name);
  return own ? own : find_device(key_of(device))->get_device_proc_addr(device, name);
}

EXPORT VKAPI_ATTR VkResult VKAPI_CALL losslayer_NegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface *interface) {
  if (interface->loaderLayerInterfaceVersion > 2)
    interface->loaderLayerInterfaceVersion = 2;
  interface->pfnGetInstanceProcAddr = losslayer_GetInstanceProcAddr;
  interface->pfnGetDeviceProcAddr = losslayer_GetDeviceProcAddr;
  interface->pfnGetPhysicalDeviceProcAddr = NULL;
  return VK_SUCCESS;
}
