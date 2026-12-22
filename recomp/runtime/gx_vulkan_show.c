// The game's last picture, kept at the window's size and shown while the port's menu is
// up; and the menu and frame rate drawn over whatever the window shows (overlay.h).
//
// Everything is on the commands thread and the one queue, so an earlier picture's copy is
// always done before a later use of its image, with only a barrier between them.
#include <stdio.h>
#include <string.h>

#include "gx_vulkan.h"
#include "overlay.h"
#include "port.h"
#include "timeline.h"

enum { PICTURES = 2, SHOWINGS = 8, PANEL_COPIES = 4 };

typedef struct {
  VkImage image;
  VkDeviceMemory memory;
} Picture;
static Picture pictures[PICTURES];
static VkExtent2D pictures_size;
static int newest = -1;

typedef struct { VkCommandBuffer commands; VkFence done; VkSemaphore acquired; } Showing;
static VkCommandPool pool;
static Showing showings[SHOWINGS];
static unsigned next_showing;
static int outdated;

static struct {
  VkImage image;
  VkDeviceMemory memory;
  Ring copies[PANEL_COPIES];
  unsigned version, next;
  int width, height;
} panels[OVERLAYS];

static void turn(VkCommandBuffer commands, VkImage image, VkImageLayout from, VkImageLayout to, VkAccessFlags before, VkAccessFlags after, VkPipelineStageFlags until) {
  VkImageMemoryBarrier info = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = before, .dstAccessMask = after, .oldLayout = from, .newLayout = to,
                               .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = image,
                               .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
  vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TRANSFER_BIT, until, 0, 0, 0, 0, 0, 1, &info);
}

