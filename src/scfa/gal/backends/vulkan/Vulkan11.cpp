// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// Added in our engine implementation: see Vulkan11.h.

#include "VulkanLoader.h"

#include "Vulkan11.h"

#include <cstdint>
#include <map>
#include <mutex>
#include <span>
#include <tuple>
#include <utility>
#include <vector>

#include "VulkanCore.h"

namespace scfa::gal::vulkan
{
  namespace
  {
    /** The colour and the depth format, VK_FORMAT_UNDEFINED for an attachment there isn't. */
    using Formats = std::pair<VkFormat, VkFormat>;
    /** The colour and the depth view and the area's size. */
    using Target = std::tuple<VkImageView, VkImageView, std::uint32_t, std::uint32_t>;

    /** The device's passes. One per process, as the table (Vk()). */
    struct Passes
    {
      VkDevice device = VK_NULL_HANDLE;
      std::mutex mutex; // pipelines are built on other threads
      std::map<VkImageView, VkFormat> views;
      std::map<Formats, VkRenderPass> renderPasses;
      std::map<Target, VkFramebuffer> framebuffers;
      // The driver's functions behind the ones replaced here.
      PFN_vkCreateImageView vkCreateImageView = nullptr;
      PFN_vkDestroyImageView vkDestroyImageView = nullptr;
      PFN_vkCreateGraphicsPipelines vkCreateGraphicsPipelines = nullptr;
      PFN_vkDestroyDevice vkDestroyDevice = nullptr;
    };

    Passes& ThePasses()
    {
      static Passes passes;
      return passes;
    }

    /** The render pass for `formats`, which a pipeline made for them draws in too. Call with the mutex held. */
    VkRenderPass RenderPassFor(
      const Formats& formats
    )
    {
      VkRenderPass& pass = ThePasses().renderPasses[formats];
      if (pass != VK_NULL_HANDLE) {
        return pass;
      }
      VkAttachmentDescription attachments[2]{};
      std::uint32_t count = 0U;
      const auto attach = [&](const VkFormat format, const VkImageLayout layout) {
        if (format == VK_FORMAT_UNDEFINED) {
          return VkAttachmentReference{VK_ATTACHMENT_UNUSED, VK_IMAGE_LAYOUT_UNDEFINED};
        }
        VkAttachmentDescription& attachment = attachments[count];
        attachment.format = format;
        attachment.samples = VK_SAMPLE_COUNT_1_BIT;
        attachment.loadOp = attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_LOAD;
        attachment.storeOp = attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_STORE;
        attachment.initialLayout = attachment.finalLayout = layout;
        return VkAttachmentReference{count++, layout};
      };
      const VkAttachmentReference color = attach(formats.first, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL);
      const VkAttachmentReference depth = attach(formats.second, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL);
      VkSubpassDescription subpass{};
      subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
      subpass.colorAttachmentCount = (formats.first != VK_FORMAT_UNDEFINED) ? 1U : 0U;
      subpass.pColorAttachments = &color;
      subpass.pDepthStencilAttachment = &depth;
      // No dependency: the backend puts its barriers between the passes, as dynamic rendering asks of it.
      VkRenderPassCreateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
      info.attachmentCount = count;
      info.pAttachments = attachments;
      info.subpassCount = 1U;
      info.pSubpasses = &subpass;
      CheckVk("Vulkan11.cpp", __LINE__, Vk().vkCreateRenderPass(ThePasses().device, &info, nullptr, &pass));
      return pass;
    }

    /** The framebuffer that binds `target`'s views to `pass`. Call with the mutex held. */
    VkFramebuffer FramebufferFor(
      const VkRenderPass pass,
      const Target& target
    )
    {
      VkFramebuffer& framebuffer = ThePasses().framebuffers[target];
      if (framebuffer != VK_NULL_HANDLE) {
        return framebuffer;
      }
      const auto& [color, depth, width, height] = target;
      VkImageView views[2]{};
      std::uint32_t count = 0U;
      for (const VkImageView view : {color, depth}) {
        if (view != VK_NULL_HANDLE) {
          views[count++] = view;
        }
      }
      VkFramebufferCreateInfo info{};
      info.sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
      info.renderPass = pass;
      info.attachmentCount = count;
      info.pAttachments = views;
      info.width = width;
      info.height = height;
      info.layers = 1U;
      CheckVk("Vulkan11.cpp", __LINE__, Vk().vkCreateFramebuffer(ThePasses().device, &info, nullptr, &framebuffer));
      return framebuffer;
    }

