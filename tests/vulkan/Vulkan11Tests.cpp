// scfa-re: Supreme Commander: Forged Alliance engine reconstruction.
// Copyright (c) 2025-2026 Draiget and contributors. Source-available; see LICENSE.
// What Vulkan11.cpp makes of the backend's Vulkan 1.3 calls on an older device: the actual compilation unit over a
// table whose Vulkan 1.1 functions only note how they are called. No driver and no GPU.
#include <gtest/gtest.h>

#include "scfa/gal/backends/vulkan/VulkanLoader.h"
#include "scfa/gal/backends/vulkan/Vulkan11.h"

#include <cstdint>
#include <stdexcept>
#include <vector>

#include "scfa/gal/backends/vulkan/VulkanCore.h"

namespace
{
  template <class Handle>
  Handle Numbered(
    const std::uintptr_t number
  )
  {
    return (Handle)number; // a pointer on x64, an integer on x86
  }

  /** What reached the driver. */
  struct Calls
  {
    std::uintptr_t made = 0U;       // the last handle given out
    std::uintptr_t nextView = 100U; // the handle of the next view
    std::vector<VkFormat> passFormats;
    std::vector<VkRenderPass> passesGone;
    std::vector<std::vector<VkImageView>> framebufferViews;
    std::vector<VkFramebuffer> framebuffersGone;
    VkRenderPassBeginInfo begun{};
    VkRenderPass pipelinePass = VK_NULL_HANDLE;
    const void* pipelineNext = nullptr;
    VkPipelineStageFlags from = 0U;
    VkPipelineStageFlags to = 0U;
    std::vector<VkMemoryBarrier> memory;
    std::vector<VkImageMemoryBarrier> images;
    std::vector<std::uint64_t> waitValues;
    std::vector<std::uint64_t> signalValues;
    std::vector<VkPipelineStageFlags> waitStages;
    std::vector<VkFence> fences;
    VkPipelineStageFlagBits timestamp = VK_PIPELINE_STAGE_FLAG_BITS_MAX_ENUM;
    bool deviceGone = false;
  };
  Calls gCalls;

  scfa::gal::vulkan::Functions gTable;

  const VkDevice kDevice = Numbered<VkDevice>(1U);

