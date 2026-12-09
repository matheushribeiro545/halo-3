// port/sdk/runtime (Linux, Android and macOS host): opens the Vulkan loader. Linux: libvulkan.so.1 (the soname every
// distribution ships; the unversioned libvulkan.so is only in development packages). macOS: libvulkan.1.dylib.
// Android: the system libvulkan.so, or a user-imported driver (Mesa Turnip, AdrenoTools package format) opened through
// libadrenotools when the launcher sets HALO3_VULKAN_DRIVER. RTLD_LOCAL keeps the loader's symbols out of the global
// namespace, where the game's own names live. Interface: port/sdk/d3d/vulkan_host.h.
#include "../d3d/vulkan_host.h"

#include <dlfcn.h>

#ifdef __ANDROID__
#include <adrenotools/driver.h>
#include <android/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

// Set by the launcher (VulkanDrivers.java) for the :game and :prewarm processes; read on every open so a reused
// process follows the current selection. An empty or missing HALO3_VULKAN_DRIVER selects the system driver.
static const char *environment(const char *name)
{
    const char *value = getenv(name);
    return value != 0 && value[0] != '\0' ? value : 0;
}

static void *open_custom_driver(const char *directory)
{
    const char *library = environment("HALO3_VULKAN_DRIVER_LIB");
    const char *hooks = environment("HALO3_VULKAN_HOOKS");
    const char *cache = environment("HALO3_VULKAN_CACHE");
    if (library == 0 || hooks == 0) {
        __android_log_print(ANDROID_LOG_ERROR, "Halo3", "vulkan: driver %s has no library or hook directory", directory);
        return 0;
    }
    if (cache != 0) {
        mkdir(cache, 0700);
        setenv("MESA_SHADER_CACHE_DIR", cache, 0); // Turnip's on-disk shader cache
        setenv("MESA_SHADER_CACHE_DISABLE", "false", 0); // Android Mesa builds default it off
    }
    // libadrenotools concatenates the directory and the library name.
    char driver_directory[4096];
    if (snprintf(driver_directory, sizeof(driver_directory), "%s/", directory) >= (int)sizeof(driver_directory))
        return 0;
    void *handle = adrenotools_open_libvulkan(RTLD_NOW | RTLD_LOCAL, ADRENOTOOLS_DRIVER_CUSTOM,
                                              environment("HALO3_VULKAN_TMP"), hooks, driver_directory, library, 0, 0);
    if (handle == 0) {
        const char *error = dlerror();
        __android_log_print(ANDROID_LOG_ERROR, "Halo3", "vulkan: adrenotools could not open %s%s: %s", driver_directory,
                            library, error != 0 ? error : "unknown error");
    }
    return handle; // no fallback to the system driver: the launcher reports the failure
}
#endif

void *port_vk_load_library(void)
{
#ifdef __ANDROID__
    const char *driver = environment("HALO3_VULKAN_DRIVER");
    if (driver != 0)
        return open_custom_driver(driver);
    return dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
#elif defined(__APPLE__)
    return dlopen("libvulkan.1.dylib", RTLD_NOW | RTLD_LOCAL);
#else
    return dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
#endif
}

void *port_vk_get_proc_addr(void *library, const char *name)
{
    return library != 0 ? dlsym(library, name) : 0;
}

void port_vk_unload_library(void *library)
{
    if (library != 0)
        dlclose(library);
}
