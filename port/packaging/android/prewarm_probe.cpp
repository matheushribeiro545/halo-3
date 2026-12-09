// A warm probe reads the pack header, file metadata and completion stamp. A cache
// miss loads the game library and creates the logical device and shader modules.
#include <jni.h>
// The loader is opened with dlopen only while probing the system driver, so this library never maps libvulkan.so
// into the :game or :prewarm processes ahead of a user-selected driver (port/sdk/runtime/vulkan_host_linux.c).
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <sys/stat.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>
#include "../../shaders/shader_pack.h"
#include "../../sdk/d3d/pipeline_cache.h"
#include "../../sdk/d3d/vulkan_profile.h"

namespace {
uint64_t mix(uint64_t hash, const void *bytes, size_t length)
{
    const auto *p = static_cast<const unsigned char *>(bytes);
    while (length--) hash = (hash ^ *p++) * UINT64_C(1099511628211);
    return hash;
}

uint64_t file_identity(uint64_t hash, const std::string &path)
{
    struct stat st = {};
    stat(path.c_str(), &st);
    const uint64_t identity[] = {st.st_ino, (uint64_t)st.st_size, (uint64_t)st.st_ctim.tv_sec,
                                 (uint64_t)st.st_ctim.tv_nsec, (uint64_t)st.st_mtim.tv_sec,
                                 (uint64_t)st.st_mtim.tv_nsec};
    return mix(mix(hash, path.c_str(), path.size() + 1), identity, sizeof(identity));
}

struct Driver {
    uint64_t identity = 0;
    std::string error;
};

// Same names as the Vulkan prototypes (absent under VK_NO_PROTOTYPES), so probe_driver reads like plain Vulkan.
#define PROBE_GLOBAL_FUNCTIONS(X) X(vkEnumerateInstanceExtensionProperties) X(vkCreateInstance)
#define PROBE_INSTANCE_FUNCTIONS(X)                                                                                    \
    X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties)                                \
    X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceFormatProperties)                                 \
    X(vkEnumerateDeviceExtensionProperties)
// Vulkan 1.1 entry points: a 1.0 loader returns null for them, and probe_vulkan only calls them on 1.3.
#define PROBE_INSTANCE_FUNCTIONS_1_1(X) X(vkGetPhysicalDeviceFeatures2) X(vkGetPhysicalDeviceProperties2)
#define PROBE_DECLARE(name) PFN_##name name;
PFN_vkGetInstanceProcAddr vkGetInstanceProcAddr;
PROBE_GLOBAL_FUNCTIONS(PROBE_DECLARE)
PROBE_INSTANCE_FUNCTIONS(PROBE_DECLARE)
PROBE_INSTANCE_FUNCTIONS_1_1(PROBE_DECLARE)

bool load_instance_functions(VkInstance instance)
{
    bool loaded = true;
#define PROBE_LOAD(name) loaded &= (name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name))) != nullptr;
    if (instance == VK_NULL_HANDLE) {
        PROBE_GLOBAL_FUNCTIONS(PROBE_LOAD)
    } else {
        PROBE_INSTANCE_FUNCTIONS(PROBE_LOAD)
#define PROBE_LOAD_OPTIONAL(name) name = reinterpret_cast<PFN_##name>(vkGetInstanceProcAddr(instance, #name));
        PROBE_INSTANCE_FUNCTIONS_1_1(PROBE_LOAD_OPTIONAL)
#undef PROBE_LOAD_OPTIONAL
    }
#undef PROBE_LOAD
    return loaded;
}

// Use a 1.0 instance on older Android loaders so their physical devices can still
// be named. Only call the 1.1+ query functions after both version checks pass.
Driver probe_vulkan(unsigned abi);

Driver probe_driver(unsigned abi)
{
    const char *unavailable = "Android could not start Vulkan. Check for a system update and restart your phone.";
    void *library = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!library) return {0, unavailable};
    vkGetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(library, "vkGetInstanceProcAddr"));
    Driver result = {0, unavailable};
    if (vkGetInstanceProcAddr && load_instance_functions(VK_NULL_HANDLE)) result = probe_vulkan(abi);
    dlclose(library);
    return result;
}

