# 🌊 S100Viewer

> **Hydrographic Multi-Layer Chart & Navigation System**  
> An IHO S-100 standard-based maritime geospatial viewer, 3D globe-to-planar hybrid chart application, and route safety verification platform

[![Platform](https://img.shields.io/badge/Platform-Windows%20x64-blue.svg)](#build-and-runtime-environment)
[![Framework](https://img.shields.io/badge/Framework-MFC%20%7C%20C%2B%2B17%2F20-blueviolet.svg)](#technology-stack-and-external-libraries)
[![Engine](https://img.shields.io/badge/Engine-NEXORA%20Core%20SDK-orange.svg)](#core-architecture-and-nexora-integration)
[![Standards](https://img.shields.io/badge/IHO%20Standards-S--101%20%7C%20S--102%20%7C%20S--104%20%7C%20S--111%20%7C%20S--124-brightgreen.svg)](#supported-iho-s-100-standards)
[![Projections](https://img.shields.io/badge/Projections-Mercator%20%7C%20Polar%20N%2FS%20%7C%203D%20Globe-teal.svg)](#2-globe-overview--polar-stereographic-projections)
[![License](https://img.shields.io/badge/License-Proprietary-red.svg)](#license)

---

## 📌 Table of Contents
1. [Overview](#-overview)
2. [Core Architecture and NEXORA Integration](#-core-architecture-and-nexora-integration)
3. [Supported IHO S-100 Standards](#-supported-iho-s-100-standards)
4. [Key Features](#-key-features)
   - [DualFuel (S-101 & S-57 Hybrid Synchronization)](#1-dualfuel-s-101--s-57-hybrid-synchronization)
   - [Globe Overview & Polar Stereographic Projections](#2-globe-overview--polar-stereographic-projections)
   - [Water Level Adjustment (WLA)](#3-water-level-adjustment-wla)
   - [Route Check & Under Keel Clearance (UKC) Validation](#4-route-check--under-keel-clearance-ukc-validation)
   - [Asynchronous Rendering & GPU Acceleration](#5-asynchronous-rendering--gpu-acceleration)
5. [Technology Stack and External Libraries](#-technology-stack-and-external-libraries)
6. [UI Layout & Controls (Ribbon UI & Shortcuts)](#-ui-layout--controls-ribbon-ui--shortcuts)
7. [Project Directory Structure](#-project-directory-structure)
8. [Build and Runtime Environment](#-build-and-runtime-environment)

---

## 📖 Overview

**S100Viewer** is a hydrographic chart viewer built on the International Hydrographic Organization (IHO) **S-100 Universal Hydrographic Data Model**.

Moving beyond legacy 2D Electronic Navigational Charts (S-57), it overlays and renders multiple maritime geospatial datasets in a single view—including **S-101 ENC**, **S-102 Bathymetric Surface**, **S-104 Water Level Information**, **S-111 Surface Currents**, and **S-124 Navigational Warnings**.

It also supports a **3D Globe Overview** mode and **Polar Stereographic projections (Polar North/South)** to handle navigation from equatorial waters to high-latitude polar regions, along with a **DualFuel mode** for side-by-side comparison with legacy S-57 charts during the S-100 transition period.

![S100Viewer Main Screen](docs/images/main_screen.jpg)

```mermaid
graph TD
    UI[MFC Ribbon & Document/View Desktop] --> CoreController[CS100ViewerView Event Controller]
    
    subgraph NEXORA Core Engine
        CoreController --> GlobeMode[Explicit Globe Overview & Atomic Transition]
        CoreController --> PlanarMode[Planar Chart View: Mercator / Polar N & S]
        
        PlanarMode --> WorkerS101[S101 Async Render Worker]
        PlanarMode --> WorkerS102[S102 Bathymetric Layer]
        PlanarMode --> WorkerS104[S104 Water Level Manager]
        PlanarMode --> WorkerS111[S111 Surface Currents Worker]
        PlanarMode --> WorkerNav[Viewer Navigation Integration]
        
        WorkerS101 --> Snapshot[NxRenderSnapshot / BGRA & Direct GPU]
        WorkerS102 --> Surface[S-102 Grid & Planar Projection Support]
        WorkerS104 --> WLA[Water Level Adjustment Engine]
        WorkerNav --> RouteValidation[S-124 Warning & UKC Safety Check]
    end

    subgraph Legacy ENC Support
        CoreController --> CevaAdapter[CevaS57Adapter]
        CevaAdapter --> CEVA[CEVA.dll / S-52 Offscreen BGRA]
        CEVA --> CevaStore[CEVA.Store & Chart/ S-57 Cells]
    end
```

---

## ⚡ Core Architecture and NEXORA Integration

This application uses the **NEXORA SDK** as its core hydrographic processing and rendering engine.

### 1. Asynchronous Background Rendering Pipeline (`S101ViewerRenderWorker`)
- Offloads heavy geospatial parsing and rendering onto a dedicated worker thread (`std::thread`) to prevent UI thread blocking (jank).
- Uses `NxRenderSnapshot` for thread-safe frame generation and swaps completed frames into the front buffer via Windows messages (`WM_S101_FRAME_READY`, `WM_S101_GPU_PRESENTED`).

### 2. Hybrid GPU Presentation
- Supports both standard GDI/BGRA bitmap canvas rendering and hardware-accelerated output through a Direct GPU child window handle (`m_mapGpuHwnd`) for smooth panning and zooming on high-resolution displays.

### 3. Explicit View Modes & Atomic Camera Transitions (`nxTransitionToPlanarView`)
- Separates state management between the 3D Globe Overview (`NX_VIEW_MODE_EXPLICIT_GLOBE`) and planar chart views (`Mercator` / `Polar North` / `Polar South`).
- Safely cancels pending asynchronous scene/overlay work before switching modes and commits viewer state only after the SDK's atomic transition succeeds.

### 4. Prepared Cache & Progressive Scene Loading (`NEXORA.PreparedCache`)
- Uses a binary prepared cache (`prepared_cache_maximum_mebibytes=2048`, up to 2 GiB) to reduce repeated geometry and attribute parsing overhead.
- Implements progressive scene commits so large chart areas render incrementally without freezing the viewport during pan or zoom operations.

### 5. S-100 Part 15 Security & Digital Signatures
- Supports the **IHO S-100 Part 15** data protection scheme for chart integrity and confidentiality.
- Registers the OEM operations from `NEXORA.Part15OemTest.dll` beside the executable for the public test profile. Protected sources use their Permit, Permit signature and the configured `part15_trust_root`.

---

## 🗺 Supported IHO S-100 Standards

| Standard | Name | Implementation Details |
|:---:|:---|:---|
| **S-101** | Electronic Navigational Chart | • Renders official S-101 Feature & Portrayal Catalogues<br>• Configurable Shallow / Safety / Deep depth contours<br>• 2-Shade / 4-Shade depth palettes and Day / Dusk / Night color tables |
| **S-102** | Bathymetric Surface | • HDF5-based gridded bathymetry rendering (`NxS102PlanarRenderView`)<br>• Supported across Mercator, Polar North, and Polar South projections<br>• Real-time cursor query for gridded depth and uncertainty values |
| **S-104** | Water Level Information | • Parses time-series water level observations and forecasts<br>• Interactive UTC time-step navigation and real-time sync mode<br>• Combines with S-102 surfaces for dynamic depth adjustment |
| **S-111** | Surface Currents | • Dynamic vector arrow overlay visualizing current direction and speed<br>• Time-series simulation and polar projection vector alignment<br>• Point query for exact current speed and direction at the cursor |
| **S-124** | Navigational Warnings | • Parses navigational warning messages and hazard geometries<br>• Highlights affected maritime areas on the chart and links to route checks |

---

## 🌟 Key Features

### 1. DualFuel (S-101 & S-57 Hybrid Synchronization)
Enables mariners to compare legacy S-57 charts and new S-101 charts side by side during the IHO S-100 transition period.
- **`CevaS57Adapter`**: Integrates the **CEVA SDK** (`CEVA.dll`) with asynchronous chart ingestion into `CEVA.Store` and offscreen 32bpp BGRA S-52 rendering (`cevaPrepareScene` → `cevaCommitScene` → `cevaRenderBgra`).
- **Seamless Wipe Comparison**: Renders S-101 on the left half and CEVA S-57 on the right half (or full-screen S-57) without native child `HWND` clipping workarounds.
- **1:1 Camera & Display Sync**: Synchronizes center coordinates (lat/lon), display scale, rotation angle, display category (Base/Standard/All), color scheme (Day/Dusk/Night), and 2/4-Shade depth contours in real time (`SyncCameraToS57`, `SyncCameraToS101`).

### 2. Globe Overview & Polar Stereographic Projections
- **Globe Overview (`GlobeOverviewIntegration.inl`, `GlobeSurfaceRenderer`)**:
  - Renders an offline **NASA Blue Marble Next Generation** (`5400 × 2700` JPEG) globe surface with atmospheric rim glow, fixed-seed starfield, terminator shading, and preserved SHP coastlines—falling back cleanly to the local NEXORA background if the asset is missing or corrupted.
  - Rotate and explore the globe in 3D, and click any point to place a target selection marker.
  - **`Open Chart Here` (`Enter`)**: Automatically selects the planar projection based on target latitude (Polar North/South at ≥75°, Mercator otherwise) and computes the True North-aligned chart rotation from the globe camera basis.
- **Polar Projections & Auto/Manual Switching**:
  - Supports **Mercator**, **Polar North (`EPSG:5041`)**, and **Polar South (`EPSG:5042`)**.
  - Toggle latitude-based automatic projection switching with `Ctrl+Shift+A` or cycle manually with `Ctrl+Shift+P`.
  - S-102 bathymetry, S-104 water level adjustments, and S-111 current vectors remain aligned across polar projections.

### 3. Water Level Adjustment (WLA)
- Integrates **S-102 bathymetric grids** with **S-104 time-series water levels** to move beyond static Chart Datum soundings.
- Applies tidal rise or fall at the active or planned UTC timestamp to compute actual available water depth.

### 4. Route Check & Under Keel Clearance (UKC) Validation
- **Waypoint Route Planning**: Left-click to add waypoints and right-click to run route validation.
- **UKC Analysis**: Evaluates each leg's minimum depth, water level adjustment, required depth, and uncertainty bounds based on vessel draft and safety margins.
- **S-124 Warning Intersection**: Checks planned route legs against active S-124 navigational warning geometries and generates an evidence report.

### 5. Asynchronous Rendering & GPU Acceleration
- **Smooth Zoom Animation**: Cursor-anchored exponential interpolation for mouse wheel zooming (`StartZoomAnimation`).
- **360° Display Rotation**: Free rotation from `0.0°` to `359.9°` via `CDisplayRotate`, supporting Head-Up and Course-Up orientations.
- **Built-in Smoke Tests**: Includes automated inline smoke test routines for S-101, S-102, S-104, S-111, Alaska datasets, GPU presentation, canvas refill, **Globe Overview**, and **Polar projections (Drag, Auto, S102, S104, S111)**.

---

## 🛠 Technology Stack and External Libraries

### Core Runtime & Compiler
- **Language**: C++17 / C++20
- **Framework**: Microsoft Foundation Classes (MFC Ribbon Framework), Win32 API
- **Build System**: Visual Studio 2022 (MSVC Toolset v143), x64 Architecture

### Core Engines & Libraries
- **NEXORA Core SDK**: S-100 engine (`NEXORA.lib` / `NEXORA.dll`) and modular S-102, S-104, S-111, Catalogue, and Part 15 runtime components
- **CEVA SDK**: In-house S-57 / S-63 / S-52 rendering and SENC store engine (`CEVA.lib` / `CEVA.dll`)
- **Windows Imaging Component (WIC)**: Offline `5400 × 2700` Blue Marble JPEG decoding (`windowscodecs.lib`)
- **Asset Attribution**: [NASA Blue Marble Asset Notice](docs/NASA_Blue_Marble_Notice.md)

---

## 🎮 UI Layout & Controls (Ribbon UI & Shortcuts)

### 1. Custom Ribbon Interface (`CViewerRibbonVisualManager`)
Provides a custom-themed MFC Ribbon bar organized into functional panels:
- **Display Information**: Direct Latitude/Longitude input and Scale combobox (`1:1,000` to `1:1,000,000`)
- **Display**: Display Mode, Display Color, DualFuel, Rotate, Route Planner, Setting
- **Globe**: `Globe` (toggle overview), `Open Chart` (open planar chart at selection), `Close Globe`
- **S-102 / S-104 / S-111**: Layer toggles, quick navigation to Alaska/dataset locations, and `Prev`/`Next` time-step controls

### 2. Keyboard Shortcuts & HUD Guide
A collapsible `ViewerShortcutHud` (top-right) and `ViewerNavigationBar` (bottom) display live coordinates, scale, status, and key bindings.

| Category | Key | Action |
|:---|:---:|:---|
| **Help & Activity** | `F1` | Show / hide keyboard shortcut HUD |
| | `F2` | Open recent activity log & details |
| **Layer Controls** | `F5` | Toggle S-102 bathymetric depth layer |
| | `F6` | Open S-104 water level / time dialog |
| | `F7` | Toggle S-111 surface currents layer |
| **Query at Cursor** | `1` | Query S-101 sounding at cursor |
| | `2` | Query S-102 gridded depth at cursor |
| | `3` | Query S-104 water level at cursor |
| | `4` | Query S-111 surface current at cursor |
| **Globe & Projections** | `Ctrl+Shift+G` | Toggle 3D Globe Overview mode |
| | `Enter` | *(Globe mode)* Open planar chart at selected point (`Open Chart Here`) |
| | `Esc` | *(Globe mode)* Close Globe Overview and restore previous view |
| | `Ctrl+Shift+P` | Cycle planar projection manually (Mercator ↔ Polar North ↔ Polar South) |
| | `Ctrl+Shift+A` | Toggle latitude-based Auto Projection switching |
| **Map Navigation** | `Home` | Fit map to chart extent |
| | `R` | Reload chart datasets |
| | `K` | Jump to Korea waters |
| | `A` | Jump to Alaska S-102 dataset area |
| **Route Checking** | `L` | Show route validation evidence |
| | `PgUp` / `PgDn` | Previous / Next page in route evidence |
| | `Esc` | *(Chart mode)* Cancel route mode and clear overlays |
| **Mouse Controls** | `Drag` | Pan map / rotate globe |
| | `Wheel` | Smooth zoom anchored at cursor |
| | `Left / Right Click` | *(Globe mode)* Left-click: select target point<br>*(Route mode)* Left-click: add waypoint / Right-click: run validation |

---

## 📂 Project Directory Structure

```text
S100Viewer/
├── S100Viewer.sln                    # Visual Studio solution file
├── .gitignore                        # Git ignore rules
├── README.md                         # Project documentation (this file)
├── docs/
│   ├── NASA_Blue_Marble_Notice.md    # NASA Blue Marble asset metadata & attribution
│   └── images/
│       └── main_screen.jpg           # Main application screenshot
│
├── S100Viewer/                       # S100Viewer main application source
│   ├── assets/                       # Offline NASA Blue Marble JPEG texture
│   ├── MainFrm.h / .cpp              # Ribbon frame window & CViewerRibbonVisualManager
│   ├── res/ribbon.mfcribbon-ms       # Ribbon UI XML definition
│   ├── S100ViewerDoc.h / .cpp        # MFC Document class
│   ├── S100ViewerView.h / .cpp       # Main view, event loop, projection policy & rendering
│   ├── GlobeOverviewIntegration.inl  # 3D Globe Overview & OpenChartHere rotation alignment
│   ├── GlobeSurfaceRenderer.*        # Offline Blue Marble, atmosphere, stars & lighting
│   ├── S101ViewerRenderWorker.*      # S-101 asynchronous render worker thread
│   ├── S102ViewerLayer.*             # S-102 bathymetric surface layer & depth queries
│   ├── S104ViewerLayer.*             # S-104 water level data layer
│   ├── S104ViewerDialog.*            # S-104 time/water-level control dialog
│   ├── S111ViewerLayer.*             # S-111 surface current vector layer
│   ├── CevaS57Adapter.*              # CEVA SDK S-57 offscreen BGRA & DualFuel adapter
│   ├── ViewerNavigationIntegration.* # Route safety check, S-124 & UKC analysis
│   ├── ViewerChrome.h                # Navigation bar, shortcut HUD & UI components
│   ├── CMainSetting.*                # Depth contour settings dialog (Shallow/Safety/Deep)
│   ├── CDisplayRotate.*              # Display rotation dialog (0.0°–359.9°)
│   ├── GlobeViewModeSmoke.inl        # Globe overview & transition smoke tests
│   ├── GlobeVisualSmoke.inl          # Offline Blue Marble visual & fallback smoke tests
│   ├── Polar*Smoke.inl               # Polar projection smoke tests (Drag/Auto/S102/S104/S111)
│   └── *Smoke.inl                    # Additional feature & interaction smoke tests
│
└── Chart/                            # Local S-57 ENC chart datasets (gitignored)
```

---

## 💻 Build and Runtime Environment

### Prerequisites
- **OS**: Windows 10 / 11 (64-bit)
- **IDE**: Visual Studio 2022 (v143 toolset and C++ MFC components required)
- **SDK**: Windows 10/11 SDK

### Build Steps
1. Clone the repository:
   ```bash
   git clone https://github.com/hoonyhoony/S100Viewer.git
   cd S100Viewer
   ```
2. Open `S100Viewer.sln` in Visual Studio 2022.
3. Select the **`Release` / `x64`** configuration.
4. Build the solution (`Ctrl + Shift + B`).
5. Ensure the required runtime DLLs from `NEXORA` and `CEVA` (`CEVA.dll`), along with `assets\world.200407.3x5400x2700.jpg`, are present in the output directory (`x64/Release/`)—handled automatically by the project's post-build events.

---

## 🔒 License
This software, including its source code and engine adapters, is proprietary and restricted to authorized users. Unauthorized reproduction, distribution, or commercial use is prohibited.
