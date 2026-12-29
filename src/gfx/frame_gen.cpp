// The LSFG 3.1 pipeline is based on lsfg-vk (Copyright 2025 lsfg-vk, GPL-3.0-or-later) and its
// version in Eden (Copyright 2026 Eden Emulator Project, GPL-3.0-or-later:
// video_core/renderer_vulkan/present/lsfg_*). Rewritten here to support both quality levels, any
// position between two frames, and a single description of all passes.
#include "gfx/frame_gen.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <stdexcept>
#include <vector>

#include "core/platform.hpp"
#include "core/windows_program.hpp"

#include <SDL3/SDL_loadso.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan_core.h>
#ifdef __ANDROID__
#include <android/hardware_buffer.h>
#include <vulkan/vulkan_android.h>
#endif

namespace catui {

void FrameGenPace::came(double at, double now) {
    if (at > dated_) {
        const double ahead = std::max(0.0, at - now);
        ahead_ = std::max(ahead, ahead_ + (ahead - ahead_) * 0.02);  // Some come a refresh later than others.
        dated_ = at, at = std::max(at - ahead_, last_ + 1e-4);
    } else at = now;
    const double since = at - last_;
    // The game was paused or is loading, so start over.
    if (count_ && (since <= 0 || since > 0.25)) count_ = 0, interval_ = 0;
    if (count_) interval_ = interval_ > 0 && since < interval_ * 1.8 ? interval_ + (since - interval_) * 0.1 : since;
    before_ = last_, last_ = at, ++count_, step_ = -1, changed_ = true;
}

std::optional<float> FrameGenPace::next(double now, const FrameGenLook& look, double refresh) {
    float at = 1;
    if (warm()) {
        const float exact = std::clamp(float((now - interval_ - before_) / (last_ - before_)), 0.f, 1.f);
        const int n = look.multiplier;
        if (look.adaptive || double(n) / interval_ > refresh * 1.05) {
            const double each = look.adaptive && look.target > 0 ? 1.0 / look.target : 0;
            if (each > 1 / refresh * 1.05 && now - shown_at_ < each - 0.5 / refresh && step_ >= 0) return std::nullopt;
            at = exact, step_ = 0;
        } else {  // One step per monitor refresh, which hides small variations in the frame times.
            const float moment = exact * float(n);
            if (moment < float(step_ + 1) - 0.6f) return std::nullopt;
            ++step_;
            while (moment > float(step_) + 0.9f) ++step_;
            at = std::min(1.f, float(step_) / float(n));
        }
        if (at < 0.02f) at = 0;
        if (at > 0.98f) at = 1;
    }
    if (at == shown_ && !changed_) return std::nullopt;
    // The last frame of the previous pair is the first one of this pair.
    const bool same = at == 0 && shown_ == 1 && changed_;
    shown_ = at, changed_ = false;
    if (same) return std::nullopt;
    shown_at_ = now;
    return at;
}

namespace {

constexpr uint32_t kMagic = 0x07230203;
// Resource ids of the Windows shaders, and offsets of the Vulkan ones: 16 bit and 32 bit.
constexpr int kFirst = 255, kLast = 302, kHalf = 49, kWhole = 98;

using Shaders = std::map<uint32_t, std::vector<uint32_t>>;

// Loads the shaders with ids first to last, plus `offset`. Returns nothing if any of them is
// missing.
Shaders shaders_of(const fs::path& dll, int first, int last, int offset) {
    Shaders out;
    ProgramResources all(dll);
    for (int id = first; id <= last; ++id) {
        const std::string code = all.get(ProgramResources::kData, uint32_t(id + offset)).all;
        if (code.size() < 20 || code.size() % 4) return {};
        std::vector<uint32_t> words(code.size() / 4);
        std::memcpy(words.data(), code.data(), code.size());
        if (words[0] != kMagic) return {};
        out[uint32_t(id)] = std::move(words);
    }
    return out;
}

// LSFG 3.1, stored by their Windows id.
Shaders model_3(const fs::path& dll, bool half) { return shaders_of(dll, kFirst, kLast, half ? kHalf : kWhole); }
// LSFG 4: ids 101 to 133 for the 32 bit shaders, followed by the 16 bit ones. The first three have
// no 16 bit version.
constexpr int kNewFirst = 101, kNewLast = 133, kNewHalves = 104, kNewHalf = 30;
fs::path new_dll(const fs::path& dll) { return dll.parent_path() / "lsfg-vk.dll"; }
Shaders model_4(const fs::path& dll, bool half) {
    if (!half) return shaders_of(new_dll(dll), kNewFirst, kNewLast, 0);
    Shaders out = shaders_of(new_dll(dll), kNewFirst, kNewHalves - 1, 0), rest = shaders_of(new_dll(dll), kNewHalves, kNewLast, kNewHalf);
    if (out.empty() || rest.empty()) return {};
    out.merge(rest);
    return out;
}

}  // namespace

bool lossless_has(const fs::path& lossless, int model) {
    const fs::path dll = model == 4 ? new_dll(lossless) : lossless;
    static std::map<std::pair<std::string, int64_t>, bool> known;
    std::error_code ec;
    const auto time = fs::last_write_time(dll, ec);
    if (ec) return false;
    const auto [it, fresh] = known.try_emplace({dll.string(), int64_t(time.time_since_epoch().count())}, false);
    if (fresh) it->second = !(model == 4 ? model_4(lossless, true) : model_3(lossless, true)).empty();
    return it->second;
}

namespace {

// How the images and semaphores leave Vulkan for OpenGL.
#ifdef _WIN32
// From vulkan_win32.h, which needs windows.h, whose macros rename functions of Vulkan.
extern "C" __declspec(dllimport) int __stdcall CloseHandle(void* handle);
struct MemoryHandleInfo {
    VkStructureType sType;
    const void* pNext;
    VkDeviceMemory memory;
    VkExternalMemoryHandleTypeFlagBits handleType;
};
struct SemaphoreHandleInfo {
    VkStructureType sType;
    const void* pNext;
    VkSemaphore semaphore;
    VkExternalSemaphoreHandleTypeFlagBits handleType;
};
using PFN_vkGetMemoryWin32HandleKHR = VkResult(VKAPI_PTR*)(VkDevice, const MemoryHandleInfo*, void**);
using PFN_vkGetSemaphoreWin32HandleKHR = VkResult(VKAPI_PTR*)(VkDevice, const SemaphoreHandleInfo*, void**);
#define VK_OF_SHARING(X) X(GetMemoryWin32HandleKHR) X(GetSemaphoreWin32HandleKHR)
constexpr const char *kVulkan = "vulkan-1.dll", *kShareMemory = "VK_KHR_external_memory_win32", *kShareSemaphore = "VK_KHR_external_semaphore_win32";
constexpr auto kMemoryKind = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
constexpr auto kSemaphoreKind = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
#elif defined(__ANDROID__)
// GLES rarely has the extensions the others use, but every Android has these.
#define VK_OF_SHARING(X) X(GetAndroidHardwareBufferPropertiesANDROID) X(ImportSemaphoreFdKHR) X(GetSemaphoreFdKHR)
constexpr const char *kVulkan = "libvulkan.so", *kShareMemory = VK_ANDROID_EXTERNAL_MEMORY_ANDROID_HARDWARE_BUFFER_EXTENSION_NAME, *kShareSemaphore = VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME;
constexpr auto kMemoryKind = VK_EXTERNAL_MEMORY_HANDLE_TYPE_ANDROID_HARDWARE_BUFFER_BIT_ANDROID;
constexpr auto kSemaphoreKind = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
#else
using MemoryHandleInfo = VkMemoryGetFdInfoKHR;
using SemaphoreHandleInfo = VkSemaphoreGetFdInfoKHR;
#define VK_OF_SHARING(X) X(GetMemoryFdKHR) X(GetSemaphoreFdKHR)
constexpr const char *kVulkan = "libvulkan.so.1", *kShareMemory = VK_KHR_EXTERNAL_MEMORY_FD_EXTENSION_NAME, *kShareSemaphore = VK_KHR_EXTERNAL_SEMAPHORE_FD_EXTENSION_NAME;
constexpr auto kMemoryKind = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_FD_BIT;
constexpr auto kSemaphoreKind = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD_BIT;
#endif

#define VK_LOADED(X) \
    X(GetPhysicalDeviceProperties2) X(GetPhysicalDeviceFeatures2) X(GetPhysicalDeviceQueueFamilyProperties) X(GetPhysicalDeviceMemoryProperties) \
    X(EnumerateDeviceExtensionProperties) X(CreateDevice) X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetDeviceProcAddr)
#define VK_OF_DEVICE(X) \
    X(DestroyDevice) X(GetDeviceQueue) X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(AllocateMemory) X(FreeMemory) X(BindImageMemory) \
    X(CreateImageView) X(DestroyImageView) X(CreateSampler) X(DestroySampler) X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) \
    X(BindBufferMemory) X(MapMemory) X(CreateShaderModule) X(DestroyShaderModule) X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) \
    X(CreatePipelineLayout) X(DestroyPipelineLayout) X(CreateComputePipelines) X(DestroyPipeline) X(CreateCommandPool) X(DestroyCommandPool) \
    X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(CmdPipelineBarrier) X(CmdBindPipeline) X(CmdDispatch) \
    X(CmdPushDescriptorSetKHR) X(CreateSemaphore) X(DestroySemaphore) X(CreateFence) X(DestroyFence) X(WaitForFences) X(ResetFences) X(QueueSubmit) \
    X(DeviceWaitIdle) X(CreateQueryPool) X(DestroyQueryPool) X(CmdResetQueryPool) X(CmdWriteTimestamp) \
    X(GetQueryPoolResults) X(CmdClearColorImage) X(CmdCopyImage) X(CmdPushConstants) X(CmdBindDescriptorSets) X(CreateDescriptorPool) \
    X(DestroyDescriptorPool) X(AllocateDescriptorSets) X(UpdateDescriptorSets) VK_OF_SHARING(X)

