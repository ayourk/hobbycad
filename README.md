# HobbyCAD

<!-- File: README.md -->

<p align="center">
  <img src="resources/icons/hobbycad.svg" alt="HobbyCAD Logo" width="128" height="128">
  <br><br>
  <img src="https://img.shields.io/badge/License-GPL_3.0--only-blue.svg" alt="License: GPL 3.0">
  <img src="https://img.shields.io/github/last-commit/ayourk/hobbycad" alt="Last Commit">
  <img src="https://img.shields.io/badge/Phase-2_(Parametric_Features)-green.svg" alt="Phase 2">
  <img src="https://img.shields.io/badge/Platform-Linux-orange.svg" alt="Platform: Linux">
  <img src="https://img.shields.io/badge/PPA-ayourk%2Fhobbycad-purple.svg" alt="PPA">
  <br>
  <a href="https://github.com/ayourk/hobbycad/actions/workflows/linux-build.yml"><img src="https://img.shields.io/github/actions/workflow/status/ayourk/hobbycad/linux-build.yml?label=Linux%20Build" alt="Linux Build"></a>
  <a href="https://github.com/ayourk/hobbycad/actions/workflows/windows-build-msys2.yml"><img src="https://img.shields.io/github/actions/workflow/status/ayourk/hobbycad/windows-build-msys2.yml?label=Windows%20Build" alt="Windows Build"></a>
  <a href="https://github.com/ayourk/hobbycad/actions/workflows/macos-build.yml"><img src="https://img.shields.io/github/actions/workflow/status/ayourk/hobbycad/macos-build.yml?label=macOS%20Build" alt="macOS Build"></a>
  <a href="https://github.com/ayourk/hobbycad-vcpkg/actions/workflows/build-ports.yml"><img src="https://img.shields.io/github/actions/workflow/status/ayourk/hobbycad-vcpkg/build-ports.yml?label=vcpkg%20ports" alt="vcpkg ports"></a>
</p>

**A Linux-native, open-source, parametric 3D CAD application, for hobbyists, by hobbyists.**

<p align="center">
  <img src="resources/screenshot.png" alt="HobbyCAD Phase 0: 3D viewport with test geometry" width="720">
</p>

HobbyCAD is a parametric 3D solid modeler designed for mechanical engineering, product design, and hobbyist fabrication. It delivers professional-quality tools without proprietary software, cloud lock-in, or subscription fees.

HobbyCAD is accompanied by **HobbyMesh**, a companion mesh editing and 3D printing preparation tool inspired by Autodesk Meshmixer, built from the same codebase.

> **AI Attribution:** This project's documentation, architecture decisions, and initial code generation are produced with the assistance of Claude AI (Anthropic), with human oversight, editorial direction, and final decision-making by the project author.

## Key Principles

- **Offline-first:** No cloud dependency, no account, no telemetry. Your data stays on your machine.
- **Version control is our cloud:** All collaboration and sharing flows through git and GitHub/GitLab, not a proprietary backend.
- **Linux-first, cross-platform ready:** Developed and optimized for Linux. Windows CI builds with MSYS2/GCC (dynamic) and MSVC/vcpkg (static). macOS CI builds with vcpkg/Clang (static). Release binaries are fully self-contained.
- **Depth over breadth:** Core mechanical CAD done exceptionally well, rather than a sprawling, half-finished feature set.
- **Open standards:** BREP native format (open, documented), STEP/STL/OBJ interchange. No vendor lock-in.

## Features

### HobbyCAD Core