    /** Vulkan 1.0's stages for `stages`, or `none` for none: it has no name for that. */
    VkPipelineStageFlags OldStages(
      const VkPipelineStageFlags2 stages,
      const VkPipelineStageFlags none
    )
    {
      // The low half is Vulkan 1.0's. What a stage beyond it stands for may need a feature to be named one by one.
      const auto old = static_cast<VkPipelineStageFlags>(stages & 0xFFFFFFFFU);
      if ((stages >> 32U) != 0U) {
        return VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
      }
      return (old != 0U) ? old : none;
    }

    /** Vulkan 1.0's accesses for `access`. */
    VkAccessFlags OldAccess(
      const VkAccessFlags2 access
    )
    {
      if ((access >> 32U) != 0U) {
        return VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT;
      }
      return static_cast<VkAccessFlags>(access);
    }

    VKAPI_ATTR VkResult VKAPI_CALL CreateImageView(
      const VkDevice device,
      const VkImageViewCreateInfo* const info,
      const VkAllocationCallbacks* const allocator,
      VkImageView* const view
    )
    {
      Passes& passes = ThePasses();
      const VkResult result = passes.vkCreateImageView(device, info, allocator, view);
      if (result == VK_SUCCESS) {
        const std::lock_guard<std::mutex> lock(passes.mutex);
        passes.views[*view] = info->format;
      }
      return result;
    }

    VKAPI_ATTR void VKAPI_CALL DestroyImageView(
      const VkDevice device,
      const VkImageView view,
      const VkAllocationCallbacks* const allocator
    )
    {
      Passes& passes = ThePasses();
      {
        // The driver may give the next view this one's handle.
        const std::lock_guard<std::mutex> lock(passes.mutex);
        passes.views.erase(view);
        std::erase_if(passes.framebuffers, [&](const auto& bound) {
          const bool dropped = std::get<0>(bound.first) == view || std::get<1>(bound.first) == view;
          if (dropped) {
            Vk().vkDestroyFramebuffer(device, bound.second, nullptr);
          }
          return dropped;
        });
      }
      passes.vkDestroyImageView(device, view, allocator);
    }

    VKAPI_ATTR void VKAPI_CALL DestroyDevice(
      const VkDevice device,
      const VkAllocationCallbacks* const allocator
    )
    {
      Passes& passes = ThePasses();
      for (const auto& bound : passes.framebuffers) {
        Vk().vkDestroyFramebuffer(device, bound.second, nullptr);
      }
      for (const auto& made : passes.renderPasses) {
        Vk().vkDestroyRenderPass(device, made.second, nullptr);
      }
      passes.framebuffers.clear();
      passes.renderPasses.clear();
      passes.views.clear();
      passes.vkDestroyDevice(device, allocator);
    }

    VKAPI_ATTR VkResult VKAPI_CALL CreateGraphicsPipelines(
      const VkDevice device,
      const VkPipelineCache cache,
      const std::uint32_t count,
      const VkGraphicsPipelineCreateInfo* const infos,
      const VkAllocationCallbacks* const allocator,
      VkPipeline* const pipelines
    )
    {
      Passes& passes = ThePasses();
      std::vector<VkGraphicsPipelineCreateInfo> inPasses(infos, infos + count);
      {
        const std::lock_guard<std::mutex> lock(passes.mutex);
        for (VkGraphicsPipelineCreateInfo& info : inPasses) {
          // The formats are the first of what the backend chains to a pipeline.
          const auto& rendering = *static_cast<const VkPipelineRenderingCreateInfo*>(info.pNext);
          info.pNext = rendering.pNext;
          info.renderPass = RenderPassFor(
            {(rendering.colorAttachmentCount != 0U) ? rendering.pColorAttachmentFormats[0] : VK_FORMAT_UNDEFINED,
             rendering.depthAttachmentFormat}
          );
        }
      }
      return passes.vkCreateGraphicsPipelines(device, cache, count, inPasses.data(), allocator, pipelines);
    }

