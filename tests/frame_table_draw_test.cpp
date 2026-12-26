// The frame through the display's colour table (display_table.cpp), both ways
// it is made: the compute pass over a copy of it (Apply), and the frame drawn
// through the table (Draw, MW2_FRAME_DRAWN), the default on a Mali and an
// Adreno. Before a Vulkan driver, every pixel read back:
//
//   * each way, the shown image is every channel's entry of the table, so the
//     two show the same picture;
//   * the frame drawn from is left as it was: a title samples its front
//     buffer in the next frame;
//   * a later frame, into the same images with another table, is right too.
//
// Every value of a channel is in the frame, in each of the channels, so the
// drawing shader's sixteen-bit floats are held to all 256 of them.
//
// It needs a Vulkan device the renderer would take (Mesa's lavapipe will do:
// VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json), and is skipped where
// there is none.
#include "crash.h"
#include "display_table.h"
#include "pipeline.h"
#include "platform.h"
#include "recorder.h"
#include "report.h"
#include "util.h"
#include "gpu/gpu.h"

#include <vulkan/vulkan.h>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

// What pipeline.cpp and recorder.cpp ask of the rest of the runtime.
uint32_t platform::CoreCount(ThreadAffinityRole) { return 0; }
void platform::SetThreadAffinity(ThreadAffinityRole, uint32_t) {}
void crash::RegisterThread(const char*) {}
bool report::TimesKept() { return false; }
report::Timed::Timed(Time what) : time(what) {}
report::Timed::~Timed() {}

namespace
{
    uint32_t g_table[256];
}

bool gpu::DisplayColourTable(uint32_t out[256])
{
    std::memcpy(out, g_table, sizeof g_table);
    return true;
}

namespace
{
    constexpr int kSkipped = 77;
    constexpr uint32_t kWidth = 256, kHeight = 24, kBytes = kWidth * kHeight * 4;

    int g_failures = 0;

    void Check(bool ok, const std::string& what)
    {
        if (ok) return;
        g_failures++;
        std::printf("FAILED: %s\n", what.c_str());
    }

    void Need(VkResult result, const char* what)
    {
        if (result == VK_SUCCESS) return;
        std::printf("FAILED: %s (%d)\n", what, int(result));
        std::exit(1);
    }

    VkDevice device;
    VkPhysicalDeviceMemoryProperties memory;

