Mesa software OpenGL for Windows (x64)
======================================

HobbyCAD can run its 3D viewport on Mesa's llvmpipe software renderer on a
Windows machine without a usable OpenGL driver (a virtual machine, a remote
desktop session, the Microsoft Basic Display Adapter). It is opt-in: the
"Allow software OpenGL rendering" preference, off by default on Windows.

The binaries are pal1000/mesa-dist-win's MSVC build, pinned with its SHA-256
in versions.json ("binaries" / "mesa-dist-win"). scripts/ci/stage-mesa.ps1
downloads and verifies it and stages, beside hobbycad.exe:

    bin\mesa\opengl32.dll        Mesa's OpenGL entry points
    bin\mesa\opengl32sw.dll      the same file, under the name Qt's software
                                 OpenGL mode loads
    bin\mesa\libgallium_wgl.dll  llvmpipe (LLVM and the CRT linked in)
    bin\mesa\licenses\...        this directory's license files

Nothing loads them unless the preference allows it: hobbycad.exe delay-loads
opengl32.dll and, when allowed, loads these by full path before Qt starts.

The license files here are Mesa's docs/license.rst and licenses/ directory
at the pinned tag (mesa-26.2.4), and the build project's own MIT license.
Update them whenever the pinned version changes.

  https://gitlab.freedesktop.org/mesa/mesa/-/tree/mesa-26.2.4/licenses
  https://gitlab.freedesktop.org/mesa/mesa/-/raw/mesa-26.2.4/docs/license.rst
  https://github.com/pal1000/mesa-dist-win/blob/master/LICENSE