    VKAPI_ATTR void VKAPI_CALL CmdBeginRendering(
      const VkCommandBuffer commands,
      const VkRenderingInfo* const info
    )
    {
      const VkImageView color =
        (info->colorAttachmentCount != 0U) ? info->pColorAttachments[0].imageView : VK_NULL_HANDLE;
      const VkImageView depth =
        (info->pDepthAttachment != nullptr) ? info->pDepthAttachment->imageView : VK_NULL_HANDLE;
      const VkExtent2D& size = info->renderArea.extent;
      Passes& passes = ThePasses();
      VkRenderPassBeginInfo begin{};
      begin.sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
      begin.renderArea = info->renderArea;
      {
        const std::lock_guard<std::mutex> lock(passes.mutex);
        const auto formatOf = [&](const VkImageView view) {
          return (view != VK_NULL_HANDLE) ? passes.views.at(view) : VK_FORMAT_UNDEFINED;
        };
        begin.renderPass = RenderPassFor({formatOf(color), formatOf(depth)});
        begin.framebuffer = FramebufferFor(begin.renderPass, {color, depth, size.width, size.height});
      }
      Vk().vkCmdBeginRenderPass(commands, &begin, VK_SUBPASS_CONTENTS_INLINE);
    }

    VKAPI_ATTR void VKAPI_CALL CmdEndRendering(
      const VkCommandBuffer commands
    )
    {
      Vk().vkCmdEndRenderPass(commands);
    }

    VKAPI_ATTR void VKAPI_CALL CmdPipelineBarrier2(
      const VkCommandBuffer commands,
      const VkDependencyInfo* const info
    )
    {
      // One call for each: Vulkan 1.0 has one pair of stages for all barriers of a call.
      const auto record = [&](
                            const auto& barrier,
                            const VkMemoryBarrier* const memory,
                            const VkBufferMemoryBarrier* const buffer,
                            const VkImageMemoryBarrier* const image
                          ) {
        Vk().vkCmdPipelineBarrier(
          commands,
          OldStages(barrier.srcStageMask, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT),
          OldStages(barrier.dstStageMask, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT),
          info->dependencyFlags,
          (memory != nullptr) ? 1U : 0U,
          memory,
          (buffer != nullptr) ? 1U : 0U,
          buffer,
          (image != nullptr) ? 1U : 0U,
          image
        );
      };
      for (const VkMemoryBarrier2& barrier : std::span(info->pMemoryBarriers, info->memoryBarrierCount)) {
        VkMemoryBarrier old{};
        old.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        old.srcAccessMask = OldAccess(barrier.srcAccessMask);
        old.dstAccessMask = OldAccess(barrier.dstAccessMask);
        record(barrier, &old, nullptr, nullptr);
      }
      for (const VkBufferMemoryBarrier2& barrier :
           std::span(info->pBufferMemoryBarriers, info->bufferMemoryBarrierCount)) {
        VkBufferMemoryBarrier old{};
        old.sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER;
        old.srcAccessMask = OldAccess(barrier.srcAccessMask);
        old.dstAccessMask = OldAccess(barrier.dstAccessMask);
        old.srcQueueFamilyIndex = barrier.srcQueueFamilyIndex;
        old.dstQueueFamilyIndex = barrier.dstQueueFamilyIndex;
        old.buffer = barrier.buffer;
        old.offset = barrier.offset;
        old.size = barrier.size;
        record(barrier, nullptr, &old, nullptr);
      }
      for (const VkImageMemoryBarrier2& barrier :
           std::span(info->pImageMemoryBarriers, info->imageMemoryBarrierCount)) {
        VkImageMemoryBarrier old{};
        old.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
        old.srcAccessMask = OldAccess(barrier.srcAccessMask);
        old.dstAccessMask = OldAccess(barrier.dstAccessMask);
        old.oldLayout = barrier.oldLayout;
        old.newLayout = barrier.newLayout;
        old.srcQueueFamilyIndex = barrier.srcQueueFamilyIndex;
        old.dstQueueFamilyIndex = barrier.dstQueueFamilyIndex;
        old.image = barrier.image;
        old.subresourceRange = barrier.subresourceRange;
        record(barrier, nullptr, nullptr, &old);
      }
    }