  /** The table of a Vulkan 1.1 device, with the stand-ins in it. */
  class Vulkan11Test : public ::testing::Test
  {
  protected:
    void SetUp() override
    {
      gCalls = {};
      gTable = {};
      gTable.vkCreateImageView =
        [](VkDevice, const VkImageViewCreateInfo*, const VkAllocationCallbacks*, VkImageView* const view) -> VkResult {
        *view = Numbered<VkImageView>(gCalls.nextView);
        return VK_SUCCESS;
      };
      gTable.vkDestroyImageView = [](VkDevice, VkImageView, const VkAllocationCallbacks*) {};
      gTable.vkDestroyDevice = [](VkDevice, const VkAllocationCallbacks*) {
        gCalls.deviceGone = true;
      };
      gTable.vkCreateGraphicsPipelines = [](
                                           VkDevice,
                                           VkPipelineCache,
                                           std::uint32_t,
                                           const VkGraphicsPipelineCreateInfo* const info,
                                           const VkAllocationCallbacks*,
                                           VkPipeline*
                                         ) -> VkResult {
        gCalls.pipelinePass = info->renderPass;
        gCalls.pipelineNext = info->pNext;
        return VK_SUCCESS;
      };
      gTable.vkCreateRenderPass =
        [](
          VkDevice, const VkRenderPassCreateInfo* const info, const VkAllocationCallbacks*, VkRenderPass* const pass
        ) -> VkResult {
        for (std::uint32_t index = 0U; index < info->attachmentCount; ++index) {
          const VkAttachmentDescription& attachment = info->pAttachments[index];
          EXPECT_EQ(attachment.loadOp, VK_ATTACHMENT_LOAD_OP_LOAD);
          EXPECT_EQ(attachment.storeOp, VK_ATTACHMENT_STORE_OP_STORE);
          EXPECT_EQ(attachment.initialLayout, attachment.finalLayout);
          gCalls.passFormats.push_back(attachment.format);
        }
        *pass = Numbered<VkRenderPass>(++gCalls.made);
        return VK_SUCCESS;
      };
      gTable.vkDestroyRenderPass = [](VkDevice, const VkRenderPass pass, const VkAllocationCallbacks*) {
        gCalls.passesGone.push_back(pass);
      };
      gTable.vkCreateFramebuffer = [](
                                     VkDevice,
                                     const VkFramebufferCreateInfo* const info,
                                     const VkAllocationCallbacks*,
                                     VkFramebuffer* const framebuffer
                                   ) -> VkResult {
        gCalls.framebufferViews.emplace_back(info->pAttachments, info->pAttachments + info->attachmentCount);
        *framebuffer = Numbered<VkFramebuffer>(++gCalls.made);
        return VK_SUCCESS;
      };
      gTable.vkDestroyFramebuffer = [](VkDevice, const VkFramebuffer framebuffer, const VkAllocationCallbacks*) {
        gCalls.framebuffersGone.push_back(framebuffer);
      };
      gTable.vkCmdBeginRenderPass = [](VkCommandBuffer, const VkRenderPassBeginInfo* const info, VkSubpassContents) {
        gCalls.begun = *info;
      };
      gTable.vkCmdPipelineBarrier = [](
                                      VkCommandBuffer,
                                      const VkPipelineStageFlags from,
                                      const VkPipelineStageFlags to,
                                      VkDependencyFlags,
                                      const std::uint32_t memories,
                                      const VkMemoryBarrier* const memory,
                                      std::uint32_t,
                                      const VkBufferMemoryBarrier*,
                                      const std::uint32_t images,
                                      const VkImageMemoryBarrier* const image
                                    ) {
        gCalls.from = from;
        gCalls.to = to;
        gCalls.memory.insert(gCalls.memory.end(), memory, memory + memories);
        gCalls.images.insert(gCalls.images.end(), image, image + images);
      };
      gTable.vkQueueSubmit =
        [](VkQueue, std::uint32_t, const VkSubmitInfo* const info, const VkFence fence) -> VkResult {
        const auto& values = *static_cast<const VkTimelineSemaphoreSubmitInfo*>(info->pNext);
        gCalls.waitValues.assign(
          values.pWaitSemaphoreValues, values.pWaitSemaphoreValues + values.waitSemaphoreValueCount
        );
        gCalls.signalValues.assign(
          values.pSignalSemaphoreValues, values.pSignalSemaphoreValues + values.signalSemaphoreValueCount
        );
        gCalls.waitStages.assign(info->pWaitDstStageMask, info->pWaitDstStageMask + info->waitSemaphoreCount);
        gCalls.fences.push_back(fence);
        return VK_SUCCESS;
      };
      gTable.vkCmdWriteTimestamp =
        [](VkCommandBuffer, const VkPipelineStageFlagBits stage, VkQueryPool, std::uint32_t) {
        gCalls.timestamp = stage;
      };
      scfa::gal::vulkan::StandInForVulkan13(gTable, kDevice);
    }

    void TearDown() override
    {
      if (!gCalls.deviceGone) {
        gTable.vkDestroyDevice(kDevice, nullptr);
      }
    }

    /** A view with the handle `number`. */
    static VkImageView View(
      const std::uintptr_t number,
      const VkFormat format
    )
    {
      gCalls.nextView = number;
      VkImageViewCreateInfo info{};
      info.format = format;
      VkImageView view = VK_NULL_HANDLE;
      EXPECT_EQ(gTable.vkCreateImageView(kDevice, &info, nullptr, &view), VK_SUCCESS);
      return view;
    }