// `target` is ready to be written to, and stays so. A panel is drawn for a window 1080 rows high.
void vk_show_overlays(VkCommandBuffer commands, VkImage target, VkExtent2D size) {
  for (int which = 0; which < OVERLAYS; which++) {
    unsigned version = panels[which].version, before = version;
    int width = 0, height = 0;
    Ring *copy = &panels[which].copies[panels[which].next % PANEL_COPIES];
    if (!port_on()) return;
    if (!panels[which].image) {
      vk_create_image(VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, 1000, 720, 1, &panels[which].image, &panels[which].memory);
      for (int i = 0; i < PANEL_COPIES; i++) panels[which].copies[i] = vk_create_ring(OVERLAY_MOST_PIXELS * 4, VK_BUFFER_USAGE_TRANSFER_SRC_BIT);
    }
    if (!overlay_take(which, (uint32_t *)copy->mapped, &version, &width, &height)) continue;
    if (version != before) {
      turn(commands, panels[which].image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
      VkBufferImageCopy region = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {(uint32_t)width, (uint32_t)height, 1}};
      vkCmdCopyBufferToImage(commands, copy->buffer, panels[which].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
      turn(commands, panels[which].image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
           VK_PIPELINE_STAGE_TRANSFER_BIT);
      panels[which].version = version, panels[which].next++;
    }
    float scale = (float)size.height / 1080;
    if (width * scale > size.width * 0.94f) scale = size.width * 0.94f / width;
    int across = (int)(width * scale), down = (int)(height * scale);
    if (across < 1 || down < 1) continue;
    int x = which == OVERLAY_MENU ? ((int)size.width - across) / 2 : 0, y = which == OVERLAY_MENU ? ((int)size.height - down) / 2 : 0;
    VkImageBlit blit = {.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                        .srcOffsets = {{0, 0, 0}, {width, height, 1}}, .dstOffsets = {{x, y, 0}, {x + across, y + down, 1}}};
    vkCmdBlitImage(commands, panels[which].image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, target, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
  }
}

static void start(void) {
  if (!pool) {
    VkCommandPoolCreateInfo info = {.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = vk.queue_family};
    vk_check(vkCreateCommandPool(vk.device, &info, 0, &pool), "creating a command pool");
    for (int i = 0; i < SHOWINGS; i++) {
      VkCommandBufferAllocateInfo buffer = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = pool, .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY, .commandBufferCount = 1};
      VkFenceCreateInfo fence = {.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT};
      VkSemaphoreCreateInfo semaphore = {.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
      vk_check(vkAllocateCommandBuffers(vk.device, &buffer, &showings[i].commands), "creating command buffers");
      vk_check(vkCreateFence(vk.device, &fence, 0, &showings[i].done), "creating a fence");
      vk_check(vkCreateSemaphore(vk.device, &semaphore, 0, &showings[i].acquired), "creating a semaphore");
    }
  }
  if (pictures_size.width == vk.swap_extent.width && pictures_size.height == vk.swap_extent.height) return;
  vkDeviceWaitIdle(vk.device);
  for (int i = 0; i < PICTURES; i++) {
    if (pictures[i].image) vkDestroyImage(vk.device, pictures[i].image, 0), vkFreeMemory(vk.device, pictures[i].memory, 0);
    memset(&pictures[i], 0, sizeof pictures[i]);
  }
  pictures_size = vk.swap_extent;
  newest = -1;
}

// Keeps `source`'s area, stretched to the window, in the frame's commands. The source is
// ready to be read.
void vk_show_keep(VkCommandBuffer commands, VkImage source, const VkOffset3D from[2], const VkOffset3D to[2]) {
  if (!vk.swapchain) return;
  start();
  int chosen = (newest + 1) % PICTURES;
  Picture *picture = &pictures[chosen];
  if (!picture->image) {
    vk_create_image(COLOR_FORMAT, VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, pictures_size.width, pictures_size.height, 1, &picture->image, &picture->memory);
  }
  turn(commands, picture->image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  VkImageBlit blit = {.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                      .srcOffsets = {from[0], from[1]}, .dstOffsets = {to[0], to[1]}};
  vkCmdBlitImage(commands, source, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, picture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_LINEAR);
  turn(commands, picture->image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
       VK_PIPELINE_STAGE_TRANSFER_BIT);
  newest = chosen;
}

static int show(int which) {
  Showing *showing = &showings[next_showing % SHOWINGS];
  if (!vk.swapchain || vkGetFenceStatus(vk.device, showing->done) != VK_SUCCESS) return 0;  // The card is that far behind.
  uint32_t image_index = 0;
  VkResult acquired = vkAcquireNextImageKHR(vk.device, vk.swapchain, 0, showing->acquired, VK_NULL_HANDLE, &image_index);
  outdated |= acquired == VK_SUBOPTIMAL_KHR || acquired == VK_ERROR_OUT_OF_DATE_KHR;
  if (acquired != VK_SUCCESS && acquired != VK_SUBOPTIMAL_KHR) return 0;
  next_showing++;
  vk_check(vkResetFences(vk.device, 1, &showing->done), "resetting a fence");
  vk_check(vkResetCommandBuffer(showing->commands, 0), "resetting commands");
  VkCommandBufferBeginInfo begin = {.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
  vk_check(vkBeginCommandBuffer(showing->commands, &begin), "starting commands");
  VkImage window = vk.swap_images[image_index];
  turn(showing->commands, window, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  // A blit rather than a copy, as the window may order its colors otherwise.
  VkOffset3D none = {0, 0, 0}, all = {(int32_t)pictures_size.width, (int32_t)pictures_size.height, 1};
  VkImageBlit blit = {.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                      .srcOffsets = {none, all}, .dstOffsets = {none, all}};
  vkCmdBlitImage(showing->commands, pictures[which].image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, window, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &blit, VK_FILTER_NEAREST);
  turn(showing->commands, window, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT);
  vk_show_overlays(showing->commands, window, vk.swap_extent);
  turn(showing->commands, window, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR, VK_ACCESS_TRANSFER_WRITE_BIT, 0, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT);
  vk_check(vkEndCommandBuffer(showing->commands), "finishing commands");
  VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
  VkSubmitInfo info = {.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO, .waitSemaphoreCount = 1, .pWaitSemaphores = &showing->acquired, .pWaitDstStageMask = &stage,
                       .commandBufferCount = 1, .pCommandBuffers = &showing->commands, .signalSemaphoreCount = 1, .pSignalSemaphores = &vk.swap_done[image_index]};
  vk_check(vkQueueSubmit(vk.queue, 1, &info, showing->done), "submitting commands");
  VkPresentInfoKHR present = {.sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &vk.swap_done[image_index],
                              .swapchainCount = 1, .pSwapchains = &vk.swapchain, .pImageIndices = &image_index};
  TIMELINE_BEGIN("to the display");
  VkResult presented = vkQueuePresentKHR(vk.queue, &present);
  TIMELINE_END("to the display");
  outdated |= presented == VK_SUBOPTIMAL_KHR || presented == VK_ERROR_OUT_OF_DATE_KHR;
  return 1;
}

int vk_show_again(void) { return newest >= 0 && show(newest); }

int vk_show_outdated(void) {
  int was = outdated;
  outdated = 0;
  return was;
}