struct Constants {  // Matches the constant buffer (cb) of the shaders.
    uint32_t offset[2] = {}, first = 0, first_detail = 0, color_kind = 0, hdr = 0;
    float inverse_flow = 1, moment = 0, ui_threshold = 0.5f;
    uint32_t padding[3] = {};
};
static_assert(sizeof(Constants) == 48);
struct NewConstants {  // LSFG 4
    float moment = 0;
    // source is the number of the last frame. Even and odd frames use different layers.
    int32_t source = 0, transfer = 0, space = 0;
    float inverse_flow = 1, ui_threshold = 0.5f;
};
constexpr uint32_t kSizes[] = {  // frame_gen_sizes.comp
#include "gfx/frame_gen_sizes.inc"
};

struct Picture {
    VkImage image = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkDeviceSize size = 0;
#ifdef __ANDROID__
    AHardwareBuffer* buffer = nullptr;
#endif
    uint32_t w = 0, h = 0, layers = 0;  // layers is 0 for a single image, otherwise it's an array.
};
// Null entries are allowed, the first level has no previous one.
using Pictures = std::vector<Picture*>;

constexpr int kLevels = 7, kDetails = 3, kHistory = 3, kFlowOut = 6;

}  // namespace

struct FrameGen::Impl {
#define X(name) PFN_vk##name name = nullptr;
    VK_LOADED(X) VK_OF_DEVICE(X)
#undef X
    SDL_SharedObject* library = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    VkPhysicalDeviceMemoryProperties memories{};
    float tick = 0;
    int width = 0, height = 0;
    uint32_t flow_w = 0, flow_h = 0;
    bool fresh_model = true;  // LSFG 4, otherwise 3.1.
    int wide = 2;  // 3.1 only: images per step, 2 or 1 for the lighter shaders.
    float inverse_flow = 1;
    bool null_views = false;
    Picture* blank = nullptr;  // Used where there is no picture, if null_views is false.

    struct Pass {
        VkDescriptorSetLayout set = VK_NULL_HANDLE;
        VkPipelineLayout layout = VK_NULL_HANDLE;
        VkPipeline pipeline = VK_NULL_HANDLE;
    };
    std::map<uint32_t, Pass> passes;
    std::vector<std::unique_ptr<Picture>> all;
    VkSampler clear_edge = VK_NULL_HANDLE, white_edge = VK_NULL_HANDLE, held_edge = VK_NULL_HANDLE;

    Picture *inputs[kInputs] = {}, *outputs[kFlights] = {};
    Pictures flow;
    struct Alpha {
        Pictures one, two, three, out[kHistory];
    } alpha[kLevels];
    Pictures beta_one, beta_two, beta_out;
    struct Gamma {
        Pictures one, two;
        Picture* out = nullptr;
    } gamma[kLevels], delta[kDetails], detail[kDetails];

    enum Set { kPlain, kMiddle, kMoment, kFirstLevel, kFirstDetail, kSets };
    struct Flight {
        VkCommandBuffer commands = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        VkSemaphore ready = VK_NULL_HANDLE, done = VK_NULL_HANDLE;
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        uint8_t* mapped = nullptr;
        // makes: generates a frame, instead of analyzing a new one.
        bool timed = false, makes = false;
    } flights[kFlights];
    static constexpr VkDeviceSize kApart = 256;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkQueryPool queries = VK_NULL_HANDLE;
    float ms = 0, spent = 0;  // GPU time per generated frame, including its share of the analysis.
    int made = 0;
    bool started = false;

    ~Impl() {
#ifdef _WIN32
        for (void* handle : given)
            if (handle) CloseHandle(handle);
#endif
        if (device) {
            DeviceWaitIdle(device);
            for (Flight& f : flights) {
                if (f.fence) DestroyFence(device, f.fence, nullptr);
                if (f.ready) DestroySemaphore(device, f.ready, nullptr);
                if (f.done) DestroySemaphore(device, f.done, nullptr);
                if (f.buffer) DestroyBuffer(device, f.buffer, nullptr);
                if (f.memory) FreeMemory(device, f.memory, nullptr);
            }
            if (queries) DestroyQueryPool(device, queries, nullptr);
            if (pool) DestroyCommandPool(device, pool, nullptr);
            if (sets) DestroyDescriptorPool(device, sets, nullptr);
            for (auto& [id, p] : passes) {
                if (p.pipeline) DestroyPipeline(device, p.pipeline, nullptr);
                if (p.layout) DestroyPipelineLayout(device, p.layout, nullptr);
                if (p.set) DestroyDescriptorSetLayout(device, p.set, nullptr);
            }
            for (VkSampler s : {clear_edge, white_edge, held_edge})
                if (s) DestroySampler(device, s, nullptr);
            for (auto& p : all) {
                if (p->view) DestroyImageView(device, p->view, nullptr);
                if (p->image) DestroyImage(device, p->image, nullptr);
                if (p->memory) FreeMemory(device, p->memory, nullptr);
#ifdef __ANDROID__
                if (p->buffer) AHardwareBuffer_release(p->buffer);
#endif
            }
            DestroyDevice(device, nullptr);
        }
        if (instance) DestroyInstance(instance, nullptr);
        if (library) SDL_UnloadObject(library);
    }

    static void must(VkResult r, const char* what) {
        if (r != VK_SUCCESS) throw std::runtime_error(std::string(what) + ": " + std::to_string(int(r)));
    }