    VKAPI_ATTR VkResult VKAPI_CALL QueueSubmit2(
      const VkQueue queue,
      const std::uint32_t count,
      const VkSubmitInfo2* const submits,
      const VkFence fence
    )
    {
      for (std::uint32_t index = 0U; index < count; ++index) {
        const VkSubmitInfo2& submit = submits[index];
        std::vector<VkSemaphore> waits;
        std::vector<std::uint64_t> waitValues;
        std::vector<VkPipelineStageFlags> waitStages;
        for (const VkSemaphoreSubmitInfo& wait : std::span(submit.pWaitSemaphoreInfos, submit.waitSemaphoreInfoCount)) {
          waits.push_back(wait.semaphore);
          waitValues.push_back(wait.value);
          waitStages.push_back(OldStages(wait.stageMask, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT));
        }
        std::vector<VkCommandBuffer> buffers;
        for (const VkCommandBufferSubmitInfo& buffer :
             std::span(submit.pCommandBufferInfos, submit.commandBufferInfoCount)) {
          buffers.push_back(buffer.commandBuffer);
        }
        std::vector<VkSemaphore> signals;
        std::vector<std::uint64_t> signalValues;
        for (const VkSemaphoreSubmitInfo& signal :
             std::span(submit.pSignalSemaphoreInfos, submit.signalSemaphoreInfoCount)) {
          signals.push_back(signal.semaphore);
          signalValues.push_back(signal.value);
        }
        VkTimelineSemaphoreSubmitInfo values{};
        values.sType = VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO;
        values.waitSemaphoreValueCount = static_cast<std::uint32_t>(waitValues.size());
        values.pWaitSemaphoreValues = waitValues.data();
        values.signalSemaphoreValueCount = static_cast<std::uint32_t>(signalValues.size());
        values.pSignalSemaphoreValues = signalValues.data();
        VkSubmitInfo old{};
        old.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        old.pNext = &values;
        old.waitSemaphoreCount = static_cast<std::uint32_t>(waits.size());
        old.pWaitSemaphores = waits.data();
        old.pWaitDstStageMask = waitStages.data();
        old.commandBufferCount = static_cast<std::uint32_t>(buffers.size());
        old.pCommandBuffers = buffers.data();
        old.signalSemaphoreCount = static_cast<std::uint32_t>(signals.size());
        old.pSignalSemaphores = signals.data();
        const VkResult result = Vk().vkQueueSubmit(queue, 1U, &old, (index + 1U == count) ? fence : VK_NULL_HANDLE);
        if (result != VK_SUCCESS) {
          return result;
        }
      }
      return VK_SUCCESS;
    }

    VKAPI_ATTR void VKAPI_CALL CmdWriteTimestamp2(
      const VkCommandBuffer commands,
      const VkPipelineStageFlags2 /*stage*/,
      const VkQueryPool pool,
      const std::uint32_t query
    )
    {
      // Vulkan 1.0 takes one stage; the end of the pipe is the one after all commands.
      Vk().vkCmdWriteTimestamp(commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, pool, query);
    }
  } // namespace

  void StandInForVulkan13(
    Functions& functions,
    const VkDevice device
  )
  {
    Passes& passes = ThePasses();
    passes.device = device;
    passes.vkCreateImageView = std::exchange(functions.vkCreateImageView, &CreateImageView);
    passes.vkDestroyImageView = std::exchange(functions.vkDestroyImageView, &DestroyImageView);
    passes.vkCreateGraphicsPipelines = std::exchange(functions.vkCreateGraphicsPipelines, &CreateGraphicsPipelines);
    passes.vkDestroyDevice = std::exchange(functions.vkDestroyDevice, &DestroyDevice);
    functions.vkCmdBeginRendering = &CmdBeginRendering;
    functions.vkCmdEndRendering = &CmdEndRendering;
    functions.vkCmdPipelineBarrier2 = &CmdPipelineBarrier2;
    functions.vkQueueSubmit2 = &QueueSubmit2;
    functions.vkCmdWriteTimestamp2 = &CmdWriteTimestamp2;
  }
} // namespace scfa::gal::vulkan
