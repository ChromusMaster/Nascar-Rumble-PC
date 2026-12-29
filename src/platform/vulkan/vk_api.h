/* Vulkan without a link to its library: the loader (vulkan-1.dll,
 * libvulkan.so.1) comes with the driver of the graphics card and is opened at
 * run time, so a computer without it only loses this renderer. The types
 * come from Khronos' headers (CMake option NR_VULKAN). */
#ifndef NR_VK_API_H
#define NR_VK_API_H

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#define NR_VK_INSTANCE(X) \
    X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) X(GetPhysicalDeviceQueueFamilyProperties) \
    X(GetPhysicalDeviceMemoryProperties) X(EnumerateDeviceExtensionProperties) X(CreateDevice) X(GetDeviceProcAddr)
/* may be missing: a surface only with a window, the "2" ones only from 1.1 on */
#define NR_VK_INSTANCE_OPT(X) \
    X(DestroySurfaceKHR) X(GetPhysicalDeviceSurfaceSupportKHR) X(GetPhysicalDeviceSurfaceCapabilitiesKHR) X(GetPhysicalDeviceSurfaceFormatsKHR) \
    X(GetPhysicalDeviceSurfacePresentModesKHR) X(GetPhysicalDeviceFeatures2) X(GetPhysicalDeviceProperties2) \
    X(CreateDebugUtilsMessengerEXT) X(DestroyDebugUtilsMessengerEXT)
#define NR_VK_DEVICE(X) \
    X(DestroyDevice) X(GetDeviceQueue) X(QueueSubmit) X(QueueWaitIdle) X(DeviceWaitIdle) X(AllocateMemory) X(FreeMemory) X(MapMemory) \
    X(BindBufferMemory) X(BindImageMemory) X(GetBufferMemoryRequirements) X(GetImageMemoryRequirements) \
    X(CreateBuffer) X(DestroyBuffer) X(CreateImage) X(DestroyImage) X(CreateImageView) X(DestroyImageView) X(CreateSampler) X(DestroySampler) \
    X(CreateFence) X(DestroyFence) X(ResetFences) X(WaitForFences) X(CreateSemaphore) X(DestroySemaphore) \
    X(CreateQueryPool) X(DestroyQueryPool) X(GetQueryPoolResults) \
    X(CreateShaderModule) X(DestroyShaderModule) X(CreateGraphicsPipelines) X(DestroyPipeline) X(CreatePipelineLayout) X(DestroyPipelineLayout) \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool) X(ResetDescriptorPool) \
    X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(CreateFramebuffer) X(DestroyFramebuffer) X(CreateRenderPass) X(DestroyRenderPass) \
    X(CreateCommandPool) X(DestroyCommandPool) X(ResetCommandPool) X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) \
    X(CmdBindPipeline) X(CmdSetViewport) X(CmdSetScissor) X(CmdSetBlendConstants) X(CmdBindDescriptorSets) X(CmdBindVertexBuffers) X(CmdDraw) \
    X(CmdCopyImage) X(CmdBlitImage) X(CmdCopyBufferToImage) X(CmdCopyImageToBuffer) X(CmdClearColorImage) X(CmdClearDepthStencilImage) X(CmdResolveImage) \
    X(CmdPipelineBarrier) X(CmdResetQueryPool) X(CmdWriteTimestamp) X(CmdBeginRenderPass) X(CmdEndRenderPass)
#define NR_VK_DEVICE_OPT(X) \
    X(CreateSwapchainKHR) X(DestroySwapchainKHR) X(GetSwapchainImagesKHR) X(AcquireNextImageKHR) X(QueuePresentKHR) X(GetBufferDeviceAddress) \
    X(CreateAccelerationStructureKHR) X(DestroyAccelerationStructureKHR) X(GetAccelerationStructureBuildSizesKHR) \
    X(GetAccelerationStructureDeviceAddressKHR) X(CmdBuildAccelerationStructuresKHR)

typedef struct {
#define NR_VK_DECL(n) PFN_vk##n n;
    PFN_vkGetInstanceProcAddr GetInstanceProcAddr;
    NR_VK_INSTANCE(NR_VK_DECL)
    NR_VK_INSTANCE_OPT(NR_VK_DECL)
    NR_VK_DEVICE(NR_VK_DECL)
    NR_VK_DEVICE_OPT(NR_VK_DECL)
#undef NR_VK_DECL
} nr_vk_api;

#endif