- **Parametric 3D solid modeling** using B-Rep geometry (OpenCASCADE)
- **2D parametric sketch editor** with constraint solver (HobbyCAD's fork of the SolveSpace solver, libslvshc)
  - Entity types: line, arc, circle, rectangle, parallelogram, polygon, slot,
    ellipse, spline (Bezier, Catmull-Rom, rational, and conic by rho), point, text
  - 23 geometric constraints: distance, radius, diameter, angle, horizontal,
    vertical, parallel, perpendicular, coincident, tangent, equal, midpoint,
    symmetric, concentric, collinear, point-on-line, point-on-circle, fixed point,
    fixed angle, curvature, point-on-spline, curvature dimension, tangent angle
  - Operations: offset, fillet, chamfer, trim, extend, split
  - Transforms of a selection as one unit: move, rotate, scale, mirror, copy,
    with the constraints inside the set repaired rather than broken
  - Scale on the scroll wheel, evenly or stretched: Ctrl for width only, Alt
    for height only, Shift for finer steps. A stretched circle becomes an
    ellipse, and a constraint a stretch would make meaningless is refused by
    name
  - Projection: reference geometry from another sketch, driven by its source
  - **Patterns**, driven rather than stamped: copies follow their source, add no
    degrees of freedom and stay re-editable
    - Mirror into any of the eight surrounding cells, across straight lines
      or radially around a center; rectangular, circular, along an arc, or
      along a construction path
    - Spacing on the wheel, per-instance suppression, Explode into ordinary
      geometry, and deformation that bends instances along the guide
  - Background image support with scale calibration and auto-rotation
  - DXF and SVG import/export
  - Profile detection for 3D operations
- **Feature-based modeling**: extrude (symmetric), revolve, sweep, loft, Boolean operations (fuse, cut, intersect), 3D fillet, chamfer, shell, offset
- **Geometry library** with computational algorithms:
  - Convex hull, polygon simplification, bounding shapes
  - 2D Boolean operations, polygon offset, triangulation
  - Path operations for CNC/manufacturing applications
- Feature history tree with parametric modification
- Multi-body part design with construction bodies
- Assembly design with mates and constraints (planned)
- Python scripting and plugin system with macro recording (planned)
- Built-in git integration for project history and collaboration (planned)
- Directory-first project format (`.hcad` manifest + plain-text files), fully inspectable, hand-editable, and diff-friendly
- Tiered startup: Full Mode (3D viewport, when OpenCASCADE can start one), Reduced Mode (GUI without 3D viewport), Command-Line Mode (headless/batch)

### HobbyMesh Companion Tool (Planned)

- Mesh editing, repair, and analysis
- 3D printing preparation: Make Solid, hollowing, supports, orientation optimization, wall thickness analysis
- Mesh sculpting and remeshing
- Mesh Boolean operations
- Mesh-to-B-Rep conversion (phased implementation)
- Operates standalone or as a HobbyCAD plugin

## Technology Stack

| Layer | Library | License |
|---|---|---|
| Modeling Kernel | OpenCASCADE (OCCT) | LGPL 2.1 |
| Core Types | Custom (types.h) | GPL 3.0 |
| GUI Framework | Qt 6.4.2+ | LGPL 3.0 |
| 3D Viewport | OCCT AIS + OpenGL 3.3+ | LGPL 2.1 |
| Constraint Solver | SolveSpace Solver | GPL 3.0 |
| Native File Format | BREP (OCCT built-in) | LGPL 2.1 |
| STEP/STL I/O | OCCT (built-in) | LGPL 2.1 |
| OBJ I/O | OCCT / Assimp | LGPL 2.1 / BSD |
| Python Scripting | CPython + pybind11 | PSF / BSD |
| Version Control | libgit2 | GPL 2.0 + LE |

**Build requirements:** CMake 3.20+, GCC 12+ or Clang 15+, C++17 (C++20 preferred), Python 3.10+

**Minimum Qt version:** 6.4.2 (auto-detected; library builds without Qt)

**Primary development platform:** Ubuntu 24.04 LTS

**HobbyCAD PPA:** Some dependencies are not in the Ubuntu repositories and are provided via a Launchpad PPA:

```
sudo add-apt-repository ppa:ayourk/hobbycad
sudo apt-get update
```

Current PPA packages (as of 2026-02-08): slvshc (libslvshc, from 2026-10-23), libopenmesh, lib3mf, meshfix, all built for Jammy (22.04) and Noble (24.04). See [`docs/dev_environment_setup.txt` §7–8](docs/dev_environment_setup.txt#L718) for details.

**HobbyCAD vcpkg Registry:** The same four libraries are available for Windows (and macOS) via a custom vcpkg registry. The repository ships `vcpkg.json` and `vcpkg-configuration.json` in the project root; vcpkg resolves the custom registry automatically during the build. See [`docs/dev_environment_setup.txt` §15.2](docs/dev_environment_setup.txt#L1755) for details.

Registry: https://github.com/ayourk/hobbycad-vcpkg

**HobbyCAD Homebrew Tap:** The same four libraries are available for macOS via a Homebrew tap. See [`docs/dev_environment_setup.txt` §22.6](docs/dev_environment_setup.txt#L2511) for details.

```
brew tap ayourk/hobbycad
```

Tap: https://github.com/ayourk/homebrew-hobbycad

## Development Setup

Full setup instructions are in [`docs/dev_environment_setup.txt`](docs/dev_environment_setup.txt).

### Ubuntu 24.04 LTS (Primary Development Platform)

| | Section | Description |
|---|---|---|
| **Quick Start** | [One-line install](docs/dev_environment_setup.txt#L447) (§4.10) | Single `apt install` for all Phase 0 dependencies |
| **Dependencies** | [Package installation](docs/dev_environment_setup.txt#L288) (§4) | Per-component install with explanations |

### Ubuntu 22.04 LTS (Minimum Target)

| | Section | Description |
|---|---|---|
| **Quick Start** | [One-line install](docs/dev_environment_setup.txt#L551) (§5.6) | Single `apt install` for all Phase 0 dependencies |
| **Dependencies** | [Package installation](docs/dev_environment_setup.txt#L471) (§5) | Package differences from 24.04 |

**CI:** The [Linux Build](.github/workflows/linux-build.yml) workflow builds on Ubuntu 24.04 with GCC and apt packages, matching the primary development platform.

### macOS

| | Section | Description |
|---|---|---|
| **Quick Start** | Run [`tools/macos/setup-env.sh`](tools/macos/setup-env.sh) | Installs Xcode CLT, Homebrew, all dependencies, and configures paths |
| **Build** | `cmake --preset macos-debug` | Also [`./tools/macos/build-dev.sh`](tools/macos/build-dev.sh) |
| | [Overview](docs/dev_environment_setup.txt#L2253) (§20) | Platform status and OpenGL limitations |
| | [Prerequisites](docs/dev_environment_setup.txt#L2304) (§21) | Xcode and Homebrew requirements |
| | [Homebrew dependencies](docs/dev_environment_setup.txt#L2407) (§22) | Installing dependencies via Homebrew |
| | [Homebrew tap](docs/dev_environment_setup.txt#L2511) (§22.6) | libslvshc, openmesh, lib3mf, meshfix (Phase 1+) |
| | [Architecture notes](docs/dev_environment_setup.txt#L2573) (§23) | Intel vs. Apple Silicon considerations |
| | [Building](docs/dev_environment_setup.txt#L2658) (§25) | Build instructions for macOS |
| | [Troubleshooting](docs/dev_environment_setup.txt#L2749) (§26) | macOS-specific issues |

**CI:** The [macOS Build](.github/workflows/macos-build.yml) workflow builds with vcpkg/Clang using static triplets (`arm64-osx-static`, `x64-osx-static`), producing self-contained binaries with only macOS system frameworks as dynamic dependencies. The [macOS Universal](.github/workflows/macos-universal.yml) workflow cross-compiles both architectures and merges them via `lipo` into a single universal binary. Local developer setup uses Homebrew (see `setup-env.sh`).

### Windows

| | Section | Description |
|---|---|---|
| **Quick Start** | Run [`tools\windows\setup-env.ps1`](tools/windows/setup-env.ps1) | Installs MSYS2, toolchain, vcpkg, and all dependencies |
| **Build** | `cmake --preset msys2-debug` | Or `msvc-debug` for MSVC; also [`tools\windows\build-dev.bat`](tools/windows/build-dev.bat) |
| | [Overview](docs/dev_environment_setup.txt#L1490) (§13) | Platform status and known limitations |
| | [Prerequisites](docs/dev_environment_setup.txt#L1580) (§14) | MSYS2/MinGW-w64 or MSVC requirements |
| | [vcpkg setup](docs/dev_environment_setup.txt#L1727) (§15) | Package manager and custom registry configuration |
| | [vcpkg dependencies](docs/dev_environment_setup.txt#L1836) (§16) | Installing Phase 0 dependencies |
| | [Custom registry ports](docs/dev_environment_setup.txt#L1978) (§17.3) | libslvshc, openmesh, lib3mf, meshfix (Phase 1+) |
| | [Building](docs/dev_environment_setup.txt#L2038) (§18) | Build instructions for Windows |
| | [Troubleshooting](docs/dev_environment_setup.txt#L2178) (§19) | Windows-specific issues |

**CI:** The [Windows MSYS2 Build](.github/workflows/windows-build-msys2.yml) workflow builds with MSYS2 UCRT64 / GCC, matching the local developer setup. The [Windows MSVC Build](.github/workflows/windows-build-msvc.yml) workflow builds with Visual Studio / vcpkg using static triplets (`x64-windows-static-md`, `arm64-windows-static-md`), producing self-contained executables with no DLL dependencies. Installer workflows ([Inno Setup](.github/workflows/windows-inno.yml), [WiX MSI](.github/workflows/windows-msi.yml)) package the static builds.

### General

| Section | Description |
|---|---|
| [Prerequisites](docs/dev_environment_setup.txt#L180) (§3) | Required tools and minimum versions |
| [PPA packages](docs/dev_environment_setup.txt#L718) (§7) | Dependencies requiring source build or PPA (libslvshc, etc.) |
| [Launchpad PPA](docs/dev_environment_setup.txt#L829) (§8) | PPA setup, packaging workflow, versioning |
| [Version differences](docs/dev_environment_setup.txt#L573) (§6) | OCCT, Qt, and Python differences between 22.04 and 24.04 |
| [Verify installation](docs/dev_environment_setup.txt#L1053) (§9) | Dependency and OpenGL verification steps |
| [Building Phase 0](docs/dev_environment_setup.txt#L1224) (§11) | Clone, dev build, .deb, and AppImage instructions |
| [Troubleshooting](docs/dev_environment_setup.txt#L1404) (§12) | Common build issues and fixes |

## Development Phases

| Phase | Goal | Key Deliverable |
|---|---|---|
| **Phase 0** | Foundation | Buildable app with OCCT viewer, BREP I/O, tiered startup |
| **Phase 1** | Basic Modeling | 2D sketch → extrude → solid, project files browser, STEP export |
| **Phase 2** | Parametric Features | Fillet, chamfer, pattern, shell, multi-body, construction bodies |
| **Phase 3** | Python & Version Control | Embedded Python, plugin system, macro recorder, git integration |
| **Phase 4** | Assemblies | Multi-part assemblies, mates, interference detection, BOM |
| **Phase 5** | HobbyMesh | Mesh editing, repair, sculpting, 3D print prep |
| **Phase 6** | Advanced Features | Mesh-to-STEP, OpenSCAD import, IGES/DXF/3MF, 2D drawings |

## System Requirements

**Minimum (Full Mode):**
- Linux (Ubuntu 22.04+ recommended), Windows, or macOS
- A GPU with a working OpenGL driver (OpenGL 3.3+ recommended) and 1 GB+ VRAM; Full Mode is chosen when OpenCASCADE can actually start its viewport, not by version number. Without one, a software renderer can run the viewport when allowed in Preferences (on by default on macOS)
- 8 GB RAM, 2 GB disk space

**Reduced Mode** is used when no 3D viewport can start, or when asked for with `HOBBYCAD_REDUCED_MODE=1`: the GUI launches with all non-3D visual features functional (sketch editing, file conversion, scripting). The 3D viewport is replaced with an informational panel.

**Command-Line Mode** requires no display server or GPU at all, suitable for headless servers, CI/CD, and batch processing.

## Licensing

HobbyCAD and HobbyMesh are licensed under the **GNU General Public License v3.0 only** (not "or later").

- **Plugins** that link against HobbyCAD libraries must be GPL 3.0
- **Python scripts** that call the scripting API are user content, not derivative works; you may license them however you choose
- **Forks** must use a different name (the HobbyCAD and HobbyMesh names are project trademarks)
- A **commercial license** may be offered in the future for entities redistributing HobbyCAD or derivatives commercially
- **AGPL 3.0** is under consideration and may be adopted at any time; the copyright assignment policy preserves this option

See [`docs/project_definition.txt` §12](docs/project_definition.txt#L1414) for the full licensing framework.

## Contributing

Contributions are welcome. All code merged into the main repository requires copyright assignment to the project author, enabling unified licensing decisions. Contributors are acknowledged in the `AUTHORS` file.

A contribution agreement (CLA) mechanism will be defined before external contributions are accepted. See [`docs/project_definition.txt` §12.5–12.7](docs/project_definition.txt#L1551) for details.

## Project Documentation

All project documentation is in plain text format:

| Document | Description |
|---|---|
| [`docs/project_definition.txt`](docs/project_definition.txt) | Project scope, design principles, file format spec, development phases, licensing framework |
| [`docs/cad_library_recommendations.txt`](docs/cad_library_recommendations.txt) | Library analysis, alternatives considered, licensing, HobbyMesh stack |
| [`docs/cad_use_case_document.txt`](docs/cad_use_case_document.txt) | Use cases, target audience, competitive analysis, HobbyMesh specification |
| [`docs/dev_environment_setup.txt`](docs/dev_environment_setup.txt) | Build environment setup for Ubuntu, Windows, and macOS |
| [`docs/security_risks.txt`](docs/security_risks.txt) | Threat model, mitigations for file parsing, scripting, network, supply chain |
| [`docs/coding_standards.txt`](docs/coding_standards.txt) | File conventions and C++ style |
| [`docs/theming.txt`](docs/theming.txt) | GUI theming guide |
| [`AUTHORS`](AUTHORS) (Project root) | Project author and contributor listing |

## Competitive Landscape

HobbyCAD aims to fill a specific gap in the open-source CAD ecosystem:

- **vs. Fusion 360 / Onshape:** Excellent commercial tools, but require cloud connectivity, subscriptions, and send telemetry. HobbyCAD is fully offline: your files are local, version control runs through git, and there's no account to create.
- **vs. FreeCAD:** FreeCAD is the most established open-source parametric CAD. HobbyCAD takes a different approach: a single unified workflow rather than separate workbenches, built from a clean codebase with opinionated UX decisions. FreeCAD's maturity and community are significant advantages; HobbyCAD trades that ecosystem for architectural cohesion.
- **vs. OpenSCAD:** OpenSCAD's code-first approach is powerful for programmatic modeling. HobbyCAD provides a visual parametric GUI with an optional Python scripting layer for automation.
- **vs. SolidWorks / Inventor:** Industry-standard tools with deep feature sets. HobbyCAD targets hobbyists and makers who need solid modeling without commercial license costs or platform restrictions.

HobbyMesh aims to fill the gap left by Autodesk Meshmixer (discontinued, never fully supported on Linux) for mesh editing and 3D print preparation.

## Contact

Aaron Yourk (ayourk@gmail.com)

