#pragma once

namespace plume {
struct RenderSwapChain;
}

namespace dt_plume {

// Vulkan only: whether a new swap chain got a surface it can show pictures on. Plume hands out the object either way,
// and resize() on one without asks the driver about surface 0, which faults. (A D3D12 one that could not be created says
// that it is empty, and resize() answers false.)
bool HasSurface(const plume::RenderSwapChain& vulkan_chain);

// The two switches below are only in a build with -DRECOMP_TEST_HOOKS=ON: on Vulkan they put a function of their own in
// front of the driver's, which has no place in a release.
//
// DT_TEST_NO_SURFACE=<n>:<word>, for a check: from the first swap chain on whose reason in the log has the word in it
// ("first frame", "V-Sync changed", "another screen", "resize failed", "set-up window"), the next n are refused: on
// Vulkan the surface, on D3D12 the swap chain itself (TestRefuseChain: whether this one is; the caller then asks for a
// format that DXGI does not take).
//
// DT_TEST_NO_RESIZE=<n>, for a check: the first n resizes fail that are made while a TestResizeFails is there.
#ifdef RECOMP_TEST_HOOKS
void TestRefuseSurfaces(const char* reason, bool d3d12);
bool TestRefuseChain();

class TestResizeFails {
public:
    TestResizeFails(const plume::RenderSwapChain& chain, bool d3d12);
    ~TestResizeFails();
    TestResizeFails(const TestResizeFails&) = delete;
    TestResizeFails& operator=(const TestResizeFails&) = delete;

private:
    [[maybe_unused]] void* held_ = nullptr;   // Windows
};
#else
inline void TestRefuseSurfaces(const char*, bool) {}
inline bool TestRefuseChain() { return false; }

struct TestResizeFails {
    TestResizeFails(const plume::RenderSwapChain&, bool) {}
};
#endif

}  // namespace dt_plume
