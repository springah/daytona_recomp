// Plume's Vulkan swap chain, seen as what it is. A file of its own, because plume's Vulkan header brings the whole of
// Vulkan with it.

#include "dt_plume_surface.h"

#include <cstdlib>
#include <cstring>
#include <type_traits>

#include "plume_vulkan.h"

namespace dt_plume {

bool HasSurface(const plume::RenderSwapChain& vulkan_chain) {
    // The constructor gives up half-way and says so on stderr only: without a surface, or with one that this device
    // cannot show anything on (then it never got to choosing a format).
    const auto& chain = static_cast<const plume::VulkanSwapChain&>(vulkan_chain);
    return chain.surface != VK_NULL_HANDLE && chain.pickedSurfaceFormat.format != VK_FORMAT_UNDEFINED;
}

namespace {
// How the constructor makes one. Volk keeps Vulkan's functions in pointers, so a test can put its own in front.
#if defined(_WIN32)
auto& g_make = vkCreateWin32SurfaceKHR;
#elif defined(__linux__)
auto& g_make = vkCreateXlibSurfaceKHR;
#elif defined(__APPLE__)
auto& g_make = vkCreateMetalSurfaceEXT;
#endif
int g_refusals_left = 0;

template <typename F>
struct Refusing;
template <typename... Args>
struct Refusing<VkResult(VKAPI_PTR*)(Args...)> {
    static inline VkResult(VKAPI_PTR* real)(Args...) = nullptr;
    static VKAPI_ATTR VkResult VKAPI_CALL Make(Args... args) {
        if (g_refusals_left <= 0) return real(args...);
        --g_refusals_left;
        return VK_ERROR_NATIVE_WINDOW_IN_USE_KHR;
    }
};
}  // namespace

void TestRefuseSurfaces(const char* reason) {
    static const char* const test = std::getenv("DT_TEST_NO_SURFACE");
    if (test == nullptr) return;
    static bool done = false;
    const char* const when = std::strchr(test, ':');
    if (done || when == nullptr || std::strstr(reason, when + 1) == nullptr) return;
    done = true;
    g_refusals_left = std::atoi(test);
    using R = Refusing<std::remove_reference_t<decltype(g_make)>>;
    R::real = g_make;
    g_make = &R::Make;
}

}  // namespace dt_plume
