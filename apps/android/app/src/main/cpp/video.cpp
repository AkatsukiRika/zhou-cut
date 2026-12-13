#define VK_USE_PLATFORM_ANDROID_KHR
#include <vulkan/vulkan.h>
#include <android/hardware_buffer_jni.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include <cstring>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
constexpr uint32_t vertex[] = {
#include "vert.inc"
};
constexpr uint32_t fragment[] = {
#include "frag.inc"
};

constexpr uint32_t compute[] = {
#include "comp.inc"
};
constexpr size_t pixels = 1920 * 1080;
constexpr size_t frameBytes = pixels * 3 / 2;

void check(VkResult result, const char* call) {
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
        throw std::runtime_error(std::string(call) + " " + std::to_string(result));
}
#define VK(call) check((call), #call)
#define LOG(...) __android_log_print(ANDROID_LOG_INFO, "ZhouVideo", __VA_ARGS__)

const VkImageSubresourceRange color{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
const VkFormat rgba = VK_FORMAT_R8G8B8A8_UNORM;

struct Target {
    VkImageView view{};
    VkFramebuffer framebuffer{};
    VkSemaphore ready{};
};

// 一个工作线程独占。每次提交都等 fence 后才归还 Image，故只需一套命令和描述符。
struct Session {
    VkInstance instance{};
    VkSurfaceKHR surface{};
    VkPhysicalDevice gpu{};
    uint32_t family{};
    VkDevice device{};
    VkQueue queue{};
    VkSwapchainKHR chain{};
    VkExtent2D size{};
    std::vector<Target> targets;
    VkRenderPass pass{};
    VkCommandPool pool{};
    VkCommandBuffer commands{};
    VkFence fence{};
    VkSamplerYcbcrConversion conversion{};
    VkSampler sampler{};
    VkDescriptorSetLayout layout{};
    VkDescriptorPool descriptors{};
    VkDescriptorSet set{};
    VkPipelineLayout pipelineLayout{};
    VkPipeline pipeline{};
    VkShaderModule vert{}, frag{};
    uint64_t externalFormat{};
    VkBuffer output{};
    VkDeviceMemory outputMemory{};
    void* mapped{};
    PFN_vkGetAndroidHardwareBufferPropertiesANDROID properties{};

    void open(ANativeWindow* window);
    void openScreen();
    void openOutput();
    void setup(const VkAndroidHardwareBufferFormatPropertiesANDROID& format);
    void draw(AHardwareBuffer* buffer, int width, int height, float gain, float bias);
    ~Session() {
        if (device) {
            vkDeviceWaitIdle(device);
            vkDestroyCommandPool(device, pool, nullptr);
            vkDestroyFence(device, fence, nullptr);
            for (auto& t : targets) {
                vkDestroySemaphore(device, t.ready, nullptr);
                vkDestroyFramebuffer(device, t.framebuffer, nullptr);
                vkDestroyImageView(device, t.view, nullptr);
            }
            vkDestroyPipeline(device, pipeline, nullptr);
            vkDestroyShaderModule(device, vert, nullptr);
            vkDestroyShaderModule(device, frag, nullptr);
            vkDestroyPipelineLayout(device, pipelineLayout, nullptr);
            vkDestroyDescriptorPool(device, descriptors, nullptr);
            vkDestroyDescriptorSetLayout(device, layout, nullptr);
            vkDestroySampler(device, sampler, nullptr);
            vkDestroySamplerYcbcrConversion(device, conversion, nullptr);
            vkDestroyRenderPass(device, pass, nullptr);
            if (mapped) vkUnmapMemory(device, outputMemory);
            vkDestroyBuffer(device, output, nullptr);
            vkFreeMemory(device, outputMemory, nullptr);
            vkDestroySwapchainKHR(device, chain, nullptr);
            vkDestroyDevice(device, nullptr);
        }
        if (instance) {
            vkDestroySurfaceKHR(instance, surface, nullptr);
            vkDestroyInstance(instance, nullptr);
        }
    }
};

void Session::open(ANativeWindow* window) {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = VK_API_VERSION_1_1;
    const char* extensions[] = {"VK_KHR_surface", "VK_KHR_android_surface"};
    VkInstanceCreateInfo info{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    info.enabledExtensionCount = 2;
    info.ppEnabledExtensionNames = extensions;
    VK(vkCreateInstance(&info, nullptr, &instance));
    VkAndroidSurfaceCreateInfoKHR android{VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    android.window = window;
    if (window) VK(vkCreateAndroidSurfaceKHR(instance, &android, nullptr, &surface));
    uint32_t count = 1;
    auto result = vkEnumeratePhysicalDevices(instance, &count, &gpu);
    if (!count || result < 0) throw std::runtime_error("无 Vulkan 设备");
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(gpu, &count, families.data());
    for (; family < count; ++family) {
        VkBool32 supported = VK_TRUE;
        if (surface) VK(vkGetPhysicalDeviceSurfaceSupportKHR(gpu, family, surface, &supported));
        if (supported && (families[family].queueFlags & (surface ? VK_QUEUE_GRAPHICS_BIT : VK_QUEUE_COMPUTE_BIT))) break;
    }
    if (family == count) throw std::runtime_error("无可用的显示队列");

    float priority = 1;
    VkDeviceQueueCreateInfo q{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    q.queueFamilyIndex = family;
    q.queueCount = 1;
    q.pQueuePriorities = &priority;
    VkPhysicalDeviceSamplerYcbcrConversionFeatures features{
        VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SAMPLER_YCBCR_CONVERSION_FEATURES};
    features.samplerYcbcrConversion = VK_TRUE;
    const char* required[] = {"VK_KHR_swapchain", "VK_EXT_queue_family_foreign",
        "VK_ANDROID_external_memory_android_hardware_buffer"};
    VkDeviceCreateInfo d{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &features};
    d.pQueueCreateInfos = &q;
    d.queueCreateInfoCount = 1;
    d.enabledExtensionCount = 3;
    d.ppEnabledExtensionNames = required;
    VK(vkCreateDevice(gpu, &d, nullptr, &device));
    vkGetDeviceQueue(device, family, 0, &queue);
    properties = reinterpret_cast<PFN_vkGetAndroidHardwareBufferPropertiesANDROID>(
        vkGetDeviceProcAddr(device, "vkGetAndroidHardwareBufferPropertiesANDROID"));
    if (!properties) throw std::runtime_error("无法查询 AHardwareBuffer");

    VkCommandPoolCreateInfo cp{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    cp.queueFamilyIndex = family;
    VK(vkCreateCommandPool(device, &cp, nullptr, &pool));
    VkCommandBufferAllocateInfo alloc{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    alloc.commandPool = pool;
    alloc.commandBufferCount = 1;
    VK(vkAllocateCommandBuffers(device, &alloc, &commands));
    VkFenceCreateInfo f{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK(vkCreateFence(device, &f, nullptr, &fence));
    if (surface) openScreen();
    else openOutput();
}

void Session::openScreen() {
    uint32_t count;
    VkSurfaceCapabilitiesKHR caps{};
    VK(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(gpu, surface, &caps));
    VkSwapchainCreateInfoKHR sc{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    sc.surface = surface;
    sc.minImageCount = caps.minImageCount;
    sc.imageFormat = rgba;
    sc.imageColorSpace = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    sc.imageExtent = size = caps.currentExtent;
    sc.imageArrayLayers = 1;
    sc.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    sc.preTransform = VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    sc.compositeAlpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    sc.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    sc.clipped = VK_TRUE;
    VK(vkCreateSwapchainKHR(device, &sc, nullptr, &chain));
    VkAttachmentDescription attachment{};
    attachment.format = rgba;
    attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    attachment.loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    attachment.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription subpass{};
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &ref;
    VkRenderPassCreateInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    rp.attachmentCount = rp.subpassCount = 1;
    rp.pAttachments = &attachment;
    rp.pSubpasses = &subpass;
    VK(vkCreateRenderPass(device, &rp, nullptr, &pass));
    VK(vkGetSwapchainImagesKHR(device, chain, &count, nullptr));
    targets.resize(count);
    std::vector<VkImage> images(count);
    VK(vkGetSwapchainImagesKHR(device, chain, &count, images.data()));
    LOG("swapchain RGBA8 %ux%u images=%u", size.width, size.height, count);
    for (uint32_t i = 0; i < count; ++i) {
        auto& t = targets[i];
        VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        view.image = images[i];
        view.viewType = VK_IMAGE_VIEW_TYPE_2D;
        view.format = rgba;
        view.subresourceRange = color;
        VK(vkCreateImageView(device, &view, nullptr, &t.view));
        VkFramebufferCreateInfo fb{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fb.renderPass = pass;
        fb.attachmentCount = fb.layers = 1;
        fb.pAttachments = &t.view;
        fb.width = size.width;
        fb.height = size.height;
        VK(vkCreateFramebuffer(device, &fb, nullptr, &t.framebuffer));
        VkSemaphoreCreateInfo semaphore{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
        VK(vkCreateSemaphore(device, &semaphore, nullptr, &t.ready));
    }
}

// Xperia 的 Surface 编码实际用了 BT.601 矩阵。改为 GPU 直接写有限范围 I420。
void Session::openOutput() {
    VkBufferCreateInfo b{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    b.size = frameBytes;
    b.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    VK(vkCreateBuffer(device, &b, nullptr, &output));
    VkMemoryRequirements requirements;
    vkGetBufferMemoryRequirements(device, output, &requirements);
    VkPhysicalDeviceMemoryProperties types;
    vkGetPhysicalDeviceMemoryProperties(gpu, &types);
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    constexpr auto flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    int best = -1;
    for (uint32_t i = 0; i < types.memoryTypeCount; ++i) {
        auto properties = types.memoryTypes[i].propertyFlags;
        if ((requirements.memoryTypeBits & (1u << i)) && (properties & flags) == flags) {
            best = i;
            if (properties & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) break;
        }
    }
    if (best < 0) throw std::runtime_error("缺少 CPU 可读的一致性内存");
    allocation.memoryTypeIndex = best;
    VK(vkAllocateMemory(device, &allocation, nullptr, &outputMemory));
    VK(vkBindBufferMemory(device, output, outputMemory, 0));
    VK(vkMapMemory(device, outputMemory, 0, frameBytes, 0, &mapped));
}

void Session::setup(const VkAndroidHardwareBufferFormatPropertiesANDROID& format) {
    externalFormat = format.externalFormat;
    VkExternalFormatANDROID external{VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_ANDROID, nullptr, externalFormat};
    VkSamplerYcbcrConversionCreateInfo yuv{VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_CREATE_INFO, &external};
    yuv.ycbcrModel = VK_SAMPLER_YCBCR_MODEL_CONVERSION_YCBCR_709;
    yuv.ycbcrRange = VK_SAMPLER_YCBCR_RANGE_ITU_NARROW;
    yuv.components = format.samplerYcbcrConversionComponents;
    yuv.xChromaOffset = format.suggestedXChromaOffset;
    yuv.yChromaOffset = format.suggestedYChromaOffset;
    VK(vkCreateSamplerYcbcrConversion(device, &yuv, nullptr, &conversion));
    VkSamplerYcbcrConversionInfo binding{VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO, nullptr, conversion};
    VkSamplerCreateInfo s{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, &binding};
    s.addressModeU = s.addressModeV = s.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    VK(vkCreateSampler(device, &s, nullptr, &sampler));
    constexpr auto type = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    auto shaderStage = surface ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_COMPUTE_BIT;
    VkDescriptorSetLayoutBinding slots[] = {
        {0, type, 1, shaderStage, &sampler},
        {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, shaderStage, nullptr},
    };
    VkDescriptorSetLayoutCreateInfo l{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    l.bindingCount = surface ? 1 : 2;
    l.pBindings = slots;
    VK(vkCreateDescriptorSetLayout(device, &l, nullptr, &layout));
    VkDescriptorPoolSize capacity[] = {{type, 4}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1}};
    VkDescriptorPoolCreateInfo dp{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO};
    dp.maxSets = 1;
    dp.poolSizeCount = l.bindingCount;
    dp.pPoolSizes = capacity;
    VK(vkCreateDescriptorPool(device, &dp, nullptr, &descriptors));
    VkDescriptorSetAllocateInfo alloc{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
    alloc.descriptorPool = descriptors;
    alloc.descriptorSetCount = 1;
    alloc.pSetLayouts = &layout;
    VK(vkAllocateDescriptorSets(device, &alloc, &set));
    VkPushConstantRange push{shaderStage, 0, 4 * sizeof(float)};
    VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pl.setLayoutCount = pl.pushConstantRangeCount = 1;
    pl.pSetLayouts = &layout;
    pl.pPushConstantRanges = &push;
    VK(vkCreatePipelineLayout(device, &pl, nullptr, &pipelineLayout));

    auto stage = [&](const auto& code, VkShaderStageFlagBits flag, VkShaderModule& module) {
        VkShaderModuleCreateInfo m{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
        m.codeSize = sizeof(code);
        m.pCode = code;
        VK(vkCreateShaderModule(device, &m, nullptr, &module));
        VkPipelineShaderStageCreateInfo shader{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO};
        shader.stage = flag;
        shader.module = module;
        shader.pName = "main";
        return shader;
    };
    if (!surface) {
        VkDescriptorBufferInfo buffer{output, 0, frameBytes};
        VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
        write.dstSet = set;
        write.dstBinding = 1;
        write.descriptorCount = 1;
        write.descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        write.pBufferInfo = &buffer;
        vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);
        VkComputePipelineCreateInfo p{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        p.stage = stage(compute, shaderStage, frag);
        p.layout = pipelineLayout;
        VK(vkCreateComputePipelines(device, VK_NULL_HANDLE, 1, &p, nullptr, &pipeline));
        return;
    }
    VkPipelineShaderStageCreateInfo stages[] = {stage(vertex, VK_SHADER_STAGE_VERTEX_BIT, vert),
                                                stage(fragment, VK_SHADER_STAGE_FRAGMENT_BIT, frag)};
    VkPipelineVertexInputStateCreateInfo input{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkViewport viewport{0, 0, float(size.width), float(size.height), 0, 1};
    VkRect2D rect{{0, 0}, size};
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    vp.viewportCount = vp.scissorCount = 1;
    vp.pViewports = &viewport;
    vp.pScissors = &rect;
    VkPipelineRasterizationStateCreateInfo raster{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo ms{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineColorBlendAttachmentState write{};
    write.colorWriteMask = 0xf;
    VkPipelineColorBlendStateCreateInfo blend{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &write;
    VkGraphicsPipelineCreateInfo p{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
    p.stageCount = 2;
    p.pStages = stages;
    p.pVertexInputState = &input;
    p.pInputAssemblyState = &ia;
    p.pViewportState = &vp;
    p.pRasterizationState = &raster;
    p.pMultisampleState = &ms;
    p.pColorBlendState = &blend;
    p.layout = pipelineLayout;
    p.renderPass = pass;
    VK(vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &p, nullptr, &pipeline));
}

struct Input {
    VkDevice device;
    VkImage image{};
    VkDeviceMemory memory{};
    VkImageView view{};
    ~Input() {
        vkDestroyImageView(device, view, nullptr);
        vkDestroyImage(device, image, nullptr);
        vkFreeMemory(device, memory, nullptr);
    }
};

void Session::draw(AHardwareBuffer* buffer, int width, int height, float gain, float bias) {
    AHardwareBuffer_Desc desc{};
    AHardwareBuffer_describe(buffer, &desc);
    VkAndroidHardwareBufferFormatPropertiesANDROID fmt{
        VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_FORMAT_PROPERTIES_ANDROID};
    VkAndroidHardwareBufferPropertiesANDROID props{
        VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID, &fmt};
    VK(properties(device, buffer, &props));
    if (!pipeline) {
        LOG("AHB %ux%u stride=%u format=%x vk=%d external=%llu model=%d range=%d",
            desc.width, desc.height, desc.stride, desc.format, fmt.format,
            (unsigned long long)fmt.externalFormat, fmt.suggestedYcbcrModel, fmt.suggestedYcbcrRange);
        if (!fmt.externalFormat || !(fmt.formatFeatures & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT))
            throw std::runtime_error("解码缓冲不支持外部纹理采样");
        setup(fmt);
    }
    if (fmt.externalFormat != externalFormat) throw std::runtime_error("解码格式发生变化");
    Input in{device};
    VkExternalFormatANDROID ext{VK_STRUCTURE_TYPE_EXTERNAL_FORMAT_ANDROID, nullptr, externalFormat};
    VkExternalMemoryImageCreateInfo handle{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, &ext};
    handle.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
    VkImageCreateInfo img{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, &handle};
    img.imageType = VK_IMAGE_TYPE_2D;
    img.extent = {desc.width, desc.height, 1};
    img.mipLevels = img.arrayLayers = 1;
    img.samples = VK_SAMPLE_COUNT_1_BIT;
    img.usage = VK_IMAGE_USAGE_SAMPLED_BIT;
    VK(vkCreateImage(device, &img, nullptr, &in.image));
    VkImportAndroidHardwareBufferInfoANDROID import{
        VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID, nullptr, buffer};
    VkMemoryDedicatedAllocateInfo dedicated{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, &import};
    dedicated.image = in.image;
    VkMemoryAllocateInfo mem{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &dedicated};
    mem.allocationSize = props.allocationSize;
    if (!props.memoryTypeBits) throw std::runtime_error("无可导入的内存类型");
    mem.memoryTypeIndex = __builtin_ctz(props.memoryTypeBits);
    VK(vkAllocateMemory(device, &mem, nullptr, &in.memory));
    VK(vkBindImageMemory(device, in.image, in.memory, 0));
    VkSamplerYcbcrConversionInfo yuv{VK_STRUCTURE_TYPE_SAMPLER_YCBCR_CONVERSION_INFO, nullptr, conversion};
    VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, &yuv};
    view.image = in.image;
    view.viewType = VK_IMAGE_VIEW_TYPE_2D;
    view.subresourceRange = color;
    VK(vkCreateImageView(device, &view, nullptr, &in.view));
    VkDescriptorImageInfo texture{sampler, in.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
    VkWriteDescriptorSet write{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
    write.dstSet = set;
    write.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
    write.descriptorCount = 1;
    write.pImageInfo = &texture;
    vkUpdateDescriptorSets(device, 1, &write, 0, nullptr);

    uint32_t index = 0;
    if (surface) {
        VK(vkAcquireNextImageKHR(device, chain, 2000000000, VK_NULL_HANDLE, fence, &index));
        VK(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX));
        VK(vkResetFences(device, 1, &fence));
    }
    auto shader = surface ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT : VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT;
    VK(vkResetCommandPool(device, pool, 0));
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    VK(vkBeginCommandBuffer(commands, &begin));
    // Android Image 的生产者 fence 已等待。外部队列交接时保留原有 YUV 内容。
    VkImageMemoryBarrier barrier{VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER};
    barrier.image = in.image;
    barrier.subresourceRange = color;
    barrier.srcQueueFamilyIndex = VK_QUEUE_FAMILY_FOREIGN_EXT;
    barrier.dstQueueFamilyIndex = family;
    barrier.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vkCmdPipelineBarrier(commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, shader,
                         0, 0, nullptr, 0, nullptr, 1, &barrier);
    float params[] = {gain, bias, float(width) / desc.width, float(height) / desc.height};
    auto point = surface ? VK_PIPELINE_BIND_POINT_GRAPHICS : VK_PIPELINE_BIND_POINT_COMPUTE;
    vkCmdBindPipeline(commands, point, pipeline);
    vkCmdBindDescriptorSets(commands, point, pipelineLayout, 0, 1, &set, 0, nullptr);
    vkCmdPushConstants(commands, pipelineLayout, surface ? VK_SHADER_STAGE_FRAGMENT_BIT : VK_SHADER_STAGE_COMPUTE_BIT,
                       0, sizeof(params), params);
    if (surface) {
        VkRenderPassBeginInfo rp{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
        rp.renderPass = pass;
        rp.framebuffer = targets[index].framebuffer;
        rp.renderArea.extent = size;
        vkCmdBeginRenderPass(commands, &rp, VK_SUBPASS_CONTENTS_INLINE);
        vkCmdDraw(commands, 3, 1, 0, 0);
        vkCmdEndRenderPass(commands);
    } else {
        vkCmdDispatch(commands, 1920 / (8 * 8), 1080 / (2 * 4), 1);
        VkMemoryBarrier host{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        host.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
        vkCmdPipelineBarrier(commands, shader, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &host, 0, nullptr, 0, nullptr);
    }
    std::swap(barrier.srcQueueFamilyIndex, barrier.dstQueueFamilyIndex);
    std::swap(barrier.srcAccessMask, barrier.dstAccessMask);
    barrier.oldLayout = barrier.newLayout;
    barrier.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    vkCmdPipelineBarrier(commands, shader, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                         0, 0, nullptr, 0, nullptr, 1, &barrier);
    VK(vkEndCommandBuffer(commands));
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &commands;
    if (surface) {
        submit.signalSemaphoreCount = 1;
        submit.pSignalSemaphores = &targets[index].ready;
    }
    VK(vkQueueSubmit(queue, 1, &submit, fence));
    VkResult result = VK_SUCCESS;
    if (surface) {
        VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
        present.waitSemaphoreCount = present.swapchainCount = 1;
        present.pWaitSemaphores = &targets[index].ready;
        present.pSwapchains = &chain;
        present.pImageIndices = &index;
        result = vkQueuePresentKHR(queue, &present);
    }
    // 即使 Surface 已销毁，也要等提交完成后才能释放导入的引用。
    VK(vkWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX));
    VK(vkResetFences(device, 1, &fence));
    VK(result);
}
} // namespace

// Kotlin use 块在同一线程内创建、绘制并销毁唯一句柄，缓冲只借用至 draw 返回。
extern "C" JNIEXPORT jlong JNICALL
Java_com_zhoucut_app_VideoGpu_open(JNIEnv* env, jobject, jobject surface) {
    try {
        auto session = std::make_unique<Session>();
        std::unique_ptr<ANativeWindow, decltype(&ANativeWindow_release)> window(
            surface ? ANativeWindow_fromSurface(env, surface) : nullptr, ANativeWindow_release);
        if (surface && !window) throw std::runtime_error("预览或编码窗口已失效");
        session->open(window.get());
        return reinterpret_cast<jlong>(session.release());
    } catch (const std::exception& e) {
        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), e.what());
        return 0;
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_zhoucut_app_VideoGpu_render(JNIEnv* env, jobject, jlong handle, jobject hardware,
                                    jfloat gain, jfloat bias, jobject y, jobject u, jobject v) {
    try {
        auto* buffer = AHardwareBuffer_fromHardwareBuffer(env, hardware);
        if (!buffer) throw std::runtime_error("无法读取硬件缓冲");
        auto* session = reinterpret_cast<Session*>(handle);
        session->draw(buffer, 1920, 1080, gain, bias);
        if (session->mapped) {
            // Kotlin 检查平面布局，JNI 再确认直接缓冲容量。只在 fence 完成后读映射。
            auto copy = [&](jobject plane, size_t offset, size_t bytes) {
                if (!plane || env->GetDirectBufferCapacity(plane) < static_cast<jlong>(bytes))
                    throw std::runtime_error("编码平面容量不足");
                void* dst = env->GetDirectBufferAddress(plane);
                if (!dst) throw std::runtime_error("编码缓冲不可写");
                memcpy(dst, static_cast<const char*>(session->mapped) + offset, bytes);
            };
            copy(y, 0, pixels);
            copy(u, pixels, pixels / 4);
            copy(v, pixels + pixels / 4, pixels / 4);
        }
    } catch (const std::exception& e) {
        env->ThrowNew(env->FindClass("java/lang/IllegalStateException"), e.what());
    }
}

extern "C" JNIEXPORT void JNICALL
Java_com_zhoucut_app_VideoGpu_destroy(JNIEnv*, jobject, jlong handle) {
    delete reinterpret_cast<Session*>(handle);
}