    VkDeviceMemory Allocate(const VkMemoryRequirements& needs, VkMemoryPropertyFlags want)
    {
        VkMemoryAllocateInfo info{ VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
        info.allocationSize = needs.size;
        info.memoryTypeIndex = vk::util::FindMemory(memory, needs.memoryTypeBits, want);
        VkDeviceMemory made = VK_NULL_HANDLE;
        Need(info.memoryTypeIndex == UINT32_MAX ? VK_ERROR_OUT_OF_DEVICE_MEMORY
                                                : vkAllocateMemory(device, &info, nullptr, &made), "vkAllocateMemory");
        return made;
    }

    struct Image
    {
        VkImage image = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkImageView view = VK_NULL_HANDLE;

        void Make()
        {
            VkImageCreateInfo info{ VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
            info.imageType = VK_IMAGE_TYPE_2D;
            info.format = VK_FORMAT_R8G8B8A8_UNORM;
            info.extent = { kWidth, kHeight, 1 };
            info.mipLevels = info.arrayLayers = 1;
            info.samples = VK_SAMPLE_COUNT_1_BIT;
            info.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT |
                         VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            Need(vkCreateImage(device, &info, nullptr, &image), "vkCreateImage");
            VkMemoryRequirements needs{};
            vkGetImageMemoryRequirements(device, image, &needs);
            memory = Allocate(needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
            Need(vkBindImageMemory(device, image, memory, 0), "vkBindImageMemory");
            VkImageViewCreateInfo of{ VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
            of.image = image;
            of.viewType = VK_IMAGE_VIEW_TYPE_2D;
            of.format = info.format;
            of.subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 };
            Need(vkCreateImageView(device, &of, nullptr, &view), "vkCreateImageView");
        }

        void Destroy()
        {
            vkDestroyImageView(device, view, nullptr);
            vkDestroyImage(device, image, nullptr);
            vkFreeMemory(device, memory, nullptr);
        }
    };

    struct HostBuffer
    {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        uint8_t* bytes = nullptr;

        void Make()
        {
            VkBufferCreateInfo info{ VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
            info.size = kBytes;
            info.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
            Need(vkCreateBuffer(device, &info, nullptr, &buffer), "vkCreateBuffer");
            VkMemoryRequirements needs{};
            vkGetBufferMemoryRequirements(device, buffer, &needs);
            memory = Allocate(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            Need(vkBindBufferMemory(device, buffer, memory, 0), "vkBindBufferMemory");
            Need(vkMapMemory(device, memory, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&bytes)), "vkMapMemory");
        }

        void Destroy()
        {
            vkDestroyBuffer(device, buffer, nullptr);
            vkFreeMemory(device, memory, nullptr);
        }
    };

    const VkBufferImageCopy kWhole{ 0, 0, 0, { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, { 0, 0, 0 }, { kWidth, kHeight, 1 } };

    void Move(VkCommandBuffer command, VkImage image, VkImageLayout from, VkImageLayout to)
    {
        vk::util::Barrier(command, image, VK_IMAGE_ASPECT_COLOR_BIT, from, to,
                          VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                          VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT);
    }

    // `from` is the layout the image must have been left in.
    void ReadBack(VkCommandBuffer command, const Image& image, VkImageLayout from, const HostBuffer& to)
    {
        Move(command, image.image, from, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
        vkCmdCopyImageToBuffer(command, image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, to.buffer, 1, &kWhole);
        Move(command, image.image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, from);
    }

    // The frame's pixels: each channel goes through all its values along a
    // row, none in step with another.
    void Fill(uint8_t* bytes, uint32_t frame)
    {
        for (uint32_t y = 0; y < kHeight; y++)
            for (uint32_t x = 0; x < kWidth; x++)
            {
                uint8_t* p = bytes + (y * kWidth + x) * 4;
                p[0] = uint8_t(x + y * 7 + frame);
                p[1] = uint8_t(x * 3 + y * 29 + 11);
                p[2] = uint8_t(255 - x + y * 5);
                p[3] = uint8_t(x * 5 + y * 13 + 101);
            }
    }

    // A table of ten bits a channel, red highest, another for each frame.
    void FillTable(uint32_t frame)
    {
        for (uint32_t i = 0; i < 256; i++)
        {
            const uint32_t red = (i * 4 + frame * 31) & 1023, green = 1023 - i * 4, blue = i * i / 64 & 1023;
            g_table[i] = red << 20 | green << 10 | blue;
        }
    }

    uint8_t Through(uint32_t value, uint32_t shift)
    {
        return uint8_t(((g_table[value] >> shift & 1023) * 255 + 511) / 1023);
    }

    uint32_t Differ(const uint8_t* a, const uint8_t* b)
    {
        uint32_t count = 0;
        for (uint32_t i = 0; i < kBytes; i++) count += a[i] != b[i];
        return count;
    }
}

int main()
{
    if (!vk::pipeline::Initialise())
    {
        std::printf("the frame through the colour table, drawn: skipped, no Vulkan device the renderer takes\n");
        return kSkipped;
    }
    device = static_cast<VkDevice>(vk::pipeline::Device());
    vkGetPhysicalDeviceMemoryProperties(static_cast<VkPhysicalDevice>(vk::pipeline::PhysicalDevice()), &memory);
    const VkQueue queue = static_cast<VkQueue>(vk::pipeline::Queue());

    Image source, shown;
    for (Image* image : { &source, &shown }) image->Make();
    HostBuffer frame, readSource, readShown;
    for (HostBuffer* buffer : { &frame, &readSource, &readShown }) buffer->Make();

    VkCommandPoolCreateInfo poolInfo{ VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    poolInfo.queueFamilyIndex = vk::pipeline::QueueFamily();
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    VkCommandPool pool = VK_NULL_HANDLE;
    Need(vkCreateCommandPool(device, &poolInfo, nullptr, &pool), "vkCreateCommandPool");
    VkCommandBufferAllocateInfo allocate{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    allocate.commandPool = pool;
    allocate.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocate.commandBufferCount = 1;
    VkCommandBuffer command = VK_NULL_HANDLE;
    Need(vkAllocateCommandBuffers(device, &allocate, &command), "vkAllocateCommandBuffers");

    bool drawn = true;
    for (const bool draw : { false, true })
    {
        if (draw) vk::display::WillDraw();
        for (uint32_t number = 0; number < 3 && drawn; number++)
        {
            const std::string which = std::string(draw ? "drawn" : "compute pass") + ", frame " + std::to_string(number);
            Fill(frame.bytes, number);
            FillTable(number);
            for (HostBuffer* buffer : { &readSource, &readShown }) std::memset(buffer->bytes, 0xCD, kBytes);

            VkCommandBufferBeginInfo begin{ VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
            Need(vkBeginCommandBuffer(command, &begin), "vkBeginCommandBuffer");
            vk::record::Into(command);
            const Image& filled = draw ? source : shown;
            Move(command, filled.image, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
            vkCmdCopyBufferToImage(command, frame.buffer, filled.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &kWhole);
            if (draw)
            {
                Move(command, source.image, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
                drawn = vk::display::Draw(source.view, shown.image, kWidth, kHeight);
                ReadBack(command, source, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, readSource);
                if (drawn) ReadBack(command, shown, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, readShown);
            }
            else
            {
                vk::display::Apply(shown.image, kWidth, kHeight, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
                ReadBack(command, shown, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, readShown);
            }

            VkMemoryBarrier host{ VK_STRUCTURE_TYPE_MEMORY_BARRIER };
            host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
            vkCmdPipelineBarrier(command, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host,
                                 0, nullptr, 0, nullptr);
            Need(vkEndCommandBuffer(command), "vkEndCommandBuffer");
            VkSubmitInfo submit{ VK_STRUCTURE_TYPE_SUBMIT_INFO };
            submit.commandBufferCount = 1;
            submit.pCommandBuffers = &command;
            Need(vkQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE), "vkQueueSubmit");
            Need(vkQueueWaitIdle(queue), "vkQueueWaitIdle");
            if (!drawn) break;

            std::vector<uint8_t> wanted(kBytes);
            for (uint32_t i = 0; i < kBytes; i += 4)
            {
                wanted[i + 0] = Through(frame.bytes[i + 0], 20);
                wanted[i + 1] = Through(frame.bytes[i + 1], 10);
                wanted[i + 2] = Through(frame.bytes[i + 2], 0);
                wanted[i + 3] = frame.bytes[i + 3];
            }
            auto same = [&](const HostBuffer& got, const uint8_t* want, const char* what) {
                const uint32_t bytes = Differ(got.bytes, want);
                Check(!bytes, which + ": " + what + ", " + std::to_string(bytes) + " bytes differ");
            };
            same(readShown, wanted.data(), "the shown image is the table's");
            if (draw) same(readSource, frame.bytes, "the frame drawn from is as it was");
        }
        vk::display::Shutdown();
    }
    if (g_failures) std::printf("%d failures on %s\n", g_failures, vk::pipeline::DeviceName());
    else if (!drawn)
        std::printf("the frame through the colour table, drawn: skipped, %s has no dynamic rendering\n", vk::pipeline::DeviceName());
    else std::printf("the frame through the colour table, both ways: ok on %s\n", vk::pipeline::DeviceName());

    vkDestroyCommandPool(device, pool, nullptr);
    for (Image* image : { &source, &shown }) image->Destroy();
    for (HostBuffer* buffer : { &frame, &readSource, &readShown }) buffer->Destroy();
    vk::pipeline::Shutdown();
    return g_failures ? 1 : drawn ? 0 : kSkipped;
}
