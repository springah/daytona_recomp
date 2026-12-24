// Plume's swap chains, seen as what they are. A file of its own, because plume's Vulkan and D3D12 headers bring the whole
// of both with them.

#include "dt_plume_surface.h"

#include <cstdlib>
#include <cstring>

#include "plume_vulkan.h"
#if defined(_WIN32) && defined(RECOMP_TEST_HOOKS)
#include "plume_d3d12.h"
#endif

namespace dt_plume {

bool HasSurface(const plume::RenderSwapChain& vulkan_chain) {
    // The constructor gives up half-way and says so on stderr only: without a surface, or with one that this device
    // cannot show anything on (then it never got to choosing a format).
    const auto& chain = static_cast<const plume::VulkanSwapChain&>(vulkan_chain);
    return chain.surface != VK_NULL_HANDLE && chain.pickedSurfaceFormat.format != VK_FORMAT_UNDEFINED;
}

#ifdef RECOMP_TEST_HOOKS
namespace {
// Stands in front of one of Vulkan's functions, which volk keeps in pointers, and refuses as often as it is told to.
template <typename F>
struct Refusing;
template <typename... Args>
struct Refusing<VkResult(VKAPI_PTR*)(Args...)> {
    static inline VkResult(VKAPI_PTR* real)(Args...) = nullptr;
    static inline VkResult answer = VK_SUCCESS;
    static inline int left = 0;
    static VKAPI_ATTR VkResult VKAPI_CALL Make(Args... args) {
        if (left <= 0) return real(args...);
        --left;
        return answer;
    }
};

template <typename F>
void Refuse(F& function, VkResult with, int times) {
    using R = Refusing<F>;
    if (function != &R::Make) R::real = function;
    R::answer = with;
    R::left = times;
    function = &R::Make;
}

int g_chains_to_refuse = 0;   // D3D12
}  // namespace

void TestRefuseSurfaces(const char* reason, bool d3d12) {
    static const char* const test = std::getenv("DT_TEST_NO_SURFACE");
    if (test == nullptr) return;
    static bool done = false;
    const char* const when = std::strchr(test, ':');
    if (done || when == nullptr || std::strstr(reason, when + 1) == nullptr) return;
    done = true;
    const int times = std::atoi(test);
    if (d3d12) {
        g_chains_to_refuse = times;
        return;
    }
#if defined(_WIN32)
    Refuse(vkCreateWin32SurfaceKHR, VK_ERROR_NATIVE_WINDOW_IN_USE_KHR, times);
#elif defined(__linux__)
    Refuse(vkCreateXlibSurfaceKHR, VK_ERROR_NATIVE_WINDOW_IN_USE_KHR, times);
#elif defined(__APPLE__)
    Refuse(vkCreateMetalSurfaceEXT, VK_ERROR_NATIVE_WINDOW_IN_USE_KHR, times);
#endif
}

bool TestRefuseChain() {
    if (g_chains_to_refuse <= 0) return false;
    --g_chains_to_refuse;
    return true;
}

TestResizeFails::TestResizeFails([[maybe_unused]] const plume::RenderSwapChain& chain, bool d3d12) {
    static int left = std::getenv("DT_TEST_NO_RESIZE") ? std::atoi(std::getenv("DT_TEST_NO_RESIZE")) : 0;
    if (left <= 0) return;
    --left;
    if (!d3d12) {
        Refuse(vkCreateSwapchainKHR, VK_ERROR_OUT_OF_DATE_KHR, 1);
        return;
    }
#if defined(_WIN32)
    // DXGI itself refuses while anybody still holds one of the pictures.
    ID3D12Resource* const picture = static_cast<const plume::D3D12SwapChain&>(chain).textures.front().d3d;
    if (picture == nullptr) return;
    picture->AddRef();
    held_ = picture;
#endif
}

TestResizeFails::~TestResizeFails() {
#if defined(_WIN32)
    if (held_ != nullptr) static_cast<ID3D12Resource*>(held_)->Release();
#endif
}
#endif   // RECOMP_TEST_HOOKS

}  // namespace dt_plume
