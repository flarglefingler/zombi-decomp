// The frames in flight (Frames.h).
#include "Render/Vulkan/Frame/Frames.h"

namespace Host::Render::Vulkan {

bool Frames::create(Context& context, Allocator& allocator, const FramesOptions& options, std::string& error) {
    context_ = &context;
    diagnostic_ = options.diagnostic;
    const FunctionTable& calls = context.functions;
    for (u32 i = 0; i < kFramesInFlight; i++) {
        Frame& frame = frames_[i];
        frame.index = i;
        VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        poolInfo.queueFamilyIndex = context.queueFamily;
        VkCommandBufferAllocateInfo bufferInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        bufferInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        bufferInfo.commandBufferCount = 1;
        VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;  // the first begin() does not wait
        VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        if (calls.vkCreateCommandPool(context.device, &poolInfo, nullptr, &frame.pool) != VK_SUCCESS ||
            (bufferInfo.commandPool = frame.pool,
             calls.vkAllocateCommandBuffers(context.device, &bufferInfo, &frame.commands) != VK_SUCCESS) ||
            calls.vkCreateFence(context.device, &fenceInfo, nullptr, &frame.fence) != VK_SUCCESS ||
            calls.vkCreateSemaphore(context.device, &semaphoreInfo, nullptr, &frame.imageAvailable) != VK_SUCCESS) {
            error = "the frame's command pool, fence or semaphore could not be made";
            return false;
        }
        if (!frame.constants.create(context, allocator, options.constantCapacity) ||
            !frame.staging.create(allocator, options.stagingCapacity)) {
            error = "the frame's constant ring or staging buffer could not be made";
            return false;
        }
        frame.descriptors.create(context, options.descriptorSetsPerPool);
    }
    return true;
}

void Frames::destroy() {
    if (!context_) return;
    waitIdle();
    const FunctionTable& calls = context_->functions;
    for (Frame& frame : frames_) {
        for (auto& destroy : frame.retired_) destroy();
        frame.retired_.clear();
        frame.descriptors.destroy();
        frame.staging.destroy();
        frame.constants.destroy();
        if (frame.imageAvailable) calls.vkDestroySemaphore(context_->device, frame.imageAvailable, nullptr);
        if (frame.fence) calls.vkDestroyFence(context_->device, frame.fence, nullptr);
        if (frame.pool) calls.vkDestroyCommandPool(context_->device, frame.pool, nullptr);  // frees its command buffer
        frame = Frame();
    }
    context_ = nullptr;
}

Frame& Frames::begin() {
    const FunctionTable& calls = context_->functions;
    Frame& frame = frames_[next_];
    wait(frame);
    // The GPU is done with this frame's last use: everything it owned is free again
    frame.constants.reset();
    frame.staging.reset();
    frame.descriptors.reset();
    for (auto& destroy : frame.retired_) destroy();
    frame.retired_.clear();
    check(calls.vkResetCommandPool(context_->device, frame.pool, 0), "vkResetCommandPool", frame);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    check(calls.vkBeginCommandBuffer(frame.commands, &begin), "vkBeginCommandBuffer", frame);
    frame.number = ++counter_;
    frame.submitted_ = false;
    next_ = (next_ + 1) % kFramesInFlight;
    return frame;
}

bool Frames::submit(Frame& frame, bool waitImageAvailable, VkSemaphore signal) {
    const FunctionTable& calls = context_->functions;
    frame.constants.flush();
    frame.staging.flush();
    if (calls.vkEndCommandBuffer(frame.commands) != VK_SUCCESS) return false;
    // The fence is reset only now that the frame will be submitted, so a begun frame that is cancelled leaves it signalled
    check(calls.vkResetFences(context_->device, 1, &frame.fence), "vkResetFences", frame);
    VkSemaphoreSubmitInfo wait{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    wait.semaphore = frame.imageAvailable;
    wait.stageMask = kAcquireStage;
    VkSemaphoreSubmitInfo signalInfo{VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO};
    signalInfo.semaphore = signal;
    signalInfo.stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    VkCommandBufferSubmitInfo commandInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO};
    commandInfo.commandBuffer = frame.commands;
    VkSubmitInfo2 submit{VK_STRUCTURE_TYPE_SUBMIT_INFO_2};
    submit.waitSemaphoreInfoCount = waitImageAvailable ? 1 : 0;
    submit.pWaitSemaphoreInfos = &wait;
    submit.commandBufferInfoCount = 1;
    submit.pCommandBufferInfos = &commandInfo;
    submit.signalSemaphoreInfoCount = signal ? 1 : 0;
    submit.pSignalSemaphoreInfos = &signalInfo;
    const VkResult result = calls.vkQueueSubmit2(context_->queue, 1, &submit, frame.fence);
    check(result, "vkQueueSubmit2", frame);
    frame.submitted_ = result == VK_SUCCESS;
    return frame.submitted_;
}

void Frames::cancel(Frame& frame) {
    context_->functions.vkEndCommandBuffer(frame.commands);
    // The slot comes round again at once
    next_ = frame.index;
    counter_--;
}

void Frames::check(VkResult result, const char* operation, const Frame& frame) const {
    if (result == VK_SUCCESS) return;
    const std::string message = std::string("Vulkan: ") + operation + " failed (VkResult " +
        std::to_string(result) + ") on frame " + std::to_string(frame.number) + ", slot " + std::to_string(frame.index);
    if (diagnostic_) diagnostic_(message.c_str());
    throw Gear::LoadError(message);
}

void Frames::wait(Frame& frame) {
    // A timeout does not release any GPU resources. Retry the same fence,
    // reporting prolonged stalls without flooding the log or reusing the slot.
    for (u64 retries = 0;; ++retries) {
        const VkResult result = context_->functions.vkWaitForFences(context_->device, 1, &frame.fence, VK_TRUE, 2000000000ULL);
        if (result != VK_TIMEOUT) {
            check(result, "vkWaitForFences", frame);
            return;
        }
        if (diagnostic_ && retries % 15 == 0) {
            const std::string message = "Vulkan: GPU fence still pending for frame " + std::to_string(frame.number) +
                ", slot " + std::to_string(frame.index) + ", last frame begun " + std::to_string(counter_) +
                ", timeouts " + std::to_string(retries + 1);
            diagnostic_(message.c_str());
        }
    }
}

void Frames::waitIdle() { context_->functions.vkDeviceWaitIdle(context_->device); }

}  // namespace Host::Render::Vulkan
