=====================================================================
  cmake/README.txt — Custom CMake Modules
=====================================================================

  Custom Find modules and utility scripts for the CMake build
  system.  Used when a dependency does not ship its own CMake
  config files.

  MODULES
  -------

  FindSlvs.cmake
    HobbyCAD's fork of the SolveSpace constraint solver, the only one it
    accepts (Aaron, 2026-10-14): libslvshc from 3.3hc (pkg-config slvshc,
    header slvshc/slvs.h), or before that the fork's libslvs, whose slvs.h
    says SLVS_IS_HOBBYCAD_BUILD. Stock libslvs is refused with the reason,
    because its Slvs_System layout differs and every solve would be
    misread; so is a fork header without the fault handoff, free
    parameters or drag weights. It examines the slvs.h the compiler will
    use, and caches the library file and header directory for the test
    suites (tests/hc-flags.sh: HC_SLVS_LIBS, HC_SLVS_CFLAGS). Used by
    src/libhobbycad and devtest alike.

    Usage:
      list(APPEND CMAKE_MODULE_PATH "<repo>/cmake")
      find_package(Slvs REQUIRED)       # Slvs::Slvs, Slvs_VERSION,
                                        # Slvs_HAS_<FEATURE>, Slvs_FEATURES

  GenerateIcons.cmake
    Build-time icon generation from the canonical SVG source.
    Generates Linux hicolor PNGs (16-512px) and the 32x32 Debian menu
    XPM, the Windows .ico, and the macOS .icns (via Apple's iconutil).
    The images are rendered by tools/render-icons.cpp, built with the
    Qt the application already needs; no rsvg-convert, icotool or
    ImageMagick is involved.

    Usage:
      include(cmake/GenerateIcons.cmake)
      generate_icons(
          SVG    ${CMAKE_SOURCE_DIR}/resources/icons/hobbycad.svg
          OUTPUT ${CMAKE_BINARY_DIR}/icons
          NAME   hobbycad
      )

  HobbyCADVersion.cmake
    Every spelling of the version: the base from project(), a nightly
    build's stamp (HOBBYCAD_NIGHTLY, YYYY.MM.DD[.N], from -D or the
    environment), and from those the forms Debian, RPM, Windows, the
    MSI, the macOS bundle, file names and git tags each need. Included
    by the top-level CMakeLists.txt; also run in script mode by the
    workflows, so nothing else parses the VERSION line.

    Usage:
      include(cmake/HobbyCADVersion.cmake)     # sets HOBBYCAD_VERSION_<KEY>
      cmake -DFIELD=full -P cmake/HobbyCADVersion.cmake
      cmake -DOUT=out.txt -P cmake/HobbyCADVersion.cmake   # key=value lines
