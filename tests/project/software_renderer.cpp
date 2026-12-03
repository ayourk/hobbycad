// =====================================================================
//  tests/project/software_renderer.cpp — naming a software GL renderer
//  SPDX-License-Identifier: GPL-3.0-only
// =====================================================================
//  Whether the 3D viewport may run on a software renderer is a preference
//  (Allow software OpenGL rendering); recognizing one is this function.
//  A GPU named like a software renderer would be sent to Reduced Mode,
//  and a software renderer it missed would bring up a slow viewport the
//  person never chose.
// =====================================================================
#include <hobbycad/opengl_info.h>

#include <cstdio>

using hobbycad::isSoftwareRendererName;

static int failures = 0;
static void check(bool ok, const char* what)
{
    std::printf("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (!ok) ++failures;
}

int main()
{
    std::printf("software renderer names\n");

    check(isSoftwareRendererName("llvmpipe (LLVM 19.1.1, 256 bits)"), "Mesa llvmpipe");
    check(isSoftwareRendererName("softpipe") && isSoftwareRendererName("Mesa swrast"),
          "Mesa softpipe and swrast");
    check(isSoftwareRendererName("Software Rasterizer"), "Mesa's classic software rasterizer");
    check(isSoftwareRendererName("Apple Software Renderer"), "Apple's software renderer");
    check(isSoftwareRendererName("GDI Generic"), "Windows' GDI Generic");
    check(isSoftwareRendererName("LLVMPIPE (LLVM 15.0.7, 128 bits)"), "regardless of case");

    check(!isSoftwareRendererName("Mesa Intel(R) UHD Graphics 630 (CFL GT2)")
              && !isSoftwareRendererName("NVIDIA GeForce RTX 3080 Ti/PCIe/SSE2")
              && !isSoftwareRendererName("AMD Radeon Pro 560X OpenGL Engine")
              && !isSoftwareRendererName("Apple M2 Pro")
              && !isSoftwareRendererName("virgl (Intel(R) UHD Graphics 630)"),
          "GPU renderers, virtual GPUs included, are not software");
    check(!isSoftwareRendererName(""), "an empty name is not a software renderer");

    std::printf("\n%s (%d failure(s))\n", failures ? "FAILURES" : "ALL PASS", failures);
    return failures ? 1 : 0;
}