Driver probe_vulkan(unsigned abi)
{
    uint32_t loader = VK_API_VERSION_1_0;
    auto enumerate_version = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        vkGetInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    if (enumerate_version) enumerate_version(&loader);
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.apiVersion = loader < VK_API_VERSION_1_3 ? loader : VK_API_VERSION_1_3;
    VkInstanceCreateInfo info = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    info.pApplicationInfo = &app;
    VkInstance instance;
    if (vkCreateInstance(&info, nullptr, &instance) != VK_SUCCESS)
        return {0, "Android could not start Vulkan. Check for a system update and restart your phone."};
    if (!load_instance_functions(instance)) {
        if (vkDestroyInstance) vkDestroyInstance(instance, nullptr);
        return {0, "Android could not start Vulkan. Check for a system update and restart your phone."};
    }
    uint32_t extension_count = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &extension_count, nullptr);
    std::vector<VkExtensionProperties> instance_extensions(extension_count);
    bool surface = false, android_surface = false;
    if (extension_count && vkEnumerateInstanceExtensionProperties(nullptr, &extension_count, instance_extensions.data()) == VK_SUCCESS) {
        for (const auto &e : instance_extensions) {
            surface |= !strcmp(e.extensionName, VK_KHR_SURFACE_EXTENSION_NAME);
            android_surface |= !strcmp(e.extensionName, "VK_KHR_android_surface");
        }
    }
    Driver result = {0, "Android could not find a Vulkan GPU. Check for a system update and restart your phone."};
    uint32_t count = 0;
    vkEnumeratePhysicalDevices(instance, &count, nullptr);
    std::vector<VkPhysicalDevice> devices(count);
    if (count && vkEnumeratePhysicalDevices(instance, &count, devices.data()) == VK_SUCCESS) {
        for (auto device : devices) {
            VkPhysicalDeviceProperties p;
            vkGetPhysicalDeviceProperties(device, &p);
            const char *missing = nullptr;
            bool pack_requirement = false;
            if (p.apiVersion < VK_API_VERSION_1_3 || loader < VK_API_VERSION_1_3 || !vkGetPhysicalDeviceFeatures2 ||
                !vkGetPhysicalDeviceProperties2) {
                missing = "Vulkan 1.3 with dynamic rendering";
            } else {
                s_device_features f;
                chain_features(&f);
                vkGetPhysicalDeviceFeatures2(device, &f.features);
                VkPhysicalDeviceDescriptorIndexingProperties indexing = {};
                indexing.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES;
                VkPhysicalDeviceProperties2 props = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &indexing};
                vkGetPhysicalDeviceProperties2(device, &props);
                uint32_t n = 0;
                vkGetPhysicalDeviceQueueFamilyProperties(device, &n, nullptr);
                std::vector<VkQueueFamilyProperties> queues(n);
                vkGetPhysicalDeviceQueueFamilyProperties(device, &n, queues.data());
                bool graphics = false;
                for (const auto &q : queues) graphics |= vulkan_profile::graphics_compute(q);
                if (!graphics) missing = "a combined graphics and compute queue";
                if (!missing) missing = vulkan_profile::format_requirement(device, vkGetPhysicalDeviceFormatProperties);
                if (!missing && !surface) missing = "screen presentation (VK_KHR_surface)";
                if (!missing && !android_surface) missing = "Android screen presentation (VK_KHR_android_surface)";
                n = 0;
                vkEnumerateDeviceExtensionProperties(device, nullptr, &n, nullptr);
                std::vector<VkExtensionProperties> extensions(n);
                bool swapchain = false;
                if (n && vkEnumerateDeviceExtensionProperties(device, nullptr, &n, extensions.data()) == VK_SUCCESS)
                    for (const auto &e : extensions) swapchain |= !strcmp(e.extensionName, VK_KHR_SWAPCHAIN_EXTENSION_NAME);
                if (!missing && !swapchain) missing = "screen presentation (VK_KHR_swapchain)";
                if (!missing) {
                    missing = vulkan_profile::requirement(f, p.limits, indexing, abi);
                    pack_requirement = missing && abi != vulkan_profile::performance &&
                        !vulkan_profile::requirement(f, p.limits, indexing, vulkan_profile::performance);
                }
            }
            if (missing) {
                if (!result.identity) {
                    char detail[640];
                    snprintf(detail, sizeof(detail), "Your GPU (%s, Vulkan %u.%u) lacks %s. %s",
                             p.deviceName, VK_VERSION_MAJOR(p.apiVersion), VK_VERSION_MINOR(p.apiVersion), missing,
                             pack_requirement ? "Choose Performance shaders in launcher Settings and try again."
                                              : "Check for an Android system update, or use another device.");
                    result.error = detail;
                }
                continue;
            }
            const uint32_t id[] = {p.vendorID, p.deviceID, p.driverVersion};
            uint64_t hash = result.identity ? result.identity : UINT64_C(14695981039346656037);
            result.identity = mix(mix(hash, id, sizeof(id)), p.pipelineCacheUUID, VK_UUID_SIZE);
            result.error.clear();
        }
    }
    vkDestroyInstance(instance, nullptr);
    return result;
}