    /** Begins a 64 by 32 pass that draws in the two. */
    static void Draw(
      const VkImageView color,
      const VkImageView depth
    )
    {
      VkRenderingAttachmentInfo attachments[2]{};
      attachments[0].imageView = color;
      attachments[1].imageView = depth;
      VkRenderingInfo info{};
      info.renderArea.extent = {64U, 32U};
      info.layerCount = 1U;
      info.colorAttachmentCount = (color != VK_NULL_HANDLE) ? 1U : 0U;
      info.pColorAttachments = &attachments[0];
      info.pDepthAttachment = (depth != VK_NULL_HANDLE) ? &attachments[1] : nullptr;
      gTable.vkCmdBeginRendering(nullptr, &info);
    }
  };
} // namespace

namespace scfa::gal::vulkan
{
  Functions& Vk() noexcept
  {
    return gTable;
  }

  void CheckVk(
    const char*,
    int,
    const VkResult result
  )
  {
    if (result != VK_SUCCESS) {
      throw std::runtime_error("Vulkan");
    }
  }
} // namespace scfa::gal::vulkan

TEST_F(
  Vulkan11Test,
  APipelineDrawsInThePassOfItsFormats
)
{
  const VkImageView color = View(100U, VK_FORMAT_B8G8R8A8_UNORM);
  const VkImageView depth = View(101U, VK_FORMAT_D24_UNORM_S8_UINT);
  Draw(color, depth);
  EXPECT_EQ(gCalls.passFormats, (std::vector{VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_D24_UNORM_S8_UINT}));
  EXPECT_EQ(gCalls.framebufferViews, (std::vector<std::vector<VkImageView>>{{color, depth}}));
  EXPECT_EQ(gCalls.begun.renderArea.extent.width, 64U);

  const VkFormat format = VK_FORMAT_B8G8R8A8_UNORM;
  const VkBaseInStructure behind{};
  VkPipelineRenderingCreateInfo rendering{};
  rendering.pNext = &behind;
  rendering.colorAttachmentCount = 1U;
  rendering.pColorAttachmentFormats = &format;
  rendering.depthAttachmentFormat = VK_FORMAT_D24_UNORM_S8_UINT;
  VkGraphicsPipelineCreateInfo info{};
  info.pNext = &rendering;
  VkPipeline pipeline = VK_NULL_HANDLE;
  ASSERT_EQ(gTable.vkCreateGraphicsPipelines(kDevice, VK_NULL_HANDLE, 1U, &info, nullptr, &pipeline), VK_SUCCESS);
  EXPECT_EQ(gCalls.pipelinePass, gCalls.begun.renderPass);
  EXPECT_EQ(gCalls.pipelineNext, &behind);

  // Depth alone, as a shadow map's, is another pass.
  Draw(VK_NULL_HANDLE, depth);
  EXPECT_NE(gCalls.pipelinePass, gCalls.begun.renderPass);
  EXPECT_EQ(gCalls.framebufferViews.back(), std::vector{depth});
}

TEST_F(
  Vulkan11Test,
  AFramebufferLastsAsLongAsItsViews
)
{
  const VkImageView color = View(100U, VK_FORMAT_B8G8R8A8_UNORM);
  const VkImageView other = View(101U, VK_FORMAT_B8G8R8A8_UNORM);
  Draw(color, VK_NULL_HANDLE);
  const VkFramebuffer first = gCalls.begun.framebuffer;
  Draw(other, VK_NULL_HANDLE);
  Draw(color, VK_NULL_HANDLE);
  EXPECT_EQ(gCalls.begun.framebuffer, first);
  EXPECT_EQ(gCalls.framebufferViews.size(), 2U);

  // The driver gives the next view the handle of the one that went.
  gTable.vkDestroyImageView(kDevice, color, nullptr);
  EXPECT_EQ(gCalls.framebuffersGone, std::vector{first});
  Draw(View(100U, VK_FORMAT_R16G16B16A16_SFLOAT), VK_NULL_HANDLE);
  EXPECT_NE(gCalls.begun.framebuffer, first);
  EXPECT_EQ(gCalls.passFormats.back(), VK_FORMAT_R16G16B16A16_SFLOAT);

  gTable.vkDestroyDevice(kDevice, nullptr);
  EXPECT_EQ(gCalls.framebuffersGone.size(), 3U);
  EXPECT_EQ(gCalls.passesGone.size(), 2U);
  EXPECT_TRUE(gCalls.deviceGone);
}

