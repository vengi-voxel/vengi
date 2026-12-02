#ifndef _flextvk_h_
#define _flextvk_h_
/*
    This file was generated using https://github.com/mosra/flextgl:

        path/to/flextGLgen.py -T vulkan-dynamic -D /home/mgerhardy/dev/oss/vengi/src/modules/video/vk profiles/vulkan.txt

    Do not edit directly, modify the template or profile and regenerate.
*/

#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>

#ifdef __cplusplus
extern "C" {
#endif

#ifndef VKAPI
#define VKAPI extern
#endif

/* The following function pointers are loaded globally by calling flextVkInit() */

typedef VkResult (VKAPI_PTR PFNVKCREATEINSTANCE_PROC (const VkInstanceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkInstance* pInstance));
typedef VkResult (VKAPI_PTR PFNVKENUMERATEINSTANCEEXTENSIONPROPERTIES_PROC (const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties));
typedef VkResult (VKAPI_PTR PFNVKENUMERATEINSTANCELAYERPROPERTIES_PROC (uint32_t* pPropertyCount, VkLayerProperties* pProperties));
typedef PFN_vkVoidFunction (VKAPI_PTR PFNVKGETINSTANCEPROCADDR_PROC (VkInstance instance, const char* pName));

VKAPI PFNVKCREATEINSTANCE_PROC* flextvkCreateInstance;
VKAPI PFNVKENUMERATEINSTANCEEXTENSIONPROPERTIES_PROC* flextvkEnumerateInstanceExtensionProperties;
VKAPI PFNVKENUMERATEINSTANCELAYERPROPERTIES_PROC* flextvkEnumerateInstanceLayerProperties;
VKAPI PFNVKGETINSTANCEPROCADDR_PROC* flextvkGetInstanceProcAddr;

#define vkCreateInstance flextvkCreateInstance
#define vkEnumerateInstanceExtensionProperties flextvkEnumerateInstanceExtensionProperties
#define vkEnumerateInstanceLayerProperties flextvkEnumerateInstanceLayerProperties
#define vkGetInstanceProcAddr flextvkGetInstanceProcAddr






























/* Function pointers */


/* VK_BASE_VERSION_1_0 */

typedef VkResult (VKAPI_PTR PFNVKALLOCATECOMMANDBUFFERS_PROC (VkDevice device, const VkCommandBufferAllocateInfo* pAllocateInfo, VkCommandBuffer* pCommandBuffers));
typedef VkResult (VKAPI_PTR PFNVKALLOCATEMEMORY_PROC (VkDevice device, const VkMemoryAllocateInfo* pAllocateInfo, const VkAllocationCallbacks* pAllocator, VkDeviceMemory* pMemory));
typedef VkResult (VKAPI_PTR PFNVKBEGINCOMMANDBUFFER_PROC (VkCommandBuffer commandBuffer, const VkCommandBufferBeginInfo* pBeginInfo));
typedef VkResult (VKAPI_PTR PFNVKBINDBUFFERMEMORY_PROC (VkDevice device, VkBuffer buffer, VkDeviceMemory memory, VkDeviceSize memoryOffset));
typedef VkResult (VKAPI_PTR PFNVKBINDIMAGEMEMORY_PROC (VkDevice device, VkImage image, VkDeviceMemory memory, VkDeviceSize memoryOffset));
typedef void (VKAPI_PTR PFNVKCMDBEGINQUERY_PROC (VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query, VkQueryControlFlags flags));
typedef void (VKAPI_PTR PFNVKCMDCOPYBUFFER_PROC (VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferCopy* pRegions));
typedef void (VKAPI_PTR PFNVKCMDCOPYBUFFERTOIMAGE_PROC (VkCommandBuffer commandBuffer, VkBuffer srcBuffer, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkBufferImageCopy* pRegions));
typedef void (VKAPI_PTR PFNVKCMDCOPYIMAGE_PROC (VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageCopy* pRegions));
typedef void (VKAPI_PTR PFNVKCMDCOPYIMAGETOBUFFER_PROC (VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkBuffer dstBuffer, uint32_t regionCount, const VkBufferImageCopy* pRegions));
typedef void (VKAPI_PTR PFNVKCMDCOPYQUERYPOOLRESULTS_PROC (VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize stride, VkQueryResultFlags flags));
typedef void (VKAPI_PTR PFNVKCMDENDQUERY_PROC (VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t query));
typedef void (VKAPI_PTR PFNVKCMDEXECUTECOMMANDS_PROC (VkCommandBuffer commandBuffer, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers));
typedef void (VKAPI_PTR PFNVKCMDFILLBUFFER_PROC (VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize size, uint32_t data));
typedef void (VKAPI_PTR PFNVKCMDPIPELINEBARRIER_PROC (VkCommandBuffer commandBuffer, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, VkDependencyFlags dependencyFlags, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers));
typedef void (VKAPI_PTR PFNVKCMDRESETQUERYPOOL_PROC (VkCommandBuffer commandBuffer, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount));
typedef void (VKAPI_PTR PFNVKCMDUPDATEBUFFER_PROC (VkCommandBuffer commandBuffer, VkBuffer dstBuffer, VkDeviceSize dstOffset, VkDeviceSize dataSize, const void* pData));
typedef void (VKAPI_PTR PFNVKCMDWRITETIMESTAMP_PROC (VkCommandBuffer commandBuffer, VkPipelineStageFlagBits pipelineStage, VkQueryPool queryPool, uint32_t query));
typedef VkResult (VKAPI_PTR PFNVKCREATEBUFFER_PROC (VkDevice device, const VkBufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBuffer* pBuffer));
typedef VkResult (VKAPI_PTR PFNVKCREATECOMMANDPOOL_PROC (VkDevice device, const VkCommandPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkCommandPool* pCommandPool));
typedef VkResult (VKAPI_PTR PFNVKCREATEDEVICE_PROC (VkPhysicalDevice physicalDevice, const VkDeviceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDevice* pDevice));
typedef VkResult (VKAPI_PTR PFNVKCREATEFENCE_PROC (VkDevice device, const VkFenceCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFence* pFence));
typedef VkResult (VKAPI_PTR PFNVKCREATEIMAGE_PROC (VkDevice device, const VkImageCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImage* pImage));
typedef VkResult (VKAPI_PTR PFNVKCREATEIMAGEVIEW_PROC (VkDevice device, const VkImageViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkImageView* pView));
typedef VkResult (VKAPI_PTR PFNVKCREATEQUERYPOOL_PROC (VkDevice device, const VkQueryPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkQueryPool* pQueryPool));
typedef VkResult (VKAPI_PTR PFNVKCREATESEMAPHORE_PROC (VkDevice device, const VkSemaphoreCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSemaphore* pSemaphore));
typedef void (VKAPI_PTR PFNVKDESTROYBUFFER_PROC (VkDevice device, VkBuffer buffer, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYCOMMANDPOOL_PROC (VkDevice device, VkCommandPool commandPool, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYDEVICE_PROC (VkDevice device, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYFENCE_PROC (VkDevice device, VkFence fence, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYIMAGE_PROC (VkDevice device, VkImage image, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYIMAGEVIEW_PROC (VkDevice device, VkImageView imageView, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYINSTANCE_PROC (VkInstance instance, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYQUERYPOOL_PROC (VkDevice device, VkQueryPool queryPool, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYSEMAPHORE_PROC (VkDevice device, VkSemaphore semaphore, const VkAllocationCallbacks* pAllocator));
typedef VkResult (VKAPI_PTR PFNVKDEVICEWAITIDLE_PROC (VkDevice device));
typedef VkResult (VKAPI_PTR PFNVKENDCOMMANDBUFFER_PROC (VkCommandBuffer commandBuffer));
typedef VkResult (VKAPI_PTR PFNVKENUMERATEDEVICEEXTENSIONPROPERTIES_PROC (VkPhysicalDevice physicalDevice, const char* pLayerName, uint32_t* pPropertyCount, VkExtensionProperties* pProperties));
typedef VkResult (VKAPI_PTR PFNVKENUMERATEDEVICELAYERPROPERTIES_PROC (VkPhysicalDevice physicalDevice, uint32_t* pPropertyCount, VkLayerProperties* pProperties));
typedef VkResult (VKAPI_PTR PFNVKENUMERATEPHYSICALDEVICES_PROC (VkInstance instance, uint32_t* pPhysicalDeviceCount, VkPhysicalDevice* pPhysicalDevices));
typedef VkResult (VKAPI_PTR PFNVKFLUSHMAPPEDMEMORYRANGES_PROC (VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges));
typedef void (VKAPI_PTR PFNVKFREECOMMANDBUFFERS_PROC (VkDevice device, VkCommandPool commandPool, uint32_t commandBufferCount, const VkCommandBuffer* pCommandBuffers));
typedef void (VKAPI_PTR PFNVKFREEMEMORY_PROC (VkDevice device, VkDeviceMemory memory, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKGETBUFFERMEMORYREQUIREMENTS_PROC (VkDevice device, VkBuffer buffer, VkMemoryRequirements* pMemoryRequirements));
typedef void (VKAPI_PTR PFNVKGETDEVICEMEMORYCOMMITMENT_PROC (VkDevice device, VkDeviceMemory memory, VkDeviceSize* pCommittedMemoryInBytes));
typedef PFN_vkVoidFunction (VKAPI_PTR PFNVKGETDEVICEPROCADDR_PROC (VkDevice device, const char* pName));
typedef void (VKAPI_PTR PFNVKGETDEVICEQUEUE_PROC (VkDevice device, uint32_t queueFamilyIndex, uint32_t queueIndex, VkQueue* pQueue));
typedef VkResult (VKAPI_PTR PFNVKGETFENCESTATUS_PROC (VkDevice device, VkFence fence));
typedef void (VKAPI_PTR PFNVKGETIMAGEMEMORYREQUIREMENTS_PROC (VkDevice device, VkImage image, VkMemoryRequirements* pMemoryRequirements));
typedef void (VKAPI_PTR PFNVKGETIMAGESPARSEMEMORYREQUIREMENTS_PROC (VkDevice device, VkImage image, uint32_t* pSparseMemoryRequirementCount, VkSparseImageMemoryRequirements* pSparseMemoryRequirements));
typedef void (VKAPI_PTR PFNVKGETIMAGESUBRESOURCELAYOUT_PROC (VkDevice device, VkImage image, const VkImageSubresource* pSubresource, VkSubresourceLayout* pLayout));
typedef void (VKAPI_PTR PFNVKGETPHYSICALDEVICEFEATURES_PROC (VkPhysicalDevice physicalDevice, VkPhysicalDeviceFeatures* pFeatures));
typedef void (VKAPI_PTR PFNVKGETPHYSICALDEVICEFORMATPROPERTIES_PROC (VkPhysicalDevice physicalDevice, VkFormat format, VkFormatProperties* pFormatProperties));
typedef VkResult (VKAPI_PTR PFNVKGETPHYSICALDEVICEIMAGEFORMATPROPERTIES_PROC (VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkImageTiling tiling, VkImageUsageFlags usage, VkImageCreateFlags flags, VkImageFormatProperties* pImageFormatProperties));
typedef void (VKAPI_PTR PFNVKGETPHYSICALDEVICEMEMORYPROPERTIES_PROC (VkPhysicalDevice physicalDevice, VkPhysicalDeviceMemoryProperties* pMemoryProperties));
typedef void (VKAPI_PTR PFNVKGETPHYSICALDEVICEPROPERTIES_PROC (VkPhysicalDevice physicalDevice, VkPhysicalDeviceProperties* pProperties));
typedef void (VKAPI_PTR PFNVKGETPHYSICALDEVICEQUEUEFAMILYPROPERTIES_PROC (VkPhysicalDevice physicalDevice, uint32_t* pQueueFamilyPropertyCount, VkQueueFamilyProperties* pQueueFamilyProperties));
typedef void (VKAPI_PTR PFNVKGETPHYSICALDEVICESPARSEIMAGEFORMATPROPERTIES_PROC (VkPhysicalDevice physicalDevice, VkFormat format, VkImageType type, VkSampleCountFlagBits samples, VkImageUsageFlags usage, VkImageTiling tiling, uint32_t* pPropertyCount, VkSparseImageFormatProperties* pProperties));
typedef VkResult (VKAPI_PTR PFNVKGETQUERYPOOLRESULTS_PROC (VkDevice device, VkQueryPool queryPool, uint32_t firstQuery, uint32_t queryCount, size_t dataSize, void* pData, VkDeviceSize stride, VkQueryResultFlags flags));
typedef VkResult (VKAPI_PTR PFNVKINVALIDATEMAPPEDMEMORYRANGES_PROC (VkDevice device, uint32_t memoryRangeCount, const VkMappedMemoryRange* pMemoryRanges));
typedef VkResult (VKAPI_PTR PFNVKMAPMEMORY_PROC (VkDevice device, VkDeviceMemory memory, VkDeviceSize offset, VkDeviceSize size, VkMemoryMapFlags flags, void** ppData));
typedef VkResult (VKAPI_PTR PFNVKQUEUEBINDSPARSE_PROC (VkQueue queue, uint32_t bindInfoCount, const VkBindSparseInfo* pBindInfo, VkFence fence));
typedef VkResult (VKAPI_PTR PFNVKQUEUESUBMIT_PROC (VkQueue queue, uint32_t submitCount, const VkSubmitInfo* pSubmits, VkFence fence));
typedef VkResult (VKAPI_PTR PFNVKQUEUEWAITIDLE_PROC (VkQueue queue));
typedef VkResult (VKAPI_PTR PFNVKRESETCOMMANDBUFFER_PROC (VkCommandBuffer commandBuffer, VkCommandBufferResetFlags flags));
typedef VkResult (VKAPI_PTR PFNVKRESETCOMMANDPOOL_PROC (VkDevice device, VkCommandPool commandPool, VkCommandPoolResetFlags flags));
typedef VkResult (VKAPI_PTR PFNVKRESETFENCES_PROC (VkDevice device, uint32_t fenceCount, const VkFence* pFences));
typedef void (VKAPI_PTR PFNVKUNMAPMEMORY_PROC (VkDevice device, VkDeviceMemory memory));
typedef VkResult (VKAPI_PTR PFNVKWAITFORFENCES_PROC (VkDevice device, uint32_t fenceCount, const VkFence* pFences, VkBool32 waitAll, uint64_t timeout));

VKAPI PFNVKALLOCATECOMMANDBUFFERS_PROC* flextvkAllocateCommandBuffers;
VKAPI PFNVKALLOCATEMEMORY_PROC* flextvkAllocateMemory;
VKAPI PFNVKBEGINCOMMANDBUFFER_PROC* flextvkBeginCommandBuffer;
VKAPI PFNVKBINDBUFFERMEMORY_PROC* flextvkBindBufferMemory;
VKAPI PFNVKBINDIMAGEMEMORY_PROC* flextvkBindImageMemory;
VKAPI PFNVKCMDBEGINQUERY_PROC* flextvkCmdBeginQuery;
VKAPI PFNVKCMDCOPYBUFFER_PROC* flextvkCmdCopyBuffer;
VKAPI PFNVKCMDCOPYBUFFERTOIMAGE_PROC* flextvkCmdCopyBufferToImage;
VKAPI PFNVKCMDCOPYIMAGE_PROC* flextvkCmdCopyImage;
VKAPI PFNVKCMDCOPYIMAGETOBUFFER_PROC* flextvkCmdCopyImageToBuffer;
VKAPI PFNVKCMDCOPYQUERYPOOLRESULTS_PROC* flextvkCmdCopyQueryPoolResults;
VKAPI PFNVKCMDENDQUERY_PROC* flextvkCmdEndQuery;
VKAPI PFNVKCMDEXECUTECOMMANDS_PROC* flextvkCmdExecuteCommands;
VKAPI PFNVKCMDFILLBUFFER_PROC* flextvkCmdFillBuffer;
VKAPI PFNVKCMDPIPELINEBARRIER_PROC* flextvkCmdPipelineBarrier;
VKAPI PFNVKCMDRESETQUERYPOOL_PROC* flextvkCmdResetQueryPool;
VKAPI PFNVKCMDUPDATEBUFFER_PROC* flextvkCmdUpdateBuffer;
VKAPI PFNVKCMDWRITETIMESTAMP_PROC* flextvkCmdWriteTimestamp;
VKAPI PFNVKCREATEBUFFER_PROC* flextvkCreateBuffer;
VKAPI PFNVKCREATECOMMANDPOOL_PROC* flextvkCreateCommandPool;
VKAPI PFNVKCREATEDEVICE_PROC* flextvkCreateDevice;
VKAPI PFNVKCREATEFENCE_PROC* flextvkCreateFence;
VKAPI PFNVKCREATEIMAGE_PROC* flextvkCreateImage;
VKAPI PFNVKCREATEIMAGEVIEW_PROC* flextvkCreateImageView;
VKAPI PFNVKCREATEQUERYPOOL_PROC* flextvkCreateQueryPool;
VKAPI PFNVKCREATESEMAPHORE_PROC* flextvkCreateSemaphore;
VKAPI PFNVKDESTROYBUFFER_PROC* flextvkDestroyBuffer;
VKAPI PFNVKDESTROYCOMMANDPOOL_PROC* flextvkDestroyCommandPool;
VKAPI PFNVKDESTROYDEVICE_PROC* flextvkDestroyDevice;
VKAPI PFNVKDESTROYFENCE_PROC* flextvkDestroyFence;
VKAPI PFNVKDESTROYIMAGE_PROC* flextvkDestroyImage;
VKAPI PFNVKDESTROYIMAGEVIEW_PROC* flextvkDestroyImageView;
VKAPI PFNVKDESTROYINSTANCE_PROC* flextvkDestroyInstance;
VKAPI PFNVKDESTROYQUERYPOOL_PROC* flextvkDestroyQueryPool;
VKAPI PFNVKDESTROYSEMAPHORE_PROC* flextvkDestroySemaphore;
VKAPI PFNVKDEVICEWAITIDLE_PROC* flextvkDeviceWaitIdle;
VKAPI PFNVKENDCOMMANDBUFFER_PROC* flextvkEndCommandBuffer;
VKAPI PFNVKENUMERATEDEVICEEXTENSIONPROPERTIES_PROC* flextvkEnumerateDeviceExtensionProperties;
VKAPI PFNVKENUMERATEDEVICELAYERPROPERTIES_PROC* flextvkEnumerateDeviceLayerProperties;
VKAPI PFNVKENUMERATEPHYSICALDEVICES_PROC* flextvkEnumeratePhysicalDevices;
VKAPI PFNVKFLUSHMAPPEDMEMORYRANGES_PROC* flextvkFlushMappedMemoryRanges;
VKAPI PFNVKFREECOMMANDBUFFERS_PROC* flextvkFreeCommandBuffers;
VKAPI PFNVKFREEMEMORY_PROC* flextvkFreeMemory;
VKAPI PFNVKGETBUFFERMEMORYREQUIREMENTS_PROC* flextvkGetBufferMemoryRequirements;
VKAPI PFNVKGETDEVICEMEMORYCOMMITMENT_PROC* flextvkGetDeviceMemoryCommitment;
VKAPI PFNVKGETDEVICEPROCADDR_PROC* flextvkGetDeviceProcAddr;
VKAPI PFNVKGETDEVICEQUEUE_PROC* flextvkGetDeviceQueue;
VKAPI PFNVKGETFENCESTATUS_PROC* flextvkGetFenceStatus;
VKAPI PFNVKGETIMAGEMEMORYREQUIREMENTS_PROC* flextvkGetImageMemoryRequirements;
VKAPI PFNVKGETIMAGESPARSEMEMORYREQUIREMENTS_PROC* flextvkGetImageSparseMemoryRequirements;
VKAPI PFNVKGETIMAGESUBRESOURCELAYOUT_PROC* flextvkGetImageSubresourceLayout;
VKAPI PFNVKGETPHYSICALDEVICEFEATURES_PROC* flextvkGetPhysicalDeviceFeatures;
VKAPI PFNVKGETPHYSICALDEVICEFORMATPROPERTIES_PROC* flextvkGetPhysicalDeviceFormatProperties;
VKAPI PFNVKGETPHYSICALDEVICEIMAGEFORMATPROPERTIES_PROC* flextvkGetPhysicalDeviceImageFormatProperties;
VKAPI PFNVKGETPHYSICALDEVICEMEMORYPROPERTIES_PROC* flextvkGetPhysicalDeviceMemoryProperties;
VKAPI PFNVKGETPHYSICALDEVICEPROPERTIES_PROC* flextvkGetPhysicalDeviceProperties;
VKAPI PFNVKGETPHYSICALDEVICEQUEUEFAMILYPROPERTIES_PROC* flextvkGetPhysicalDeviceQueueFamilyProperties;
VKAPI PFNVKGETPHYSICALDEVICESPARSEIMAGEFORMATPROPERTIES_PROC* flextvkGetPhysicalDeviceSparseImageFormatProperties;
VKAPI PFNVKGETQUERYPOOLRESULTS_PROC* flextvkGetQueryPoolResults;
VKAPI PFNVKINVALIDATEMAPPEDMEMORYRANGES_PROC* flextvkInvalidateMappedMemoryRanges;
VKAPI PFNVKMAPMEMORY_PROC* flextvkMapMemory;
VKAPI PFNVKQUEUEBINDSPARSE_PROC* flextvkQueueBindSparse;
VKAPI PFNVKQUEUESUBMIT_PROC* flextvkQueueSubmit;
VKAPI PFNVKQUEUEWAITIDLE_PROC* flextvkQueueWaitIdle;
VKAPI PFNVKRESETCOMMANDBUFFER_PROC* flextvkResetCommandBuffer;
VKAPI PFNVKRESETCOMMANDPOOL_PROC* flextvkResetCommandPool;
VKAPI PFNVKRESETFENCES_PROC* flextvkResetFences;
VKAPI PFNVKUNMAPMEMORY_PROC* flextvkUnmapMemory;
VKAPI PFNVKWAITFORFENCES_PROC* flextvkWaitForFences;

#define vkAllocateCommandBuffers flextvkAllocateCommandBuffers
#define vkAllocateMemory flextvkAllocateMemory
#define vkBeginCommandBuffer flextvkBeginCommandBuffer
#define vkBindBufferMemory flextvkBindBufferMemory
#define vkBindImageMemory flextvkBindImageMemory
#define vkCmdBeginQuery flextvkCmdBeginQuery
#define vkCmdCopyBuffer flextvkCmdCopyBuffer
#define vkCmdCopyBufferToImage flextvkCmdCopyBufferToImage
#define vkCmdCopyImage flextvkCmdCopyImage
#define vkCmdCopyImageToBuffer flextvkCmdCopyImageToBuffer
#define vkCmdCopyQueryPoolResults flextvkCmdCopyQueryPoolResults
#define vkCmdEndQuery flextvkCmdEndQuery
#define vkCmdExecuteCommands flextvkCmdExecuteCommands
#define vkCmdFillBuffer flextvkCmdFillBuffer
#define vkCmdPipelineBarrier flextvkCmdPipelineBarrier
#define vkCmdResetQueryPool flextvkCmdResetQueryPool
#define vkCmdUpdateBuffer flextvkCmdUpdateBuffer
#define vkCmdWriteTimestamp flextvkCmdWriteTimestamp
#define vkCreateBuffer flextvkCreateBuffer
#define vkCreateCommandPool flextvkCreateCommandPool
#define vkCreateDevice flextvkCreateDevice
#define vkCreateFence flextvkCreateFence
#define vkCreateImage flextvkCreateImage
#define vkCreateImageView flextvkCreateImageView
#define vkCreateQueryPool flextvkCreateQueryPool
#define vkCreateSemaphore flextvkCreateSemaphore
#define vkDestroyBuffer flextvkDestroyBuffer
#define vkDestroyCommandPool flextvkDestroyCommandPool
#define vkDestroyDevice flextvkDestroyDevice
#define vkDestroyFence flextvkDestroyFence
#define vkDestroyImage flextvkDestroyImage
#define vkDestroyImageView flextvkDestroyImageView
#define vkDestroyInstance flextvkDestroyInstance
#define vkDestroyQueryPool flextvkDestroyQueryPool
#define vkDestroySemaphore flextvkDestroySemaphore
#define vkDeviceWaitIdle flextvkDeviceWaitIdle
#define vkEndCommandBuffer flextvkEndCommandBuffer
#define vkEnumerateDeviceExtensionProperties flextvkEnumerateDeviceExtensionProperties
#define vkEnumerateDeviceLayerProperties flextvkEnumerateDeviceLayerProperties
#define vkEnumeratePhysicalDevices flextvkEnumeratePhysicalDevices
#define vkFlushMappedMemoryRanges flextvkFlushMappedMemoryRanges
#define vkFreeCommandBuffers flextvkFreeCommandBuffers
#define vkFreeMemory flextvkFreeMemory
#define vkGetBufferMemoryRequirements flextvkGetBufferMemoryRequirements
#define vkGetDeviceMemoryCommitment flextvkGetDeviceMemoryCommitment
#define vkGetDeviceProcAddr flextvkGetDeviceProcAddr
#define vkGetDeviceQueue flextvkGetDeviceQueue
#define vkGetFenceStatus flextvkGetFenceStatus
#define vkGetImageMemoryRequirements flextvkGetImageMemoryRequirements
#define vkGetImageSparseMemoryRequirements flextvkGetImageSparseMemoryRequirements
#define vkGetImageSubresourceLayout flextvkGetImageSubresourceLayout
#define vkGetPhysicalDeviceFeatures flextvkGetPhysicalDeviceFeatures
#define vkGetPhysicalDeviceFormatProperties flextvkGetPhysicalDeviceFormatProperties
#define vkGetPhysicalDeviceImageFormatProperties flextvkGetPhysicalDeviceImageFormatProperties
#define vkGetPhysicalDeviceMemoryProperties flextvkGetPhysicalDeviceMemoryProperties
#define vkGetPhysicalDeviceProperties flextvkGetPhysicalDeviceProperties
#define vkGetPhysicalDeviceQueueFamilyProperties flextvkGetPhysicalDeviceQueueFamilyProperties
#define vkGetPhysicalDeviceSparseImageFormatProperties flextvkGetPhysicalDeviceSparseImageFormatProperties
#define vkGetQueryPoolResults flextvkGetQueryPoolResults
#define vkInvalidateMappedMemoryRanges flextvkInvalidateMappedMemoryRanges
#define vkMapMemory flextvkMapMemory
#define vkQueueBindSparse flextvkQueueBindSparse
#define vkQueueSubmit flextvkQueueSubmit
#define vkQueueWaitIdle flextvkQueueWaitIdle
#define vkResetCommandBuffer flextvkResetCommandBuffer
#define vkResetCommandPool flextvkResetCommandPool
#define vkResetFences flextvkResetFences
#define vkUnmapMemory flextvkUnmapMemory
#define vkWaitForFences flextvkWaitForFences


/* VK_COMPUTE_VERSION_1_0 */

typedef VkResult (VKAPI_PTR PFNVKALLOCATEDESCRIPTORSETS_PROC (VkDevice device, const VkDescriptorSetAllocateInfo* pAllocateInfo, VkDescriptorSet* pDescriptorSets));
typedef void (VKAPI_PTR PFNVKCMDBINDDESCRIPTORSETS_PROC (VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipelineLayout layout, uint32_t firstSet, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets, uint32_t dynamicOffsetCount, const uint32_t* pDynamicOffsets));
typedef void (VKAPI_PTR PFNVKCMDBINDPIPELINE_PROC (VkCommandBuffer commandBuffer, VkPipelineBindPoint pipelineBindPoint, VkPipeline pipeline));
typedef void (VKAPI_PTR PFNVKCMDCLEARCOLORIMAGE_PROC (VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearColorValue* pColor, uint32_t rangeCount, const VkImageSubresourceRange* pRanges));
typedef void (VKAPI_PTR PFNVKCMDDISPATCH_PROC (VkCommandBuffer commandBuffer, uint32_t groupCountX, uint32_t groupCountY, uint32_t groupCountZ));
typedef void (VKAPI_PTR PFNVKCMDDISPATCHINDIRECT_PROC (VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset));
typedef void (VKAPI_PTR PFNVKCMDPUSHCONSTANTS_PROC (VkCommandBuffer commandBuffer, VkPipelineLayout layout, VkShaderStageFlags stageFlags, uint32_t offset, uint32_t size, const void* pValues));
typedef void (VKAPI_PTR PFNVKCMDRESETEVENT_PROC (VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask));
typedef void (VKAPI_PTR PFNVKCMDSETEVENT_PROC (VkCommandBuffer commandBuffer, VkEvent event, VkPipelineStageFlags stageMask));
typedef void (VKAPI_PTR PFNVKCMDWAITEVENTS_PROC (VkCommandBuffer commandBuffer, uint32_t eventCount, const VkEvent* pEvents, VkPipelineStageFlags srcStageMask, VkPipelineStageFlags dstStageMask, uint32_t memoryBarrierCount, const VkMemoryBarrier* pMemoryBarriers, uint32_t bufferMemoryBarrierCount, const VkBufferMemoryBarrier* pBufferMemoryBarriers, uint32_t imageMemoryBarrierCount, const VkImageMemoryBarrier* pImageMemoryBarriers));
typedef VkResult (VKAPI_PTR PFNVKCREATEBUFFERVIEW_PROC (VkDevice device, const VkBufferViewCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkBufferView* pView));
typedef VkResult (VKAPI_PTR PFNVKCREATECOMPUTEPIPELINES_PROC (VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkComputePipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines));
typedef VkResult (VKAPI_PTR PFNVKCREATEDESCRIPTORPOOL_PROC (VkDevice device, const VkDescriptorPoolCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorPool* pDescriptorPool));
typedef VkResult (VKAPI_PTR PFNVKCREATEDESCRIPTORSETLAYOUT_PROC (VkDevice device, const VkDescriptorSetLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDescriptorSetLayout* pSetLayout));
typedef VkResult (VKAPI_PTR PFNVKCREATEEVENT_PROC (VkDevice device, const VkEventCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkEvent* pEvent));
typedef VkResult (VKAPI_PTR PFNVKCREATEPIPELINECACHE_PROC (VkDevice device, const VkPipelineCacheCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineCache* pPipelineCache));
typedef VkResult (VKAPI_PTR PFNVKCREATEPIPELINELAYOUT_PROC (VkDevice device, const VkPipelineLayoutCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkPipelineLayout* pPipelineLayout));
typedef VkResult (VKAPI_PTR PFNVKCREATESAMPLER_PROC (VkDevice device, const VkSamplerCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSampler* pSampler));
typedef VkResult (VKAPI_PTR PFNVKCREATESHADERMODULE_PROC (VkDevice device, const VkShaderModuleCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkShaderModule* pShaderModule));
typedef void (VKAPI_PTR PFNVKDESTROYBUFFERVIEW_PROC (VkDevice device, VkBufferView bufferView, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYDESCRIPTORPOOL_PROC (VkDevice device, VkDescriptorPool descriptorPool, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYDESCRIPTORSETLAYOUT_PROC (VkDevice device, VkDescriptorSetLayout descriptorSetLayout, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYEVENT_PROC (VkDevice device, VkEvent event, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYPIPELINE_PROC (VkDevice device, VkPipeline pipeline, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYPIPELINECACHE_PROC (VkDevice device, VkPipelineCache pipelineCache, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYPIPELINELAYOUT_PROC (VkDevice device, VkPipelineLayout pipelineLayout, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYSAMPLER_PROC (VkDevice device, VkSampler sampler, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYSHADERMODULE_PROC (VkDevice device, VkShaderModule shaderModule, const VkAllocationCallbacks* pAllocator));
typedef VkResult (VKAPI_PTR PFNVKFREEDESCRIPTORSETS_PROC (VkDevice device, VkDescriptorPool descriptorPool, uint32_t descriptorSetCount, const VkDescriptorSet* pDescriptorSets));
typedef VkResult (VKAPI_PTR PFNVKGETEVENTSTATUS_PROC (VkDevice device, VkEvent event));
typedef VkResult (VKAPI_PTR PFNVKGETPIPELINECACHEDATA_PROC (VkDevice device, VkPipelineCache pipelineCache, size_t* pDataSize, void* pData));
typedef VkResult (VKAPI_PTR PFNVKMERGEPIPELINECACHES_PROC (VkDevice device, VkPipelineCache dstCache, uint32_t srcCacheCount, const VkPipelineCache* pSrcCaches));
typedef VkResult (VKAPI_PTR PFNVKRESETDESCRIPTORPOOL_PROC (VkDevice device, VkDescriptorPool descriptorPool, VkDescriptorPoolResetFlags flags));
typedef VkResult (VKAPI_PTR PFNVKRESETEVENT_PROC (VkDevice device, VkEvent event));
typedef VkResult (VKAPI_PTR PFNVKSETEVENT_PROC (VkDevice device, VkEvent event));
typedef void (VKAPI_PTR PFNVKUPDATEDESCRIPTORSETS_PROC (VkDevice device, uint32_t descriptorWriteCount, const VkWriteDescriptorSet* pDescriptorWrites, uint32_t descriptorCopyCount, const VkCopyDescriptorSet* pDescriptorCopies));

VKAPI PFNVKALLOCATEDESCRIPTORSETS_PROC* flextvkAllocateDescriptorSets;
VKAPI PFNVKCMDBINDDESCRIPTORSETS_PROC* flextvkCmdBindDescriptorSets;
VKAPI PFNVKCMDBINDPIPELINE_PROC* flextvkCmdBindPipeline;
VKAPI PFNVKCMDCLEARCOLORIMAGE_PROC* flextvkCmdClearColorImage;
VKAPI PFNVKCMDDISPATCH_PROC* flextvkCmdDispatch;
VKAPI PFNVKCMDDISPATCHINDIRECT_PROC* flextvkCmdDispatchIndirect;
VKAPI PFNVKCMDPUSHCONSTANTS_PROC* flextvkCmdPushConstants;
VKAPI PFNVKCMDRESETEVENT_PROC* flextvkCmdResetEvent;
VKAPI PFNVKCMDSETEVENT_PROC* flextvkCmdSetEvent;
VKAPI PFNVKCMDWAITEVENTS_PROC* flextvkCmdWaitEvents;
VKAPI PFNVKCREATEBUFFERVIEW_PROC* flextvkCreateBufferView;
VKAPI PFNVKCREATECOMPUTEPIPELINES_PROC* flextvkCreateComputePipelines;
VKAPI PFNVKCREATEDESCRIPTORPOOL_PROC* flextvkCreateDescriptorPool;
VKAPI PFNVKCREATEDESCRIPTORSETLAYOUT_PROC* flextvkCreateDescriptorSetLayout;
VKAPI PFNVKCREATEEVENT_PROC* flextvkCreateEvent;
VKAPI PFNVKCREATEPIPELINECACHE_PROC* flextvkCreatePipelineCache;
VKAPI PFNVKCREATEPIPELINELAYOUT_PROC* flextvkCreatePipelineLayout;
VKAPI PFNVKCREATESAMPLER_PROC* flextvkCreateSampler;
VKAPI PFNVKCREATESHADERMODULE_PROC* flextvkCreateShaderModule;
VKAPI PFNVKDESTROYBUFFERVIEW_PROC* flextvkDestroyBufferView;
VKAPI PFNVKDESTROYDESCRIPTORPOOL_PROC* flextvkDestroyDescriptorPool;
VKAPI PFNVKDESTROYDESCRIPTORSETLAYOUT_PROC* flextvkDestroyDescriptorSetLayout;
VKAPI PFNVKDESTROYEVENT_PROC* flextvkDestroyEvent;
VKAPI PFNVKDESTROYPIPELINE_PROC* flextvkDestroyPipeline;
VKAPI PFNVKDESTROYPIPELINECACHE_PROC* flextvkDestroyPipelineCache;
VKAPI PFNVKDESTROYPIPELINELAYOUT_PROC* flextvkDestroyPipelineLayout;
VKAPI PFNVKDESTROYSAMPLER_PROC* flextvkDestroySampler;
VKAPI PFNVKDESTROYSHADERMODULE_PROC* flextvkDestroyShaderModule;
VKAPI PFNVKFREEDESCRIPTORSETS_PROC* flextvkFreeDescriptorSets;
VKAPI PFNVKGETEVENTSTATUS_PROC* flextvkGetEventStatus;
VKAPI PFNVKGETPIPELINECACHEDATA_PROC* flextvkGetPipelineCacheData;
VKAPI PFNVKMERGEPIPELINECACHES_PROC* flextvkMergePipelineCaches;
VKAPI PFNVKRESETDESCRIPTORPOOL_PROC* flextvkResetDescriptorPool;
VKAPI PFNVKRESETEVENT_PROC* flextvkResetEvent;
VKAPI PFNVKSETEVENT_PROC* flextvkSetEvent;
VKAPI PFNVKUPDATEDESCRIPTORSETS_PROC* flextvkUpdateDescriptorSets;

#define vkAllocateDescriptorSets flextvkAllocateDescriptorSets
#define vkCmdBindDescriptorSets flextvkCmdBindDescriptorSets
#define vkCmdBindPipeline flextvkCmdBindPipeline
#define vkCmdClearColorImage flextvkCmdClearColorImage
#define vkCmdDispatch flextvkCmdDispatch
#define vkCmdDispatchIndirect flextvkCmdDispatchIndirect
#define vkCmdPushConstants flextvkCmdPushConstants
#define vkCmdResetEvent flextvkCmdResetEvent
#define vkCmdSetEvent flextvkCmdSetEvent
#define vkCmdWaitEvents flextvkCmdWaitEvents
#define vkCreateBufferView flextvkCreateBufferView
#define vkCreateComputePipelines flextvkCreateComputePipelines
#define vkCreateDescriptorPool flextvkCreateDescriptorPool
#define vkCreateDescriptorSetLayout flextvkCreateDescriptorSetLayout
#define vkCreateEvent flextvkCreateEvent
#define vkCreatePipelineCache flextvkCreatePipelineCache
#define vkCreatePipelineLayout flextvkCreatePipelineLayout
#define vkCreateSampler flextvkCreateSampler
#define vkCreateShaderModule flextvkCreateShaderModule
#define vkDestroyBufferView flextvkDestroyBufferView
#define vkDestroyDescriptorPool flextvkDestroyDescriptorPool
#define vkDestroyDescriptorSetLayout flextvkDestroyDescriptorSetLayout
#define vkDestroyEvent flextvkDestroyEvent
#define vkDestroyPipeline flextvkDestroyPipeline
#define vkDestroyPipelineCache flextvkDestroyPipelineCache
#define vkDestroyPipelineLayout flextvkDestroyPipelineLayout
#define vkDestroySampler flextvkDestroySampler
#define vkDestroyShaderModule flextvkDestroyShaderModule
#define vkFreeDescriptorSets flextvkFreeDescriptorSets
#define vkGetEventStatus flextvkGetEventStatus
#define vkGetPipelineCacheData flextvkGetPipelineCacheData
#define vkMergePipelineCaches flextvkMergePipelineCaches
#define vkResetDescriptorPool flextvkResetDescriptorPool
#define vkResetEvent flextvkResetEvent
#define vkSetEvent flextvkSetEvent
#define vkUpdateDescriptorSets flextvkUpdateDescriptorSets


/* VK_EXT_debug_report */

typedef VkResult (VKAPI_PTR PFNVKCREATEDEBUGREPORTCALLBACKEXT_PROC (VkInstance instance, const VkDebugReportCallbackCreateInfoEXT* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkDebugReportCallbackEXT* pCallback));
typedef void (VKAPI_PTR PFNVKDEBUGREPORTMESSAGEEXT_PROC (VkInstance instance, VkDebugReportFlagsEXT flags, VkDebugReportObjectTypeEXT objectType, uint64_t object, size_t location, int32_t messageCode, const char* pLayerPrefix, const char* pMessage));
typedef void (VKAPI_PTR PFNVKDESTROYDEBUGREPORTCALLBACKEXT_PROC (VkInstance instance, VkDebugReportCallbackEXT callback, const VkAllocationCallbacks* pAllocator));

VKAPI PFNVKCREATEDEBUGREPORTCALLBACKEXT_PROC* flextvkCreateDebugReportCallbackEXT;
VKAPI PFNVKDEBUGREPORTMESSAGEEXT_PROC* flextvkDebugReportMessageEXT;
VKAPI PFNVKDESTROYDEBUGREPORTCALLBACKEXT_PROC* flextvkDestroyDebugReportCallbackEXT;

#define vkCreateDebugReportCallbackEXT flextvkCreateDebugReportCallbackEXT
#define vkDebugReportMessageEXT flextvkDebugReportMessageEXT
#define vkDestroyDebugReportCallbackEXT flextvkDestroyDebugReportCallbackEXT


/* VK_GRAPHICS_VERSION_1_0 */

typedef void (VKAPI_PTR PFNVKCMDBEGINRENDERPASS_PROC (VkCommandBuffer commandBuffer, const VkRenderPassBeginInfo* pRenderPassBegin, VkSubpassContents contents));
typedef void (VKAPI_PTR PFNVKCMDBINDINDEXBUFFER_PROC (VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, VkIndexType indexType));
typedef void (VKAPI_PTR PFNVKCMDBINDVERTEXBUFFERS_PROC (VkCommandBuffer commandBuffer, uint32_t firstBinding, uint32_t bindingCount, const VkBuffer* pBuffers, const VkDeviceSize* pOffsets));
typedef void (VKAPI_PTR PFNVKCMDBLITIMAGE_PROC (VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageBlit* pRegions, VkFilter filter));
typedef void (VKAPI_PTR PFNVKCMDCLEARATTACHMENTS_PROC (VkCommandBuffer commandBuffer, uint32_t attachmentCount, const VkClearAttachment* pAttachments, uint32_t rectCount, const VkClearRect* pRects));
typedef void (VKAPI_PTR PFNVKCMDCLEARDEPTHSTENCILIMAGE_PROC (VkCommandBuffer commandBuffer, VkImage image, VkImageLayout imageLayout, const VkClearDepthStencilValue* pDepthStencil, uint32_t rangeCount, const VkImageSubresourceRange* pRanges));
typedef void (VKAPI_PTR PFNVKCMDDRAW_PROC (VkCommandBuffer commandBuffer, uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex, uint32_t firstInstance));
typedef void (VKAPI_PTR PFNVKCMDDRAWINDEXED_PROC (VkCommandBuffer commandBuffer, uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex, int32_t vertexOffset, uint32_t firstInstance));
typedef void (VKAPI_PTR PFNVKCMDDRAWINDEXEDINDIRECT_PROC (VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride));
typedef void (VKAPI_PTR PFNVKCMDDRAWINDIRECT_PROC (VkCommandBuffer commandBuffer, VkBuffer buffer, VkDeviceSize offset, uint32_t drawCount, uint32_t stride));
typedef void (VKAPI_PTR PFNVKCMDENDRENDERPASS_PROC (VkCommandBuffer commandBuffer));
typedef void (VKAPI_PTR PFNVKCMDNEXTSUBPASS_PROC (VkCommandBuffer commandBuffer, VkSubpassContents contents));
typedef void (VKAPI_PTR PFNVKCMDRESOLVEIMAGE_PROC (VkCommandBuffer commandBuffer, VkImage srcImage, VkImageLayout srcImageLayout, VkImage dstImage, VkImageLayout dstImageLayout, uint32_t regionCount, const VkImageResolve* pRegions));
typedef void (VKAPI_PTR PFNVKCMDSETBLENDCONSTANTS_PROC (VkCommandBuffer commandBuffer, const float blendConstants[4]));
typedef void (VKAPI_PTR PFNVKCMDSETDEPTHBIAS_PROC (VkCommandBuffer commandBuffer, float depthBiasConstantFactor, float depthBiasClamp, float depthBiasSlopeFactor));
typedef void (VKAPI_PTR PFNVKCMDSETDEPTHBOUNDS_PROC (VkCommandBuffer commandBuffer, float minDepthBounds, float maxDepthBounds));
typedef void (VKAPI_PTR PFNVKCMDSETLINEWIDTH_PROC (VkCommandBuffer commandBuffer, float lineWidth));
typedef void (VKAPI_PTR PFNVKCMDSETSCISSOR_PROC (VkCommandBuffer commandBuffer, uint32_t firstScissor, uint32_t scissorCount, const VkRect2D* pScissors));
typedef void (VKAPI_PTR PFNVKCMDSETSTENCILCOMPAREMASK_PROC (VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t compareMask));
typedef void (VKAPI_PTR PFNVKCMDSETSTENCILREFERENCE_PROC (VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t reference));
typedef void (VKAPI_PTR PFNVKCMDSETSTENCILWRITEMASK_PROC (VkCommandBuffer commandBuffer, VkStencilFaceFlags faceMask, uint32_t writeMask));
typedef void (VKAPI_PTR PFNVKCMDSETVIEWPORT_PROC (VkCommandBuffer commandBuffer, uint32_t firstViewport, uint32_t viewportCount, const VkViewport* pViewports));
typedef VkResult (VKAPI_PTR PFNVKCREATEFRAMEBUFFER_PROC (VkDevice device, const VkFramebufferCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkFramebuffer* pFramebuffer));
typedef VkResult (VKAPI_PTR PFNVKCREATEGRAPHICSPIPELINES_PROC (VkDevice device, VkPipelineCache pipelineCache, uint32_t createInfoCount, const VkGraphicsPipelineCreateInfo* pCreateInfos, const VkAllocationCallbacks* pAllocator, VkPipeline* pPipelines));
typedef VkResult (VKAPI_PTR PFNVKCREATERENDERPASS_PROC (VkDevice device, const VkRenderPassCreateInfo* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkRenderPass* pRenderPass));
typedef void (VKAPI_PTR PFNVKDESTROYFRAMEBUFFER_PROC (VkDevice device, VkFramebuffer framebuffer, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKDESTROYRENDERPASS_PROC (VkDevice device, VkRenderPass renderPass, const VkAllocationCallbacks* pAllocator));
typedef void (VKAPI_PTR PFNVKGETRENDERAREAGRANULARITY_PROC (VkDevice device, VkRenderPass renderPass, VkExtent2D* pGranularity));

VKAPI PFNVKCMDBEGINRENDERPASS_PROC* flextvkCmdBeginRenderPass;
VKAPI PFNVKCMDBINDINDEXBUFFER_PROC* flextvkCmdBindIndexBuffer;
VKAPI PFNVKCMDBINDVERTEXBUFFERS_PROC* flextvkCmdBindVertexBuffers;
VKAPI PFNVKCMDBLITIMAGE_PROC* flextvkCmdBlitImage;
VKAPI PFNVKCMDCLEARATTACHMENTS_PROC* flextvkCmdClearAttachments;
VKAPI PFNVKCMDCLEARDEPTHSTENCILIMAGE_PROC* flextvkCmdClearDepthStencilImage;
VKAPI PFNVKCMDDRAW_PROC* flextvkCmdDraw;
VKAPI PFNVKCMDDRAWINDEXED_PROC* flextvkCmdDrawIndexed;
VKAPI PFNVKCMDDRAWINDEXEDINDIRECT_PROC* flextvkCmdDrawIndexedIndirect;
VKAPI PFNVKCMDDRAWINDIRECT_PROC* flextvkCmdDrawIndirect;
VKAPI PFNVKCMDENDRENDERPASS_PROC* flextvkCmdEndRenderPass;
VKAPI PFNVKCMDNEXTSUBPASS_PROC* flextvkCmdNextSubpass;
VKAPI PFNVKCMDRESOLVEIMAGE_PROC* flextvkCmdResolveImage;
VKAPI PFNVKCMDSETBLENDCONSTANTS_PROC* flextvkCmdSetBlendConstants;
VKAPI PFNVKCMDSETDEPTHBIAS_PROC* flextvkCmdSetDepthBias;
VKAPI PFNVKCMDSETDEPTHBOUNDS_PROC* flextvkCmdSetDepthBounds;
VKAPI PFNVKCMDSETLINEWIDTH_PROC* flextvkCmdSetLineWidth;
VKAPI PFNVKCMDSETSCISSOR_PROC* flextvkCmdSetScissor;
VKAPI PFNVKCMDSETSTENCILCOMPAREMASK_PROC* flextvkCmdSetStencilCompareMask;
VKAPI PFNVKCMDSETSTENCILREFERENCE_PROC* flextvkCmdSetStencilReference;
VKAPI PFNVKCMDSETSTENCILWRITEMASK_PROC* flextvkCmdSetStencilWriteMask;
VKAPI PFNVKCMDSETVIEWPORT_PROC* flextvkCmdSetViewport;
VKAPI PFNVKCREATEFRAMEBUFFER_PROC* flextvkCreateFramebuffer;
VKAPI PFNVKCREATEGRAPHICSPIPELINES_PROC* flextvkCreateGraphicsPipelines;
VKAPI PFNVKCREATERENDERPASS_PROC* flextvkCreateRenderPass;
VKAPI PFNVKDESTROYFRAMEBUFFER_PROC* flextvkDestroyFramebuffer;
VKAPI PFNVKDESTROYRENDERPASS_PROC* flextvkDestroyRenderPass;
VKAPI PFNVKGETRENDERAREAGRANULARITY_PROC* flextvkGetRenderAreaGranularity;

#define vkCmdBeginRenderPass flextvkCmdBeginRenderPass
#define vkCmdBindIndexBuffer flextvkCmdBindIndexBuffer
#define vkCmdBindVertexBuffers flextvkCmdBindVertexBuffers
#define vkCmdBlitImage flextvkCmdBlitImage
#define vkCmdClearAttachments flextvkCmdClearAttachments
#define vkCmdClearDepthStencilImage flextvkCmdClearDepthStencilImage
#define vkCmdDraw flextvkCmdDraw
#define vkCmdDrawIndexed flextvkCmdDrawIndexed
#define vkCmdDrawIndexedIndirect flextvkCmdDrawIndexedIndirect
#define vkCmdDrawIndirect flextvkCmdDrawIndirect
#define vkCmdEndRenderPass flextvkCmdEndRenderPass
#define vkCmdNextSubpass flextvkCmdNextSubpass
#define vkCmdResolveImage flextvkCmdResolveImage
#define vkCmdSetBlendConstants flextvkCmdSetBlendConstants
#define vkCmdSetDepthBias flextvkCmdSetDepthBias
#define vkCmdSetDepthBounds flextvkCmdSetDepthBounds
#define vkCmdSetLineWidth flextvkCmdSetLineWidth
#define vkCmdSetScissor flextvkCmdSetScissor
#define vkCmdSetStencilCompareMask flextvkCmdSetStencilCompareMask
#define vkCmdSetStencilReference flextvkCmdSetStencilReference
#define vkCmdSetStencilWriteMask flextvkCmdSetStencilWriteMask
#define vkCmdSetViewport flextvkCmdSetViewport
#define vkCreateFramebuffer flextvkCreateFramebuffer
#define vkCreateGraphicsPipelines flextvkCreateGraphicsPipelines
#define vkCreateRenderPass flextvkCreateRenderPass
#define vkDestroyFramebuffer flextvkDestroyFramebuffer
#define vkDestroyRenderPass flextvkDestroyRenderPass
#define vkGetRenderAreaGranularity flextvkGetRenderAreaGranularity


/* VK_KHR_maintenance1 */

typedef void (VKAPI_PTR PFNVKTRIMCOMMANDPOOLKHR_PROC (VkDevice device, VkCommandPool commandPool, VkCommandPoolTrimFlags flags));

VKAPI PFNVKTRIMCOMMANDPOOLKHR_PROC* flextvkTrimCommandPoolKHR;

#define vkTrimCommandPoolKHR flextvkTrimCommandPoolKHR


/* VK_KHR_surface */

typedef void (VKAPI_PTR PFNVKDESTROYSURFACEKHR_PROC (VkInstance instance, VkSurfaceKHR surface, const VkAllocationCallbacks* pAllocator));
typedef VkResult (VKAPI_PTR PFNVKGETPHYSICALDEVICESURFACECAPABILITIESKHR_PROC (VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, VkSurfaceCapabilitiesKHR* pSurfaceCapabilities));
typedef VkResult (VKAPI_PTR PFNVKGETPHYSICALDEVICESURFACEFORMATSKHR_PROC (VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pSurfaceFormatCount, VkSurfaceFormatKHR* pSurfaceFormats));
typedef VkResult (VKAPI_PTR PFNVKGETPHYSICALDEVICESURFACEPRESENTMODESKHR_PROC (VkPhysicalDevice physicalDevice, VkSurfaceKHR surface, uint32_t* pPresentModeCount, VkPresentModeKHR* pPresentModes));
typedef VkResult (VKAPI_PTR PFNVKGETPHYSICALDEVICESURFACESUPPORTKHR_PROC (VkPhysicalDevice physicalDevice, uint32_t queueFamilyIndex, VkSurfaceKHR surface, VkBool32* pSupported));

VKAPI PFNVKDESTROYSURFACEKHR_PROC* flextvkDestroySurfaceKHR;
VKAPI PFNVKGETPHYSICALDEVICESURFACECAPABILITIESKHR_PROC* flextvkGetPhysicalDeviceSurfaceCapabilitiesKHR;
VKAPI PFNVKGETPHYSICALDEVICESURFACEFORMATSKHR_PROC* flextvkGetPhysicalDeviceSurfaceFormatsKHR;
VKAPI PFNVKGETPHYSICALDEVICESURFACEPRESENTMODESKHR_PROC* flextvkGetPhysicalDeviceSurfacePresentModesKHR;
VKAPI PFNVKGETPHYSICALDEVICESURFACESUPPORTKHR_PROC* flextvkGetPhysicalDeviceSurfaceSupportKHR;

#define vkDestroySurfaceKHR flextvkDestroySurfaceKHR
#define vkGetPhysicalDeviceSurfaceCapabilitiesKHR flextvkGetPhysicalDeviceSurfaceCapabilitiesKHR
#define vkGetPhysicalDeviceSurfaceFormatsKHR flextvkGetPhysicalDeviceSurfaceFormatsKHR
#define vkGetPhysicalDeviceSurfacePresentModesKHR flextvkGetPhysicalDeviceSurfacePresentModesKHR
#define vkGetPhysicalDeviceSurfaceSupportKHR flextvkGetPhysicalDeviceSurfaceSupportKHR


/* VK_KHR_swapchain */

typedef VkResult (VKAPI_PTR PFNVKACQUIRENEXTIMAGEKHR_PROC (VkDevice device, VkSwapchainKHR swapchain, uint64_t timeout, VkSemaphore semaphore, VkFence fence, uint32_t* pImageIndex));
typedef VkResult (VKAPI_PTR PFNVKCREATESWAPCHAINKHR_PROC (VkDevice device, const VkSwapchainCreateInfoKHR* pCreateInfo, const VkAllocationCallbacks* pAllocator, VkSwapchainKHR* pSwapchain));
typedef void (VKAPI_PTR PFNVKDESTROYSWAPCHAINKHR_PROC (VkDevice device, VkSwapchainKHR swapchain, const VkAllocationCallbacks* pAllocator));
typedef VkResult (VKAPI_PTR PFNVKGETSWAPCHAINIMAGESKHR_PROC (VkDevice device, VkSwapchainKHR swapchain, uint32_t* pSwapchainImageCount, VkImage* pSwapchainImages));
typedef VkResult (VKAPI_PTR PFNVKQUEUEPRESENTKHR_PROC (VkQueue queue, const VkPresentInfoKHR* pPresentInfo));

VKAPI PFNVKACQUIRENEXTIMAGEKHR_PROC* flextvkAcquireNextImageKHR;
VKAPI PFNVKCREATESWAPCHAINKHR_PROC* flextvkCreateSwapchainKHR;
VKAPI PFNVKDESTROYSWAPCHAINKHR_PROC* flextvkDestroySwapchainKHR;
VKAPI PFNVKGETSWAPCHAINIMAGESKHR_PROC* flextvkGetSwapchainImagesKHR;
VKAPI PFNVKQUEUEPRESENTKHR_PROC* flextvkQueuePresentKHR;

#define vkAcquireNextImageKHR flextvkAcquireNextImageKHR
#define vkCreateSwapchainKHR flextvkCreateSwapchainKHR
#define vkDestroySwapchainKHR flextvkDestroySwapchainKHR
#define vkGetSwapchainImagesKHR flextvkGetSwapchainImagesKHR
#define vkQueuePresentKHR flextvkQueuePresentKHR


/* Global function pointer initialization. Returns 0 on success or anything else on error. Use SDL_GetError() to get more details */
int flextVkInit(void);
/* Unload the global library handle */
void flextVkShutdown(void);

/* Instance-specific function pointer initialization */
void flextVkInitInstance(VkInstance instance);

#ifdef __cplusplus
}
#endif

#endif