std::string path(JNIEnv *env, jstring value)
{
    const char *text = env->GetStringUTFChars(value, nullptr);
    if (!text) return {};
    std::string result(text);
    env->ReleaseStringUTFChars(value, text);
    return result;
}
}

extern "C" JNIEXPORT jlong JNICALL Java_io_github_summers_1aaron_halo3_PipelinePrewarm_probe(
    JNIEnv *env, jclass, jstring packPath, jstring dataPath, jstring contentPath, jstring apkPath,
    jstring driverPath, jstring driverLibrary)
{
    const auto pack = path(env, packPath), data = path(env, dataPath), content = path(env, contentPath);
    const auto apk = path(env, apkPath), driver_dir = path(env, driverPath), driver_lib = path(env, driverLibrary);
    if (env->ExceptionCheck()) return 0;
    union { s_shader_pack_file_header source; s_shader_pack_file_header_v3 original; } header = {};
    FILE *f = fopen(pack.c_str(), "rb");
    const size_t size = f ? fread(&header, 1, sizeof(header), f) : 0;
    if (f) fclose(f);
    if (size < sizeof(header) || header.source.magic != SHADER_PACK_MAGIC ||
        (header.source.version != SHADER_PACK_VERSION && header.source.version != SHADER_PACK_VERSION_XENOS)) {
        env->ThrowNew(env->FindClass("java/io/IOException"), "Cannot read the selected shader pack.");
        return 0;
    }
    const bool source = header.source.version == SHADER_PACK_VERSION;
    const uint32_t abi = source ? 0 : header.original.abi_version;
    // Each pack ABI has its own profile. Cache only successful probes; errors are retryable.
    static Driver drivers[3];
    Driver custom;
    if (!driver_dir.empty()) {
        // A user-selected driver is never loaded into the launcher process (each libadrenotools open adds a linker
        // namespace that cannot be unloaded). Its files identify it; the :prewarm process checks the device itself.
        // Re-importing a driver replaces its files, so the identity follows without a per-process memo.
        custom.identity = file_identity(file_identity(UINT64_C(14695981039346656037), driver_dir + "/" + driver_lib),
                                        driver_dir + "/meta.json") | 1;
    }
    Driver &driver = !driver_dir.empty() ? custom : drivers[source ? 0 : abi == XE_ABI_VERSION_BINDLESS ? 2 : 1];
    if (!driver.identity) driver = probe_driver(source ? vulkan_profile::performance : abi);
    if (!driver.identity) {
        env->ThrowNew(env->FindClass("io/github/summers_aaron/halo3/PipelinePrewarm$IncompatibleGpu"),
                      driver.error.c_str());
        return 0;
    }
    const uint32_t crc = source ? header.source.table_crc32 : header.original.table_crc32;
    char seed[64], cache[64];
    pipeline_seed_filename(seed, abi, crc);
    vulkan_cache_filename(cache, abi, crc);
    // The APK identity covers both its seed and renderer code. Updater/importer publish external files by rename.
    uint64_t stamp = file_identity(file_identity(driver.identity, apk), pack);
    stamp = file_identity(stamp, pack.substr(0, pack.rfind('/') + 1) + seed);
    stamp = file_identity(stamp, content + "/" + seed) | 1;
    const auto cache_path = data + "/" + cache;
    f = fopen(cache_path.c_str(), "rb");
    if (f) {
        const bool warm = read_pipeline_stamp(cache_path.c_str(), f) == stamp;
        fclose(f);
        if (warm) return 0;
    }
    return (jlong)stamp;
}