TEST_F(
  Vulkan11Test,
  ABarrierKeepsItsStagesWhereVulkan10HasThem
)
{
  VkImageMemoryBarrier2 image{};
  image.srcStageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
  image.srcAccessMask = VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT;
  image.dstStageMask = VK_PIPELINE_STAGE_2_PRE_RASTERIZATION_SHADERS_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
  image.dstAccessMask = VK_ACCESS_2_SHADER_READ_BIT;
  image.oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
  image.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  image.image = Numbered<VkImage>(7U);
  image.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 1U, 2U, 3U, 4U};
  VkDependencyInfo info{};
  info.imageMemoryBarrierCount = 1U;
  info.pImageMemoryBarriers = &image;
  gTable.vkCmdPipelineBarrier2(nullptr, &info);
  EXPECT_EQ(gCalls.from, static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT));
  EXPECT_EQ(gCalls.to, static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_ALL_COMMANDS_BIT));
  ASSERT_EQ(gCalls.images.size(), 1U);
  EXPECT_EQ(gCalls.images[0].srcAccessMask, static_cast<VkAccessFlags>(VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT));
  EXPECT_EQ(gCalls.images[0].dstAccessMask, static_cast<VkAccessFlags>(VK_ACCESS_SHADER_READ_BIT));
  EXPECT_EQ(gCalls.images[0].newLayout, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  EXPECT_EQ(gCalls.images[0].image, image.image);
  EXPECT_EQ(gCalls.images[0].subresourceRange.levelCount, 2U);

  // No stage is the top of the pipe in Vulkan 1.0, and an access it has no name for is any access.
  VkMemoryBarrier2 memory{};
  memory.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
  memory.dstAccessMask = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
  info = {};
  info.memoryBarrierCount = 1U;
  info.pMemoryBarriers = &memory;
  gTable.vkCmdPipelineBarrier2(nullptr, &info);
  EXPECT_EQ(gCalls.from, static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT));
  EXPECT_EQ(gCalls.to, static_cast<VkPipelineStageFlags>(VK_PIPELINE_STAGE_HOST_BIT));
  EXPECT_EQ(
    gCalls.memory.at(0).dstAccessMask,
    static_cast<VkAccessFlags>(VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT)
  );
}

TEST_F(
  Vulkan11Test,
  ASubmissionCarriesTheTimelineValues
)
{
  VkSemaphoreSubmitInfo wait{};
  wait.stageMask = VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT;
  VkSemaphoreSubmitInfo signals[2]{};
  signals[1].value = 42U;
  VkSubmitInfo2 submits[2]{};
  submits[0].waitSemaphoreInfoCount = 1U;
  submits[0].pWaitSemaphoreInfos = &wait;
  submits[0].signalSemaphoreInfoCount = 2U;
  submits[0].pSignalSemaphoreInfos = signals;
  const VkFence fence = Numbered<VkFence>(9U);
  ASSERT_EQ(gTable.vkQueueSubmit2(nullptr, 1U, submits, fence), VK_SUCCESS);
  EXPECT_EQ(gCalls.waitValues, std::vector<std::uint64_t>{0U});
  EXPECT_EQ(gCalls.signalValues, (std::vector<std::uint64_t>{0U, 42U}));
  EXPECT_EQ(gCalls.waitStages, std::vector<VkPipelineStageFlags>{VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT});

  // The fence is signalled once, after the last.
  gCalls.fences.clear();
  ASSERT_EQ(gTable.vkQueueSubmit2(nullptr, 2U, submits, fence), VK_SUCCESS);
  EXPECT_EQ(gCalls.fences, (std::vector<VkFence>{VK_NULL_HANDLE, fence}));
}

TEST_F(
  Vulkan11Test,
  ATimestampComesAfterAllCommands
)
{
  gTable.vkCmdWriteTimestamp2(nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_NULL_HANDLE, 3U);
  EXPECT_EQ(gCalls.timestamp, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
}