    // Uses the same GPU as OpenGL, since they share images.
    // 16 bit floats are supported, which is faster.
    bool open(const std::array<uint8_t, 16>& uuid) {
        library = SDL_LoadObject(kVulkan);
        const auto get = library ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(SDL_LoadFunction(library, "vkGetInstanceProcAddr")) : nullptr;
        if (!get) throw std::runtime_error(tr("sem o vulkan neste computador", "no vulkan on this computer"));
        const VkApplicationInfo about{VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "CATui", 1, nullptr, 0, VK_API_VERSION_1_2};
        const VkInstanceCreateInfo start{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &about, 0, nullptr, 0, nullptr};
        const auto create = reinterpret_cast<PFN_vkCreateInstance>(get(nullptr, "vkCreateInstance"));
        must(create(&start, nullptr, &instance), "vkCreateInstance");
#define X(name) \
    if (!(name = reinterpret_cast<PFN_vk##name>(get(instance, "vk" #name)))) throw std::runtime_error("vk" #name);
        VK_LOADED(X)
#undef X
        uint32_t n = 0;
        EnumeratePhysicalDevices(instance, &n, nullptr);
        std::vector<VkPhysicalDevice> cards(n);
        EnumeratePhysicalDevices(instance, &n, cards.data());
        for (VkPhysicalDevice card : cards) {
            VkPhysicalDeviceIDProperties id{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES};
            VkPhysicalDeviceProperties2 p{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id, {}};
            GetPhysicalDeviceProperties2(card, &p);
#ifdef __ANDROID__
            const bool same = !physical;  // there is only one
#else
            const bool same = std::memcmp(id.deviceUUID, uuid.data(), 16) == 0;
#endif
            if (same && p.properties.apiVersion >= VK_API_VERSION_1_1) physical = card, tick = p.properties.limits.timestampPeriod;
        }
        if (!physical) throw std::runtime_error(tr("a placa de vídeo não tem vulkan 1.1", "the graphics card has no vulkan 1.1"));

        std::vector<const char*> wanted{kShareMemory, kShareSemaphore, VK_KHR_PUSH_DESCRIPTOR_EXTENSION_NAME};
#ifdef __ANDROID__
        wanted.push_back(VK_EXT_QUEUE_FAMILY_FOREIGN_EXTENSION_NAME);
#endif
        EnumerateDeviceExtensionProperties(physical, nullptr, &n, nullptr);
        std::vector<VkExtensionProperties> has(n);
        EnumerateDeviceExtensionProperties(physical, nullptr, &n, has.data());
        const auto there = [&](const char* w) { return std::any_of(has.begin(), has.end(), [&](const VkExtensionProperties& e) { return !std::strcmp(e.extensionName, w); }); };
        for (const char* w : wanted)
            if (!there(w))
                throw std::runtime_error(std::string(tr("a placa de vídeo não tem ", "the graphics card has no ")) + w);
        VkPhysicalDeviceRobustness2FeaturesEXT nothing{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_EXT};
        VkPhysicalDeviceShaderFloat16Int8Features half{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_FLOAT16_INT8_FEATURES};
        void* optional = nullptr;
        if (there(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME)) wanted.push_back(VK_EXT_ROBUSTNESS_2_EXTENSION_NAME), optional = &nothing;
        if (there(VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME)) wanted.push_back(VK_KHR_SHADER_FLOAT16_INT8_EXTENSION_NAME), half.pNext = optional, optional = &half;
        VkPhysicalDeviceFeatures2 can{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, optional, {}};
        GetPhysicalDeviceFeatures2(physical, &can);
        if (!can.features.shaderStorageImageWriteWithoutFormat || !can.features.shaderStorageImageExtendedFormats ||
            !can.features.shaderSampledImageArrayDynamicIndexing || !can.features.shaderStorageImageArrayDynamicIndexing)
            throw std::runtime_error(tr("a placa de vídeo não roda o lsfg", "the graphics card cannot run lsfg"));
        null_views = nothing.nullDescriptor;
        nothing.robustBufferAccess2 = nothing.robustImageAccess2 = VK_FALSE;
        half.shaderInt8 = VK_FALSE;
        VkPhysicalDeviceFeatures2 use{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, optional, {}};
        use.features.shaderStorageImageWriteWithoutFormat = use.features.shaderStorageImageExtendedFormats = VK_TRUE;
        use.features.shaderSampledImageArrayDynamicIndexing = use.features.shaderStorageImageArrayDynamicIndexing = VK_TRUE;

        // Prefer a compute-only queue, so it runs in parallel with rendering.
        GetPhysicalDeviceQueueFamilyProperties(physical, &n, nullptr);
        std::vector<VkQueueFamilyProperties> families(n);
        GetPhysicalDeviceQueueFamilyProperties(physical, &n, families.data());
        int best = -1;
        for (uint32_t i = 0; i < n; ++i)
            if (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT && (best < 0 || !(families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))) best = int(i);
        if (best < 0) throw std::runtime_error("no compute queue");
        family = uint32_t(best);
        if (!families[family].timestampValidBits) tick = 0;
        const float first = 1;
        const VkDeviceQueueCreateInfo line{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, family, 1, &first};
        const VkDeviceCreateInfo info{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &use, 0, 1, &line, 0, nullptr, uint32_t(wanted.size()), wanted.data(), nullptr};
        must(CreateDevice(physical, &info, nullptr, &device), "vkCreateDevice");
#define X(name) \
    if (!(name = reinterpret_cast<PFN_vk##name>(GetDeviceProcAddr(device, "vk" #name)))) throw std::runtime_error("vk" #name);
        VK_OF_DEVICE(X)
#undef X
        GetDeviceQueue(device, family, 0, &queue);
        GetPhysicalDeviceMemoryProperties(physical, &memories);
        return half.shaderFloat16;
    }

    VkDeviceMemory allocate(const VkMemoryRequirements& needs, VkMemoryPropertyFlags kind, const void* next) {
        uint32_t type = ~0u;
        for (uint32_t i = 0; i < memories.memoryTypeCount && type == ~0u; ++i)
            if (needs.memoryTypeBits >> i & 1 && (memories.memoryTypes[i].propertyFlags & kind) == kind) type = i;
        if (type == ~0u) throw std::runtime_error("no such memory");
        const VkMemoryAllocateInfo info{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, next, needs.size, type};
        VkDeviceMemory out = VK_NULL_HANDLE;
        must(AllocateMemory(device, &info, nullptr, &out), "vkAllocateMemory");
        return out;
    }

    Picture* picture(uint32_t w, uint32_t h, VkFormat format = VK_FORMAT_R8G8B8A8_UNORM, bool shared = false, uint32_t layers = 0) {
        Picture& p = *all.emplace_back(std::make_unique<Picture>());
        p.w = std::max(1u, w), p.h = std::max(1u, h), p.layers = layers;
        const VkExternalMemoryImageCreateInfo outside{VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, nullptr, kMemoryKind};
        VkImageCreateInfo info{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, shared ? &outside : nullptr};
        info.imageType = VK_IMAGE_TYPE_2D, info.format = format, info.extent = {p.w, p.h, 1}, info.mipLevels = 1, info.arrayLayers = std::max(1u, layers);
        info.samples = VK_SAMPLE_COUNT_1_BIT, info.tiling = VK_IMAGE_TILING_OPTIMAL;
        info.usage = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | (shared ? VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT : 0);
        must(CreateImage(device, &info, nullptr, &p.image), "vkCreateImage");
        VkMemoryRequirements needs{};
#ifdef __ANDROID__
        if (shared) import(p);
        else {
            GetImageMemoryRequirements(device, p.image, &needs);
            p.memory = allocate(needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, nullptr);
        }
#else
        GetImageMemoryRequirements(device, p.image, &needs);
        const VkMemoryDedicatedAllocateInfo alone{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, p.image, VK_NULL_HANDLE};
        const VkExportMemoryAllocateInfo out{VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, &alone, kMemoryKind};
        p.memory = allocate(needs, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, shared ? &out : nullptr), p.size = needs.size;
#endif
        must(BindImageMemory(device, p.image, p.memory, 0), "vkBindImageMemory");
        const VkImageViewCreateInfo view{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, p.image, layers ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, format, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, std::max(1u, layers)}};
        must(CreateImageView(device, &view, nullptr, &p.view), "vkCreateImageView");
        return &p;
    }
#ifdef __ANDROID__
    // Its memory is a buffer the system gave, which OpenGL also opens.
    void import(Picture& p) {
        AHardwareBuffer_Desc about{};
        about.width = p.w, about.height = p.h, about.layers = 1, about.format = AHARDWAREBUFFER_FORMAT_R8G8B8A8_UNORM;
        about.usage = AHARDWAREBUFFER_USAGE_GPU_SAMPLED_IMAGE | AHARDWAREBUFFER_USAGE_GPU_COLOR_OUTPUT;
        if (AHardwareBuffer_allocate(&about, &p.buffer) != 0) throw std::runtime_error("AHardwareBuffer_allocate");
        VkAndroidHardwareBufferPropertiesANDROID its{VK_STRUCTURE_TYPE_ANDROID_HARDWARE_BUFFER_PROPERTIES_ANDROID};
        must(GetAndroidHardwareBufferPropertiesANDROID(device, p.buffer, &its), "vkGetAndroidHardwareBufferPropertiesANDROID");
        const VkMemoryDedicatedAllocateInfo alone{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, p.image, VK_NULL_HANDLE};
        const VkImportAndroidHardwareBufferInfoANDROID from{VK_STRUCTURE_TYPE_IMPORT_ANDROID_HARDWARE_BUFFER_INFO_ANDROID, &alone, p.buffer};
        p.memory = allocate({its.allocationSize, 0, its.memoryTypeBits}, 0, &from);
    }
#endif
    Pictures several(int n, uint32_t w, uint32_t h) {
        Pictures out;
        for (int i = 0; i < n; ++i) out.push_back(picture(w, h));
        return out;
    }

    VkSampler sampler(VkSamplerAddressMode edge, VkCompareOp compare, VkBorderColor border) {
        VkSamplerCreateInfo info{VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
        info.magFilter = info.minFilter = VK_FILTER_LINEAR, info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        info.addressModeU = info.addressModeV = info.addressModeW = edge, info.compareOp = compare, info.maxLod = VK_LOD_CLAMP_NONE, info.borderColor = border;
        VkSampler out = VK_NULL_HANDLE;
        must(CreateSampler(device, &info, nullptr, &out), "vkCreateSampler");
        return out;
    }

    // Bindings used by the shaders: constants at 0, samplers from 16, inputs from 32 and outputs
    // from 48.
    void pass(uint32_t id, const std::vector<uint32_t>& code, bool constants, int samplers, int read, int written) {
        Pass& p = passes[id];
        std::vector<VkDescriptorSetLayoutBinding> slots;
        auto add = [&](uint32_t from, int n, VkDescriptorType type) {
            for (int i = 0; i < n; ++i) slots.push_back({from + uint32_t(i), type, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        };
        add(0, constants, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER), add(16, samplers, VK_DESCRIPTOR_TYPE_SAMPLER);
        add(32, read, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE), add(48, written, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE);
        const VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR, uint32_t(slots.size()), slots.data()};
        must(CreateDescriptorSetLayout(device, &set, nullptr, &p.set), "vkCreateDescriptorSetLayout");
        const VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &p.set, 0, nullptr};
        must(CreatePipelineLayout(device, &layout, nullptr, &p.layout), "vkCreatePipelineLayout");
        pipeline(p, code);
    }
    void pipeline(Pass& p, const std::vector<uint32_t>& code) {
        const VkShaderModuleCreateInfo source{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, nullptr, 0, code.size() * 4, code.data()};
        VkShaderModule module = VK_NULL_HANDLE;
        must(CreateShaderModule(device, &source, nullptr, &module), "vkCreateShaderModule");
        VkComputePipelineCreateInfo info{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
        info.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module, "main", nullptr};
        info.layout = p.layout;
        const VkResult made = CreateComputePipelines(device, VK_NULL_HANDLE, 1, &info, nullptr, &p.pipeline);
        DestroyShaderModule(device, module, nullptr);
        must(made, "vkCreateComputePipelines");
    }

    // Resources are identified by number. What a pass writes to n is read by others from n + 1. For
    // every new game frame we build 10 downscaled color images, extract features from each size
    // (alternating between two halves of the layers for the last two frames), track static content
    // like the HUD, and estimate motion from the smallest to the largest size, in both directions
    // (`way`). The three largest sizes are refined once more (fine), along with the occlusion
    // (seen). Only the last pass depends on the position between frames, so generating several is
    // cheap.
    static constexpr int kTen = 10, kFine = 3, kWays = 2;
    static constexpr uint32_t kResize = 1000;
    VkDescriptorPool sets = VK_NULL_HANDLE;
    Picture *both = nullptr, *still = nullptr, *still_raw = nullptr, *hidden = nullptr;
    Pictures sizes;  // The input at 10 sizes.
    std::map<int, Pictures> at;  // Resources by number. The second direction is offset by kOther.
    static constexpr int kOther = 1000;
    // Key: flight, shader, direction (or size, for our shader).
    std::map<std::array<int, 3>, VkDescriptorSet> bound;

    struct Slot {
        uint32_t number;
        VkDescriptorType type;
        Pictures pictures;
    };
    static constexpr VkDescriptorType kRead = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, kWritten = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;

    // Creates the layout of a shader if needed, and one descriptor set per flight.
    void give(uint32_t id, const std::vector<uint32_t>& code, int way, const std::vector<Slot>& slots, bool constants, bool one_output = false) {
        std::vector<VkDescriptorSetLayoutBinding> all;
        if (constants) all.push_back({0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        all.push_back({1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        all.push_back({3, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        for (const Slot& s : slots) all.push_back({s.number, s.type, uint32_t(s.pictures.size()), VK_SHADER_STAGE_COMPUTE_BIT, nullptr});
        Pass& p = passes[id];
        if (!p.pipeline) {
            const VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, uint32_t(all.size()), all.data()};
            must(CreateDescriptorSetLayout(device, &set, nullptr, &p.set), "vkCreateDescriptorSetLayout");
            const VkPushConstantRange numbers{VK_SHADER_STAGE_COMPUTE_BIT, 0, 12};
            const VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &p.set, 1, &numbers};
            must(CreatePipelineLayout(device, &layout, nullptr, &p.layout), "vkCreatePipelineLayout");
            pipeline(p, code);
        }
        for (int flight = 0; flight < kFlights; ++flight) {
            const VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, sets, 1, &p.set};
            VkDescriptorSet& set = bound[{flight, int(id), way}];
            must(AllocateDescriptorSets(device, &info, &set), "vkAllocateDescriptorSets");
            std::vector<VkWriteDescriptorSet> writes;
            std::vector<std::vector<VkDescriptorImageInfo>> images;
            images.reserve(all.size());
            auto put = [&](uint32_t number, VkDescriptorType type, std::vector<VkDescriptorImageInfo> of) {
                images.push_back(std::move(of));
                writes.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, number, 0, uint32_t(images.back().size()), type, images.back().data(), nullptr, nullptr});
            };
            const VkDescriptorBufferInfo buffer{flights[flight].buffer, kApart * VkDeviceSize(kSets), sizeof(NewConstants)};
            if (constants) writes.push_back({VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &buffer, nullptr});
            put(1, VK_DESCRIPTOR_TYPE_SAMPLER, {{held_edge, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}});
            put(3, VK_DESCRIPTOR_TYPE_SAMPLER, {{held_edge, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}});
            for (const Slot& s : slots) {
                std::vector<VkDescriptorImageInfo> of;
                for (const Picture* i : s.pictures) of.push_back({VK_NULL_HANDLE, i->view, VK_IMAGE_LAYOUT_GENERAL});
                if (one_output && s.type == kWritten) of = {{VK_NULL_HANDLE, outputs[flight]->view, VK_IMAGE_LAYOUT_GENERAL}};
                put(s.number, s.type, std::move(of));
            }
            UpdateDescriptorSets(device, uint32_t(writes.size()), writes.data(), 0, nullptr);
        }
    }

    void build_4(const Shaders& code) {
        const VkDescriptorPoolSize room[] = {{VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 512}, {VK_DESCRIPTOR_TYPE_SAMPLER, 1024}, {kRead, 8192}, {kWritten, 4096}};
        const VkDescriptorPoolCreateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, nullptr, 0, 512, 4, room};
        must(CreateDescriptorPool(device, &info, nullptr, &sets), "vkCreateDescriptorPool");
        auto up = [](uint32_t v) { return (v + 1) / 2; };
        const VkFormat colour = VK_FORMAT_R8G8B8A8_UNORM, number = VK_FORMAT_R16_SFLOAT, moves = VK_FORMAT_R16G16_SFLOAT;
        // Creates the output of pass `n`: one image per size, matching `like` (or half of it). With
        // `backwards`, starts from the smallest.
        auto write = [&](int n, int count, uint32_t layers, const Pictures& like, bool half, bool backwards = false, VkFormat format = VK_FORMAT_R8G8B8A8_UNORM) {
            Pictures& out = at[n];
            for (int i = 0; i < count; ++i) {
                const Picture& l = *like[size_t(backwards ? count - 1 - i : i)];
                out.push_back(picture(half ? up(l.w) : l.w, half ? up(l.h) : l.h, format, false, layers));
            }
        };
        both = picture(uint32_t(width), uint32_t(height), colour, false, 2);
        for (int i = 0; i < kTen; ++i) sizes.push_back(picture(flow_w >> i, flow_h >> i));
        write(7, kTen, 2, sizes, true), write(9, kTen, 2, at[7], false), write(11, kTen, 4, at[7], false);
        write(13, kTen, 4, at[7], true), write(15, kTen, 4, at[13], false), write(17, kTen, 8, at[13], false);
        write(19, 1, 2, at[7], false), write(21, 1, 2, at[7], true), write(23, 1, 2, at[21], false), write(25, 1, 2, at[21], false);
        still = picture(at[7][0]->w, at[7][0]->h, VK_FORMAT_R8_UNORM), still_raw = picture(at[7][0]->w, at[7][0]->h, number);
        for (int way = 0; way < kWays; ++way) {
            const int o = way * kOther;
            const Pictures &full = at[17], &least = at[31 + o];
            write(31 + o, kTen, 3, full, false, true), write(33 + o, kTen, 4, least, true);
            for (int n : {35, 37, 39}) write(n + o, kTen, 4, at[33 + o], false);
            write(41 + o, kTen, 4, least, false), write(43 + o, kTen, 0, least, false, false, moves);
            write(59 + o, kTen, 2, least, false), write(61 + o, kTen, 2, least, true), write(63 + o, kTen, 2, at[61 + o], false), write(65 + o, kTen, 2, at[61 + o], false);
            write(67 + o, kTen, 2, least, false), write(69 + o, kTen, 2, least, false, false, number);
            write(83 + o, kFine, 4, full, false, true), write(85 + o, kFine, 4, at[83 + o], true);
            for (int n : {87, 89}) write(n + o, kFine, 4, at[85 + o], false);
            write(91 + o, kFine, 4, at[83 + o], false), write(93 + o, kFine, 0, at[83 + o], false, false, moves);
        }
        hidden = picture(at[17][0]->w, at[17][0]->h, number, false, 2);

        auto of = [&](uint32_t id) -> const std::vector<uint32_t>& { return code.at(id); };
        const std::vector<uint32_t> ours(std::begin(kSizes), std::end(kSizes));
        // The first pass reads either input. The last seven are followed by the shader from the
        // player's copy.
        for (int i = 0; i < 7; ++i)
            for (int from = 0; from < (i ? 1 : kInputs); ++from) give_ours(ours, i, from);
        give(101, of(101), 0, {{6, kRead, first(sizes, 7)}, {7, kWritten, {sizes[7], sizes[8], sizes[9]}}}, false);
        give(104, of(104), 0, {{6, kRead, first(sizes, 7)}, {8, kRead, {sizes[7], sizes[8], sizes[9]}}, {7, kWritten, at[7]}}, false);
        give(105, of(105), 0, {{8, kRead, at[7]}, {9, kWritten, at[9]}}, false);
        give(106, of(106), 0, {{8, kRead, at[7]}, {10, kRead, at[9]}, {11, kWritten, at[11]}}, true);
        give(107, of(107), 0, {{12, kRead, at[11]}, {13, kWritten, at[13]}}, true);
        give(108, of(108), 0, {{12, kRead, at[11]}, {14, kRead, at[13]}, {15, kWritten, at[15]}}, true);
        give(109, of(109), 0, {{16, kRead, at[15]}, {17, kWritten, at[17]}}, true);
        give(110, of(110), 0, {{12, kRead, at[11]}, {19, kWritten, at[19]}}, true);
        give(111, of(111), 0, {{20, kRead, at[19]}, {30, kRead, {still_raw}}, {21, kWritten, at[21]}}, false);
        give(112, of(112), 0, {{22, kRead, at[21]}, {23, kWritten, at[23]}}, false);
        give(113, of(113), 0, {{24, kRead, at[23]}, {25, kWritten, at[25]}}, false);
        give(114, of(114), 0, {{26, kRead, at[25]}, {27, kWritten, {still}}, {29, kWritten, {still_raw}}}, false);
        for (int way = 0; way < kWays; ++way) {
            const int o = way * kOther;
            const Pictures &moved = at[43 + o], &fine = at[93 + o], &seen = at[69 + o];
            give(115, of(115), way, {{18, kRead, at[17]}, {44, kRead, moved}, {31, kWritten, at[31 + o]}}, true);
            for (int i = 0; i < 5; ++i) give(116 + uint32_t(i), of(116 + uint32_t(i)), way, {{uint32_t(32 + 2 * i), kRead, at[31 + 2 * i + o]}, {uint32_t(33 + 2 * i), kWritten, at[33 + 2 * i + o]}}, false);
            give(121, of(121), way, {{42, kRead, at[41 + o]}, {44, kRead, moved}, {43, kWritten, moved}}, false);
            give(122, of(122), way, {{18, kRead, at[17]}, {44, kRead, moved}, {94, kRead, fine}, {59, kWritten, at[59 + o]}}, true);
            for (int i = 0; i < 4; ++i) give(123 + uint32_t(i), of(123 + uint32_t(i)), way, {{uint32_t(60 + 2 * i), kRead, at[59 + 2 * i + o]}, {uint32_t(61 + 2 * i), kWritten, at[61 + 2 * i + o]}}, false);
            give(127, of(127), way, {{68, kRead, at[67 + o]}, {58, kRead, seen}, {69, kWritten, seen}}, false);
            give(128, of(128), way, {{18, kRead, at[17]}, {94, kRead, fine}, {83, kWritten, at[83 + o]}}, true);
            for (int i = 0; i < 4; ++i) give(129 + uint32_t(i), of(129 + uint32_t(i)), way, {{uint32_t(84 + 2 * i), kRead, at[83 + 2 * i + o]}, {uint32_t(85 + 2 * i), kWritten, at[85 + 2 * i + o]}}, false);
            give(133, of(133), way, {{92, kRead, at[91 + o]}, {94, kRead, fine}, {93, kWritten, fine}}, false);
        }
        give(102, of(102), 0, {{70, kRead, at[69]}, {82, kRead, at[69 + kOther]}, {94, kRead, at[93]}, {106, kRead, at[93 + kOther]}, {107, kWritten, {hidden}}}, false);
        give(103, of(103), 0, {{4, kRead, {both}}, {28, kRead, {still}}, {44, kRead, at[43]}, {58, kRead, at[43 + kOther]}, {70, kRead, at[69]}, {82, kRead, at[69 + kOther]},
                               {94, kRead, at[93]}, {106, kRead, at[93 + kOther]}, {108, kRead, {hidden}}, {109, kWritten, {outputs[0]}}}, true, true);
    }
    // Our shader: input at 0, clamping sampler at 1, output at 2.
    void give_ours(const std::vector<uint32_t>& code, int size, int from) {
        const uint32_t id = kResize;
        Pass& p = passes[id];
        if (!p.pipeline) {
            const VkDescriptorSetLayoutBinding all[] = {{0, kRead, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}, {1, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}, {2, kWritten, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}};
            const VkDescriptorSetLayoutCreateInfo set{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, nullptr, 0, 3, all};
            must(CreateDescriptorSetLayout(device, &set, nullptr, &p.set), "vkCreateDescriptorSetLayout");
            const VkPushConstantRange numbers{VK_SHADER_STAGE_COMPUTE_BIT, 0, 12};
            const VkPipelineLayoutCreateInfo layout{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, nullptr, 0, 1, &p.set, 1, &numbers};
            must(CreatePipelineLayout(device, &layout, nullptr, &p.layout), "vkCreatePipelineLayout");
            pipeline(p, code);
        }
        const VkDescriptorSetAllocateInfo info{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, nullptr, sets, 1, &p.set};
        VkDescriptorSet set = VK_NULL_HANDLE;
        must(AllocateDescriptorSets(device, &info, &set), "vkAllocateDescriptorSets");
        for (int flight = 0; flight < kFlights; ++flight) bound[{flight, int(id), size * kInputs + from}] = set;
        const VkDescriptorImageInfo images[] = {{VK_NULL_HANDLE, (size ? sizes[size_t(size) - 1] : inputs[from])->view, VK_IMAGE_LAYOUT_GENERAL}, {held_edge, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED}, {VK_NULL_HANDLE, sizes[size_t(size)]->view, VK_IMAGE_LAYOUT_GENERAL}};
        const VkDescriptorType types[] = {kRead, VK_DESCRIPTOR_TYPE_SAMPLER, kWritten};
        VkWriteDescriptorSet writes[3];
        for (uint32_t i = 0; i < 3; ++i) writes[i] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, set, i, 0, 1, types[i], &images[i], nullptr, nullptr};
        UpdateDescriptorSets(device, 3, writes, 0, nullptr);
    }

    // Dispatches a shader for the size of `over`. turn is the level, as numbered by the shader.
    void step(Flight& f, uint32_t id, int way, int turn, const Picture* over, uint32_t gw = 8, uint32_t gh = 8) {
        const Pass& p = passes.at(id);
        const int32_t numbers[3] = {turn == 0, turn, way};
        const VkDescriptorSet set = bound.at({int(&f - flights), int(id), way});
        CmdBindPipeline(f.commands, VK_PIPELINE_BIND_POINT_COMPUTE, p.pipeline);
        CmdBindDescriptorSets(f.commands, VK_PIPELINE_BIND_POINT_COMPUTE, p.layout, 0, 1, &set, 0, nullptr);
        CmdPushConstants(f.commands, p.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 12, numbers);
        CmdDispatch(f.commands, (over->w + gw - 1) / gw, (over->h + gh - 1) / gh, 1);
    }

    void look_4(Flight& f, uint64_t count) {
        const uint32_t layer = uint32_t(count % 2);
        const VkImageCopy whole{{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, layer, 1}, {}, {uint32_t(width), uint32_t(height), 1}};
        CmdCopyImage(f.commands, inputs[count % kInputs]->image, VK_IMAGE_LAYOUT_GENERAL, both->image, VK_IMAGE_LAYOUT_GENERAL, 1, &whole);
        const VkMemoryBarrier copied{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT};
        CmdPipelineBarrier(f.commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &copied, 0, nullptr, 0, nullptr);
        for (int i = 0; i < 7; ++i) step(f, kResize, i * kInputs + (i ? 0 : int(count % kInputs)), 0, sizes[size_t(i)], 16, 16), then(f);
        step(f, 101, 0, 0, sizes[6]), then(f);
        for (int i = 0; i < 6; ++i) {
            for (int size = 0; size < kTen; ++size) step(f, 104 + uint32_t(i), 0, size, at[7 + 2 * i][size_t(size)]);
            // Shaders 110, 111 and 112.
            if (i >= 3) step(f, 107 + uint32_t(i), 0, 0, at[19 + 2 * (i - 3)][0]);
            then(f);
        }
        // Motion at each size, using the previous one, and the occlusion of the previous size.
        for (int turn = 0; turn <= kTen; ++turn)
            for (int i = 0; i < 7; ++i) {
                if (turn == 0 && i < 2) step(f, 113 + uint32_t(i), 0, 0, i ? still : at[25][0]);
                for (int way = 0; way < kWays; ++way) {
                    const int o = way * kOther, fine = turn - (kTen - kFine);
                    if (turn < kTen) step(f, 115 + uint32_t(i), way, turn, at[31 + 2 * i + o][size_t(turn)], 8, 4);
                    if (turn < kTen && fine >= 0 && i < 6) step(f, 128 + uint32_t(i), way, fine, at[83 + 2 * i + o][size_t(fine)], 8, 4);
                    if (turn > 0 && i < 6) step(f, 122 + uint32_t(i), way, turn - 1, at[59 + 2 * i + o][size_t(turn - 1)], 8, 4);
                }
                then(f);
            }
        step(f, 102, 0, 0, hidden, 16, 16), then(f);
    }
    void make_4(Flight& f) { step(f, 103, 0, 0, outputs[0], 16, 16); }

    uint32_t of(uint32_t id) const { return wide == 1 && id > 256 ? id + 23 : id; }

    void build_3(const Shaders& code) {
        const int m = wide;
        auto add = [&](uint32_t id, bool constants, int samplers, int read, int written) { pass(of(id), code.at(of(id)), constants, samplers, read, written); };
        add(255, true, 1, 1, kLevels), add(256, true, 2, 5, 1);
        add(267, false, 1, 1, m), add(268, false, 1, m, m), add(269, false, 1, m, 2 * m), add(270, false, 1, 2 * m, 2 * m);
        add(275, false, 1, 6 * m, 2), add(276, false, 1, 2, 2), add(277, false, 1, 2, 2), add(278, false, 1, 2, 2), add(279, true, 1, 2, kFlowOut);
        add(257, true, 2, 4 * m + 1, 3);
        for (uint32_t id : {259u, 263u}) {
            add(id, false, 1, 3, 2 * m), add(id + 1, false, 1, 2 * m, 2 * m), add(id + 2, false, 1, 2 * m, 2 * m), add(id + 3, true, 2, 2 * m + 2, 1);
        }
        add(258, true, 2, 4 * m + 2, m), add(271, false, 1, m, m), add(272, false, 1, m, m), add(273, false, 1, m, m), add(274, true, 2, m + 1, 1);

        for (int i = 0; i < kLevels; ++i) {
            flow.push_back(picture(flow_w >> i, flow_h >> i, VK_FORMAT_R8_UNORM));
            const uint32_t hw = (flow[size_t(i)]->w + 1) / 2, hh = (flow[size_t(i)]->h + 1) / 2, qw = (hw + 1) / 2, qh = (hh + 1) / 2;
            Alpha& a = alpha[i];
            a.one = several(m, hw, hh), a.two = several(m, hw, hh), a.three = several(2 * m, qw, qh);
            for (Pictures& out : a.out) out = several(2 * m, qw, qh);
        }
        auto size = [&](int level) { return alpha[level].out[0][0]; };
        beta_one = several(2, size(0)->w, size(0)->h), beta_two = several(2, size(0)->w, size(0)->h);
        for (int i = 0; i < kFlowOut; ++i) beta_out.push_back(picture(size(0)->w >> i, size(0)->h >> i, VK_FORMAT_R8_UNORM));
        auto step = [&](Gamma& g, int level, int one, int two) {
            const Picture* like = size(level);
            g.one = several(one, like->w, like->h), g.two = several(two, like->w, like->h);
            g.out = picture(like->w, like->h, VK_FORMAT_R16G16B16A16_SFLOAT);
        };
        for (int i = 0; i < kLevels; ++i) step(gamma[i], kLevels - 1 - i, std::max(3, 2 * m), 2 * m);
        for (int i = 0; i < kDetails; ++i) step(delta[i], kDetails - 1 - i, std::max(3, 2 * m), 2 * m), step(detail[i], kDetails - 1 - i, m, m);
    }

    void build(const Shaders& code) {
        for (Picture*& p : inputs) p = picture(uint32_t(width), uint32_t(height), VK_FORMAT_R8G8B8A8_UNORM, true);
        for (Picture*& p : outputs) p = picture(uint32_t(width), uint32_t(height), VK_FORMAT_R8G8B8A8_UNORM, true);
        if (!null_views) blank = picture(1, 1);
        flow_w = std::max(1u, uint32_t(float(width) / inverse_flow)), flow_h = std::max(1u, uint32_t(float(height) / inverse_flow));
        clear_edge = sampler(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_COMPARE_OP_NEVER, VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK);
        white_edge = sampler(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_COMPARE_OP_NEVER, VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE);
        held_edge = sampler(VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_COMPARE_OP_ALWAYS, VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK);

        const VkCommandPoolCreateInfo pools{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, nullptr, VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, family};
        must(CreateCommandPool(device, &pools, nullptr, &pool), "vkCreateCommandPool");
        const VkQueryPoolCreateInfo asks{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, nullptr, 0, VK_QUERY_TYPE_TIMESTAMP, 2 * kFlights, 0};
        must(CreateQueryPool(device, &asks, nullptr, &queries), "vkCreateQueryPool");
        for (Flight& f : flights) {
            const VkCommandBufferAllocateInfo one{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
            must(AllocateCommandBuffers(device, &one, &f.commands), "vkAllocateCommandBuffers");
            const VkFenceCreateInfo free{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
            must(CreateFence(device, &free, nullptr, &f.fence), "vkCreateFence");
            const VkExportSemaphoreCreateInfo outside{VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, nullptr, kSemaphoreKind};
            const VkSemaphoreCreateInfo signal{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &outside, 0};
            must(CreateSemaphore(device, &signal, nullptr, &f.ready), "vkCreateSemaphore"), must(CreateSemaphore(device, &signal, nullptr, &f.done), "vkCreateSemaphore");
            const VkBufferCreateInfo buffer{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, nullptr, 0, kApart * (kSets + 1), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr};
            must(CreateBuffer(device, &buffer, nullptr, &f.buffer), "vkCreateBuffer");
            VkMemoryRequirements needs{};
            GetBufferMemoryRequirements(device, f.buffer, &needs);
            f.memory = allocate(needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, nullptr);
            must(BindBufferMemory(device, f.buffer, f.memory, 0), "vkBindBufferMemory");
            must(MapMemory(device, f.memory, 0, VK_WHOLE_SIZE, 0, reinterpret_cast<void**>(&f.mapped)), "vkMapMemory");
        }
        fresh_model ? build_4(code) : build_3(code);
    }

    // Dispatches a shader for the size of `like`, in groups of `group`.
    void go(Flight& f, uint32_t id, int constants, std::initializer_list<VkSampler> samplers, const Pictures& read, const Pictures& written, uint32_t w, uint32_t h, uint32_t group) {
        const Pass& p = passes.at(of(id));
        VkWriteDescriptorSet writes[32];
        VkDescriptorImageInfo images[32];
        uint32_t n = 0;
        auto put = [&](uint32_t slot, VkDescriptorType type, VkSampler sampler, VkImageView view) {
            images[n] = {sampler, view, view ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_UNDEFINED};
            writes[n] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, VK_NULL_HANDLE, slot, 0, 1, type, &images[n], nullptr, nullptr}, ++n;
        };
        uint32_t at = 16;
        for (VkSampler s : samplers) put(at++, VK_DESCRIPTOR_TYPE_SAMPLER, s, VK_NULL_HANDLE);
        at = 32;
        for (const Picture* i : read) put(at++, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_NULL_HANDLE, i ? i->view : null_views ? VkImageView(VK_NULL_HANDLE) : blank->view);
        at = 48;
        for (const Picture* i : written) put(at++, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_NULL_HANDLE, i->view);
        const VkDescriptorBufferInfo buffer{f.buffer, kApart * VkDeviceSize(std::max(0, constants)), sizeof(Constants)};
        if (constants >= 0) writes[n++] = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, nullptr, VK_NULL_HANDLE, 0, 0, 1, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, nullptr, &buffer, nullptr};
        CmdBindPipeline(f.commands, VK_PIPELINE_BIND_POINT_COMPUTE, p.pipeline);
        CmdPushDescriptorSetKHR(f.commands, VK_PIPELINE_BIND_POINT_COMPUTE, p.layout, 0, n, writes);
        CmdDispatch(f.commands, (w + group - 1) / group, (h + group - 1) / group, 1);
    }
    void then(Flight& f) {  // Barrier between passes that depend on each other.
        const VkMemoryBarrier all{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_SHADER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
        CmdPipelineBarrier(f.commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &all, 0, nullptr, 0, nullptr);
    }

    static Pictures join(std::initializer_list<Pictures> parts) {
        Pictures out;
        for (const Pictures& p : parts) out.insert(out.end(), p.begin(), p.end());
        return out;
    }
    static Pictures first(const Pictures& p, int n) { return {p.begin(), p.begin() + n}; }

    // Analyzes a new game frame. Runs once per frame.
    void look(Flight& f, uint64_t count) {
        go(f, 255, kPlain, {clear_edge}, {inputs[count % kInputs]}, flow, flow_w, flow_h, 64), then(f);
        for (int stage = 0; stage < 4; ++stage) {
            for (int i = 0; i < kLevels; ++i) {
                Alpha& a = alpha[i];
                const Pictures& from = stage == 0 ? Pictures{flow[size_t(i)]} : stage == 1 ? a.one : stage == 2 ? a.two : a.three;
                const Pictures& to = stage == 0 ? a.one : stage == 1 ? a.two : stage == 2 ? a.three : a.out[count % kHistory];
                go(f, 267 + uint32_t(stage), -1, {clear_edge}, from, to, to[0]->w, to[0]->h, 8);
            }
            then(f);
        }
        const uint32_t w = beta_one[0]->w, h = beta_one[0]->h;
        go(f, 275, -1, {white_edge}, join({alpha[0].out[(count + 1) % kHistory], alpha[0].out[(count + 2) % kHistory], alpha[0].out[count % kHistory]}), beta_one, w, h, 8), then(f);
        go(f, 276, -1, {clear_edge}, beta_one, beta_two, w, h, 8), then(f);
        go(f, 277, -1, {clear_edge}, beta_two, beta_one, w, h, 8), then(f);
        go(f, 278, -1, {clear_edge}, beta_one, beta_two, w, h, 8), then(f);
        go(f, 279, kMiddle, {clear_edge}, beta_two, beta_out, w, h, 32), then(f);
    }

    // Generates a frame at a position: computes the motion up to that point from the smallest to
    // the largest size, and then the final image.
    void make(Flight& f, uint64_t count, Picture* out) {
        const int m = wide;
        for (int i = 0; i < kLevels; ++i) {
            const int level = kLevels - 1 - i, fine = i - (kLevels - kDetails);
            Picture *before = i ? gamma[i - 1].out : nullptr, *moves = beta_out[size_t(std::min(level, kFlowOut - 1))];
            const Pictures seen = join({alpha[level].out[(count + 2) % kHistory], alpha[level].out[count % kHistory]});
            const uint32_t w = gamma[i].out->w, h = gamma[i].out->h;
            Picture* rough = fine > 0 ? before : nullptr;
            for (int stage = 0; stage < 5; ++stage) {
                auto moving = [&](Gamma& g, uint32_t shaders, Picture* last, int constants) {
                    if (stage == 0) go(f, 257, constants, {white_edge, held_edge}, join({seen, {last}}), first(g.one, 3), w, h, 8);
                    if (stage == 1) go(f, shaders, -1, {clear_edge}, first(g.one, 3), g.two, w, h, 8);
                    if (stage == 2) go(f, shaders + 1, -1, {clear_edge}, g.two, first(g.one, 2 * m), w, h, 8);
                    if (stage == 3) go(f, shaders + 2, -1, {clear_edge}, first(g.one, 2 * m), g.two, w, h, 8);
                    if (stage == 4) go(f, shaders + 3, constants, {clear_edge, held_edge}, join({g.two, {last, moves}}), {g.out}, w, h, 8);
                };
                moving(gamma[i], 259, before, i ? kMoment : kFirstLevel);
                if (fine >= 0) {
                    const int constants = fine ? kMoment : kFirstDetail;
                    moving(delta[fine], 263, rough, constants);
                    Gamma& d = detail[fine];
                    if (stage == 0) go(f, 258, constants, {white_edge, held_edge}, join({seen, {rough, fine ? delta[fine - 1].out : nullptr}}), d.two, w, h, 8);
                    if (stage == 1) go(f, 271, -1, {clear_edge}, d.two, d.one, w, h, 8);
                    if (stage == 2) go(f, 272, -1, {clear_edge}, d.one, d.two, w, h, 8);
                    if (stage == 3) go(f, 273, -1, {clear_edge}, d.two, d.one, w, h, 8);
                    if (stage == 4) go(f, 274, constants, {clear_edge, held_edge}, join({d.one, {fine ? detail[fine - 1].out : nullptr}}), {d.out}, w, h, 8);
                }
                then(f);
            }
        }
        go(f, 256, kMoment, {clear_edge, held_edge},
           {inputs[(count + 1) % kInputs], inputs[count % kInputs], gamma[kLevels - 1].out, delta[kDetails - 1].out, detail[kDetails - 1].out}, {out}, out->w, out->h, 16);
    }

    bool run(int which, uint64_t count, bool fresh, std::optional<float> phase) {
        Flight& f = flights[which];
        if (WaitForFences(device, 1, &f.fence, VK_TRUE, 1'000'000'000) != VK_SUCCESS) return false;
        if (uint64_t t[2]; f.timed && tick > 0 && GetQueryPoolResults(device, queries, uint32_t(2 * which), 2, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS) {
            spent += float(double(t[1] - t[0]) * double(tick) / 1e6), made += f.makes;
            if (made >= 20) ms = spent / float(made), spent = 0, made = 0;
        }
        ResetFences(device, 1, &f.fence);
        for (int i = 0; i < kSets; ++i) {
            Constants c;
            c.inverse_flow = inverse_flow, c.moment = i == kPlain ? 0 : i == kMiddle ? 0.5f : phase.value_or(0.5f);
            c.first = i == kFirstLevel, c.first_detail = i == kFirstDetail;
            std::memcpy(f.mapped + kApart * VkDeviceSize(i), &c, sizeof c);
        }
        const NewConstants fresh_ones{phase.value_or(0.5f), int32_t(count & 0xffffff), 0, 0, inverse_flow, 0.5f};
        std::memcpy(f.mapped + kApart * VkDeviceSize(kSets), &fresh_ones, sizeof fresh_ones);
        const VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
        BeginCommandBuffer(f.commands, &begin);
        // First use. Transition all images, but keep the ones OpenGL has already written.
        if (!started) {
            std::vector<VkImageMemoryBarrier> ready;
            for (const auto& p : all)
                ready.push_back({VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, 0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_GENERAL, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, p->image, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, VK_REMAINING_ARRAY_LAYERS}});
            for (int i = 0; i < kInputs; ++i) ready[size_t(i)].oldLayout = VK_IMAGE_LAYOUT_GENERAL;
            CmdPipelineBarrier(f.commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0, 0, nullptr, 0, nullptr, uint32_t(ready.size()), ready.data());
            const VkClearColorValue nothing{};
            const VkImageSubresourceRange whole{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, VK_REMAINING_ARRAY_LAYERS};
            for (size_t i = kInputs; i < all.size(); ++i) CmdClearColorImage(f.commands, all[i]->image, VK_IMAGE_LAYOUT_GENERAL, &nothing, 1, &whole);
            const VkMemoryBarrier clean{VK_STRUCTURE_TYPE_MEMORY_BARRIER, nullptr, VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT};
            CmdPipelineBarrier(f.commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &clean, 0, nullptr, 0, nullptr);
            started = true;
        }
        f.timed = true, f.makes = phase.has_value();
        CmdResetQueryPool(f.commands, queries, uint32_t(2 * which), 2);
        CmdWriteTimestamp(f.commands, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queries, uint32_t(2 * which));
        if (fresh) fresh_model ? look_4(f, count) : look(f, count);
        if (phase) fresh_model ? make_4(f) : make(f, count, outputs[which]);
        CmdWriteTimestamp(f.commands, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queries, uint32_t(2 * which + 1));
        EndCommandBuffer(f.commands);
        const VkPipelineStageFlags from = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
        const VkSubmitInfo go{VK_STRUCTURE_TYPE_SUBMIT_INFO, nullptr, 1, &f.ready, &from, 1, &f.commands, 1, &f.done};
        return QueueSubmit(queue, 1, &go, f.fence) == VK_SUCCESS;
    }

#ifdef _WIN32
    std::vector<void*> given;  // OpenGL doesn't close them.
    Handle share(VkDeviceMemory memory) {
        const MemoryHandleInfo info{VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR, nullptr, memory, kMemoryKind};
        return GetMemoryWin32HandleKHR(device, &info, &given.emplace_back()), given.back();
    }
    Handle share(VkSemaphore s) {
        const SemaphoreHandleInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_GET_WIN32_HANDLE_INFO_KHR, nullptr, s, kSemaphoreKind};
        return GetSemaphoreWin32HandleKHR(device, &info, &given.emplace_back()), given.back();
    }
#elif !defined(__ANDROID__)
    Handle share(VkDeviceMemory memory) {
        const MemoryHandleInfo info{VK_STRUCTURE_TYPE_MEMORY_GET_FD_INFO_KHR, nullptr, memory, kMemoryKind};
        Handle out = kNoHandle;
        return GetMemoryFdKHR(device, &info, &out), out;
    }
    Handle share(VkSemaphore s) {
        const SemaphoreHandleInfo info{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, nullptr, s, kSemaphoreKind};
        Handle out = kNoHandle;
        return GetSemaphoreFdKHR(device, &info, &out), out;
    }
#endif
#ifdef __ANDROID__
    Shared share(const Picture* p) { return {p->buffer, 0}; }
#else
    Shared share(const Picture* p) { return {share(p->memory), p->size}; }
#endif
};

std::unique_ptr<FrameGen> FrameGen::make(int width, int height, const FrameGenLook& look, const std::array<uint8_t, 16>& uuid, std::string& error) {
    try {
        auto impl = std::make_unique<Impl>();
        impl->width = width, impl->height = height, impl->fresh_model = look.model == 4, impl->wide = look.performance ? 1 : 2, impl->inverse_flow = 100.f / float(look.flow);
        if (look.model == 4 && look.performance) impl->inverse_flow = std::min(100.f / float(FrameGenLook::kFlowLeast), 2 * impl->inverse_flow);
        const bool half = impl->open(uuid);
        const Shaders code = look.model == 4 ? model_4(look.dll, half) : model_3(look.dll, half);
        if (code.empty()) throw std::runtime_error(tr("a Lossless.dll não tem os shaders do vulkan", "Lossless.dll has no shaders for vulkan"));
        impl->build(code);
        return std::unique_ptr<FrameGen>(new FrameGen(std::move(impl)));
    } catch (const std::exception& e) {
        error = e.what();
        return nullptr;
    }
}
FrameGen::FrameGen(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
FrameGen::~FrameGen() = default;
FrameGen::Shared FrameGen::input(int i) { return impl_->share(impl_->inputs[i]); }
FrameGen::Shared FrameGen::output(int i) { return impl_->share(impl_->outputs[i]); }
#ifdef __ANDROID__
bool FrameGen::ready(int flight, int fence) {
    const VkImportSemaphoreFdInfoKHR info{VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_FD_INFO_KHR, nullptr, impl_->flights[flight].ready, VK_SEMAPHORE_IMPORT_TEMPORARY_BIT, kSemaphoreKind, fence};
    return impl_->ImportSemaphoreFdKHR(impl_->device, &info) == VK_SUCCESS;
}
int FrameGen::done(int flight) {
    const VkSemaphoreGetFdInfoKHR info{VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR, nullptr, impl_->flights[flight].done, kSemaphoreKind};
    int out = -1;
    return impl_->GetSemaphoreFdKHR(impl_->device, &info, &out), out;
}
#else
FrameGen::Handle FrameGen::ready(int flight) { return impl_->share(impl_->flights[flight].ready); }
FrameGen::Handle FrameGen::done(int flight) { return impl_->share(impl_->flights[flight].done); }
#endif
bool FrameGen::run(int flight, uint64_t count, bool fresh, std::optional<float> phase) { return impl_->run(flight, count, fresh, phase); }
float FrameGen::gpu_ms() const { return impl_->ms; }
int FrameGen::width() const { return impl_->width; }
int FrameGen::height() const { return impl_->height; }

}  // namespace catui
