// Copyright 2026 EmuCoreD
// Licensed under GPLv2 or any later version
// Refer to the misc/licenses/gplv2.txt file included.

#include <algorithm>
#include "video_core/renderer_vulkan/vk_common.h"

#define LIBRA_RUNTIME_VULKAN
#include "video_core/shader_preset.h"

#include "video_core/renderer_vulkan/vk_instance.h"
#include "video_core/renderer_vulkan/vk_present_window.h"
#include "video_core/renderer_vulkan/vk_scheduler.h"
#include "video_core/renderer_vulkan/vk_shader_chain.h"

#include <vk_mem_alloc.h>

namespace Vulkan {

namespace {

namespace Preset = VideoCore::ShaderPreset;

struct Functions {
    PFN_libra_vk_filter_chain_create_deferred create;
    PFN_libra_vk_filter_chain_frame frame;
    PFN_libra_vk_filter_chain_free free;

    explicit operator bool() const {
        return create && frame && free;
    }
};

const Functions& Library() {
    static const Functions functions{
        Preset::Find<PFN_libra_vk_filter_chain_create_deferred>(
            "libra_vk_filter_chain_create_deferred"),
        Preset::Find<PFN_libra_vk_filter_chain_frame>("libra_vk_filter_chain_frame"),
        Preset::Find<PFN_libra_vk_filter_chain_free>("libra_vk_filter_chain_free"),
    };
    return functions;
}

vk::ImageMemoryBarrier Transition(vk::Image image, vk::ImageLayout from, vk::ImageLayout to,
                                  vk::AccessFlags src_access, vk::AccessFlags dst_access) {
    return {
        .srcAccessMask = src_access,
        .dstAccessMask = dst_access,
        .oldLayout = from,
        .newLayout = to,
        .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = image,
        .subresourceRange{
            .aspectMask = vk::ImageAspectFlagBits::eColor,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        },
    };
}

} // Anonymous namespace

struct ShaderChain::Slot {
    libra_vk_filter_chain_t chain{};
    Frame source{};
    Frame output{};
    std::size_t frame_count{};
};

ShaderChain::ShaderChain(const Instance& instance_, Scheduler& scheduler_,
                         PresentWindow& present_window_)
    : instance{instance_}, scheduler{scheduler_}, present_window{present_window_} {}

ShaderChain::~ShaderChain() {
    Clear();
}

bool ShaderChain::Update() {
    if (generation != Preset::Generation()) {
        Clear();
        const auto selection = Preset::Current();
        generation = selection.generation;
        enabled = !selection.path.empty() && Library();
        failed = false;
    }
    return enabled && !failed;
}

Frame* ShaderChain::PrepareSource(std::size_t index, u32 width, u32 height, u32 out_width,
                                  u32 out_height) {
    if (failed || width == 0 || height == 0 || out_width == 0 || out_height == 0) {
        return nullptr;
    }
    auto& slot = slots[index];
    if (!slot) {
        const auto selection = Preset::Current();
        const auto preset = Preset::Load(selection.path);
        if (!preset) {
            failed = true;
            return nullptr;
        }
        slot = std::make_unique<Slot>();
        scheduler.Record([this, preset, slot = slot.get()](vk::CommandBuffer cmdbuf) {
            const libra_device_vk_t device{
                .physical_device = instance.GetPhysicalDevice(),
                .instance = instance.GetInstance(),
                .device = instance.GetDevice(),
                .queue = instance.GetGraphicsQueue(),
                .entry = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr,
            };
            const filter_chain_vk_opt_t options{
                .version = LIBRASHADER_CURRENT_VERSION,
                .frames_in_flight = 4,
                .force_no_mipmaps = false,
                .use_dynamic_rendering = false,
                .disable_cache = false,
            };
            auto owned_preset = preset;
            if (!Preset::Succeeded(
                    Library().create(&owned_preset, device, cmdbuf, &options, &slot->chain),
                    "Building the shader preset")) {
                slot->chain = nullptr;
                failed = true;
            }
        });
        // The textures of a preset have to be uploaded before its first use.
        scheduler.Finish();
        if (failed) {
            return nullptr;
        }
    }

    const bool resize_source = slot->source.width != width || slot->source.height != height;
    const bool resize_output = slot->output.width != out_width || slot->output.height != out_height;
    if (resize_source || resize_output) {
        scheduler.Finish();
        if (resize_source) {
            present_window.RecreateFrame(&slot->source, width, height);
        }
        if (resize_output) {
            present_window.RecreateFrame(&slot->output, out_width, out_height);
        }
    }
    return &slot->source;
}

void ShaderChain::Apply(std::size_t index, const Frame* target,
                        const Common::Rectangle<u32>& rect) {
    Slot* const slot = slots[index].get();
    // A blit may not leave the target.
    const u32 copy_width =
        std::min(slot->output.width, target->width - std::min(rect.left, target->width));
    const u32 copy_height =
        std::min(slot->output.height, target->height - std::min(rect.top, target->height));
    if (copy_width == 0 || copy_height == 0) {
        return;
    }

    scheduler.Record([this, chain = slot->chain, count = slot->frame_count++,
                      source = slot->source.image, source_width = slot->source.width,
                      source_height = slot->source.height, output = slot->output.image,
                      output_width = slot->output.width, output_height = slot->output.height,
                      target = target->image, left = rect.left, top = rect.top, copy_width,
                      copy_height,
                      format = present_window.GetSurfaceFormat()](vk::CommandBuffer cmdbuf) {
        using Access = vk::AccessFlagBits;
        using ImageLayout = vk::ImageLayout;
        using Stage = vk::PipelineStageFlagBits;

        const std::array before = {
            Transition(source, ImageLayout::eTransferSrcOptimal,
                       ImageLayout::eShaderReadOnlyOptimal, Access::eColorAttachmentWrite,
                       Access::eShaderRead | Access::eTransferRead),
            Transition(output, ImageLayout::eUndefined, ImageLayout::eColorAttachmentOptimal, {},
                       Access::eColorAttachmentWrite),
        };
        cmdbuf.pipelineBarrier(
            Stage::eColorAttachmentOutput | Stage::eTransfer,
            Stage::eFragmentShader | Stage::eTransfer | Stage::eColorAttachmentOutput,
            vk::DependencyFlagBits::eByRegion, {}, {}, before);

        const auto vk_format = static_cast<VkFormat>(format);
        const libra_image_vk_t input_image{source, vk_format, source_width, source_height};
        const libra_image_vk_t output_image{output, vk_format, output_width, output_height};
        const libra_viewport_t viewport{0.0f, 0.0f, output_width, output_height};
        auto chain_handle = chain;
        if (!Preset::Succeeded(Library().frame(&chain_handle, cmdbuf, count, input_image, output_image,
                                               &viewport, nullptr, nullptr),
                               "Running the shader preset")) {
            // The plain picture is already in place.
            failed = true;
            return;
        }

        const std::array copy_barriers = {
            Transition(output, ImageLayout::eColorAttachmentOptimal,
                       ImageLayout::eTransferSrcOptimal, Access::eColorAttachmentWrite,
                       Access::eTransferRead),
            Transition(target, ImageLayout::eTransferSrcOptimal, ImageLayout::eTransferDstOptimal,
                       Access::eColorAttachmentWrite | Access::eTransferWrite,
                       Access::eTransferWrite),
        };
        cmdbuf.pipelineBarrier(Stage::eColorAttachmentOutput | Stage::eTransfer, Stage::eTransfer,
                               vk::DependencyFlagBits::eByRegion, {}, {}, copy_barriers);

        const vk::ImageSubresourceLayers layers{
            .aspectMask = vk::ImageAspectFlagBits::eColor,
            .mipLevel = 0,
            .baseArrayLayer = 0,
            .layerCount = 1,
        };
        const vk::ImageCopy region{
            .srcSubresource = layers,
            .srcOffset = {0, 0, 0},
            .dstSubresource = layers,
            .dstOffset = {static_cast<s32>(left), static_cast<s32>(top), 0},
            .extent = {copy_width, copy_height, 1},
        };
        cmdbuf.copyImage(output, ImageLayout::eTransferSrcOptimal, target,
                         ImageLayout::eTransferDstOptimal, region);

        // Also keeps the next frame from drawing into the source while this one still reads it.
        cmdbuf.pipelineBarrier(Stage::eFragmentShader | Stage::eTransfer,
                               Stage::eColorAttachmentOutput | Stage::eTransfer,
                               vk::DependencyFlagBits::eByRegion, {}, {},
                               Transition(target, ImageLayout::eTransferDstOptimal,
                                          ImageLayout::eTransferSrcOptimal, Access::eTransferWrite,
                                          Access::eTransferRead));
    });
}

void ShaderChain::Clear() {
    if (std::ranges::none_of(slots, [](const auto& slot) { return slot != nullptr; })) {
        return;
    }
    scheduler.Finish();
    for (auto& slot : slots) {
        if (!slot) {
            continue;
        }
        if (slot->chain) {
            Preset::Succeeded(Library().free(&slot->chain), "Freeing the shader preset");
        }
        DestroyFrame(slot->source);
        DestroyFrame(slot->output);
        slot.reset();
    }
}

void ShaderChain::DestroyFrame(Frame& frame) {
    if (!frame.image) {
        return;
    }
    const vk::Device device = instance.GetDevice();
    device.destroyFramebuffer(frame.framebuffer);
    device.destroyImageView(frame.image_view);
    vmaDestroyImage(instance.GetAllocator(), frame.image, frame.allocation);
}

} // namespace Vulkan
