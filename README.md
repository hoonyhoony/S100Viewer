# 🌊 S100Viewer

> **Next-Generation Hydrographic Multi-Layer Chart & Navigation System**  
> IHO S-100 표준 프레임워크 기반의 차세대 고성능 해양 공간정보 뷰어, 3D 지구본-평면 하이브리드 차트 시스템 및 항해 안전 검증 플랫폼

[![Platform](https://img.shields.io/badge/Platform-Windows%20x64-blue.svg)](#빌드-및-실행-환경)
[![Framework](https://img.shields.io/badge/Framework-MFC%20%7C%20C%2B%2B17%2F20-blueviolet.svg)](#기술-스택-및-외부-라이브러리-생태계)
[![Engine](https://img.shields.io/badge/Engine-NEXORA%20Core%20SDK-orange.svg)](#핵심-아키텍처-및-nexora-엔진-활용)
[![Standards](https://img.shields.io/badge/IHO%20Standards-S--101%20%7C%20S--102%20%7C%20S--104%20%7C%20S--111%20%7C%20S--124-brightgreen.svg)](#지원-해양-데이터-표준-iho-s-100-series)
[![Projections](https://img.shields.io/badge/Projections-Mercator%20%7C%20Polar%20N%2FS%20%7C%203D%20Globe-teal.svg)](#2-globe-overview--극지방-투영계polar-stereographic-완벽-지원)
[![License](https://img.shields.io/badge/License-Proprietary-red.svg)](#라이선스)

---

## 📌 목차
1. [프로젝트 개요](#-프로젝트-개요)
2. [핵심 아키텍처 및 NEXORA 엔진 활용](#-핵심-아키텍처-및-nexora-엔진-활용)
3. [지원 해양 데이터 표준 (IHO S-100 Series)](#-지원-해양-데이터-표준-iho-s-100-series)
4. [주요 기능 및 하이라이트](#-주요-기능-및-하이라이트)
   - [DualFuel (S-101 & S-57 하이브리드 연동)](#1-dualfuel-s-101--s-57-하이브리드-연동)
   - [Globe Overview & 극지방 투영계(Polar Stereographic) 완벽 지원](#2-globe-overview--극지방-투영계polar-stereographic-완벽-지원)
   - [동적 수위 보정 (Water Level Adjustment - WLA)](#3-동적-수위-보정-water-level-adjustment---wla)
   - [항로 검사 및 안전 여유 수심(UKC) 검증](#4-항로-검사-및-안전-여유-수심ukc-검증)
   - [초고속 비동기 렌더링 & GPU 가속](#5-초고속-비동기-렌더링--gpu-가속)
5. [기술 스택 및 외부 라이브러리 생태계](#-기술-스택-및-외부-라이브러리-생태계)
6. [UI 구성 및 조작 체계 (리본 UI & 단축키)](#-ui-구성-및-조작-체계-리본-ui--단축키)
7. [프로젝트 디렉토리 구조](#-프로젝트-디렉토리-구조)
8. [빌드 및 실행 환경](#-빌드-및-실행-환경)

---

## 📖 프로젝트 개요

**S100Viewer**는 국제수로기구(IHO)의 차세대 범용 수로 데이터 모델인 **S-100 표준 체계**를 완벽하게 준수하는 차세대 해도 뷰어 시스템입니다. 

기존의 2차원 평면 전자해도(S-57) 환경을 넘어, **S-101 전자해도(ENC)**, **S-102 고해상도 수심 격자**, **S-104 조위/수위 시계열**, **S-111 표층 조류 벡터**, **S-124 항행경보** 등 다양한 해양 공간정보를 단일 화면에 실시간 복합 레이어로 중첩(Overlay) 및 렌더링합니다.

또한 **3D 지구본 개요 모드(Globe Overview)**와 **극지방 투영계(Polar North/South)**를 지원하여 적도부터 양극(북극·남극) 해역까지 왜곡 없는 전 지구적 항해 시야를 제공하며, 해양 데이터 전환기를 대비해 레거시 S-57 엔진과의 동시 비교가 가능한 **DualFuel 모드**를 지원합니다.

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
        CoreController --> StrAdapter[StrRuntimeAdapter]
        StrAdapter --> STRLib[STRLib.dll / HASP Dongle]
        STRLib --> S57View[S-57 Native Window]
    end
```

---

## ⚡ 핵심 아키텍처 및 NEXORA 엔진 활용

본 프로젝트는 차세대 수로 데이터 연산 및 렌더링 엔진인 **NEXORA SDK**를 핵심 코어로 채택하여 통합 파이프라인을 구축하였습니다.

### 1. 비동기 백그라운드 렌더링 파이프라인 (`S101ViewerRenderWorker`)
- 대용량 지리공간 데이터 파싱 및 렌더링 시 UI 스레드의 버벅임(Jank)을 완전히 차단하기 위해 작업자 스레드(`std::thread`) 기반 렌더링 모델을 도입했습니다.
- `NxRenderSnapshot`을 통해 스냅샷 기반의 스레드 안전성을 확보하며, 백그라운드에서 프레임을 완성한 뒤 윈도우 메시지(`WM_S101_FRAME_READY`, `WM_S101_GPU_PRESENTED`)로 프론트 버퍼와 즉각 스왑합니다.

### 2. 하이브리드 GPU 프레젠테이션 지원
- 일반 GDI/BGRA 비트맵 캔버스 렌더링뿐만 아니라, Direct GPU 가속 윈도우 핸들(`m_mapGpuHwnd`)을 통한 하드웨어 가속 출력을 지원하여 대화면 고해상도 모니터에서도 고주사율의 부드러운 패닝/줌을 구현합니다.

### 3. 명시적 뷰 모드 및 원자적 카메라 전환 (`nxTransitionToPlanarView`)
- 3D 지구본 개요 모드(`NX_VIEW_MODE_EXPLICIT_GLOBE`)와 평면 차트 뷰(`Mercator` / `Polar North` / `Polar South`) 간의 상태를 엄격히 분리하여 관리합니다.
- 뷰 전환 시 진행 중이던 비동기 씬/오버레이 작업을 안전하게 취소하고, SDK의 원자적 전환 API 성공 여부를 확인한 뒤 뷰어 상태를 커밋합니다.

### 4. 고속 캐시 및 점진적 씬 로딩 (`NEXORA.PreparedCache`)
- 복잡한 지오메트리와 속성 데이터를 재해석하는 비용을 절감하기 위해 최대 2GB 규모의 바이너리 프리페어드 캐시(`prepared_cache_maximum_mebibytes=2048`)를 운용합니다.
- 대규모 해도 영역 이동 시 화면이 멈추지 않고 단계적으로 디테일을 올리는 점진적 씬 커밋(Progressive Scene Preparation) 구조를 갖추고 있습니다.

### 5. S-100 Part 15 사이버 보안 및 전자서명 인증
- S-101 보호 해도의 Permit, 공급사 서명, 신뢰 루트 검증과 복호화를 지원합니다. 개발용 Viewer는 실행 파일 옆 `NEXORA.Part15OemTest.dll`을 로드해 IHO 공개 시험 프로필로 발급된 공급사 Permit을 사용합니다. 기존 `credentials`와 `S101_credentials` 항목은 설정 호환을 위해 인식하며 파일은 읽지 않습니다.
- Release의 `part15_trust_root`, Permit 및 Permit 서명 설정은 계속 필요합니다. 시험 DLL의 고정 설치 ID는 IHO 공개 시험용입니다. 고객 배포용 모듈은 [NEXORA 개발 계획](../NEXORA/docs/NEXORA-Part15-Offline-OEM-Plan.ko.md)을 따릅니다.

---

## 🗺 지원 해양 데이터 표준 (IHO S-100 Series)

| 표준 규격 | 명칭 (Specification) | 구현 특징 및 역할 |
|:---:|:---|:---|
| **S-101** | 차세대 전자해도<br>*(Electronic Navigational Chart)* | • S-101 공식 카탈로그 및 심볼 포트레이얼(Portrayal) 렌더링<br>• Shallow / Safety / Deep Contour 사용자 지정 등심선 제어<br>• 2-Shade / 4-Shade 수심 음영 및 주·야간 컬러 테이블 지원 |
| **S-102** | 고해상도 수심 격자<br>*(Bathymetric Surface)* | • HDF5 기반 고정밀 격자 수심 데이터 렌더링 (`NxS102PlanarRenderView`)<br>• Mercator 및 Polar North/South 투영계 모두에서 실시간 중첩 지원<br>• 마우스 커서 위치 실시간 수심 및 불확실성(Uncertainty) 질의 |
| **S-104** | 조위 / 수위 시계열<br>*(Water Level Information)* | • 시계열 수위 관측값 및 예측(Forecast) 데이터 파싱<br>• UTC 시각별 단계별 탐색 UI 및 실시간 동기화 모드<br>• S-102 수심 표면과 결합한 동적 수심 보정(Dynamic Adjustment) |
| **S-111** | 표층 조류 정보<br>*(Surface Currents)* | • 유향(Direction) 및 유속(Speed)을 시각화하는 동적 벡터 화살표 오버레이<br>• 시간대별 조류 변화 시뮬레이션 및 극지방 투영계 벡터 정합 지원<br>• 커서 위치 정밀 조류 벡터 조회 |
| **S-124** | 항행경보<br>*(Navigational Warnings)* | • 항행경보 메시지 및 위험 해역 지오메트리 파싱<br>• 해도 상 위험 구역 강조 오버레이 및 경보 목록 연계 |

---

## 🌟 주요 기능 및 하이라이트

### 1. DualFuel (S-101 & S-57 하이브리드 연동)
전 세계적인 IHO S-100 전환기 동안 항해사가 기존 S-57 해도와 신규 S-101 해도를 완벽하게 대조할 수 있도록 지원합니다.
- **`StrRuntimeAdapter`**: 레거시 S-57 ENC 렌더링 엔진인 `STRLib.dll`을 동적으로 로드하고, HASP 하드웨어 동글 라이선스를 자동 인식합니다.
- **카메라 완벽 동기화**: 마우스 조작, 화면 패닝, 휠 줌, 회전 시 S-101 화면과 S-57 화면의 중심 좌표(위·경도), 축척, 회전각을 밀리초 단위로 양방향 동기화(`SyncCameraToS57`, `SyncCameraToS101`)합니다.

### 2. Globe Overview & 극지방 투영계(Polar Stereographic) 완벽 지원
- **Globe Overview (`GlobeOverviewIntegration.inl`)**:
  - 3D 지구본 상태에서 전 세계 해역을 자유롭게 회전·탐색하고, 원하는 지점을 클릭해 마커를 지정할 수 있습니다.
  - **`Open Chart Here` (`Enter`)**: 선택된 좌표의 위도에 따라 최적의 평면 투영계(위도 75° 이상 시 Polar North/South, 미만 시 Mercator)를 자동 판별하며, 지구본의 현재 시선 회전각을 계산하여 정북(True North) 방향 오차 없이 차트 뷰로 매끄럽게 전환합니다.
- **Polar 투영계 및 자동/수동 전환**:
  - **Mercator**, **Polar North (`EPSG:5041`)**, **Polar South (`EPSG:5042`)** 평면 투영계를 지원합니다.
  - `Ctrl+Shift+A`를 통해 항해 위도에 따라 투영계가 자동으로 전환되는 Auto 모드를 켜고 끌 수 있으며, `Ctrl+Shift+P`로 수동 순환 전환이 가능합니다.
  - S-102 수심, S-104 조위 보정, S-111 조류 오버레이가 극지방 투영계에서도 투영 왜곡 없이 정확하게 정합됩니다.

### 3. 동적 수위 보정 (Water Level Adjustment - WLA)
- 고정된 해도 기준면(Chart Datum) 기반의 수심 표시 한계를 극복하기 위해, **S-102 수심 격자 + S-104 시계열 조위**를 실시간 합성합니다.
- 현재 항해 시각 또는 특정 계획 시각의 조위 상승/하강을 수심에 즉각 반영하여 실제 가용 수심을 정확하게 산출합니다.

### 4. 항로 검사 및 안전 여유 수심(UKC) 검증
- **웨이포인트 기반 항로 작성**: 마우스 좌클릭으로 변침점을 추가하고 우클릭으로 즉시 항로 유효성 검사를 수행합니다.
- **UKC (Under Keel Clearance) 정밀 분석**: 선박의 흘수(Draft)와 안전 여유 수심을 기반으로 각 항로 구간(Leg)의 최소 수심, 수위 보정값, 불확실성 상한을 종합 평가합니다.
- **S-124 항행경보 교차 분석**: 계획된 항로가 항행경보 발령 구역과 교차하는지 공간 연산을 통해 검증하고, 상세 위험 리포트를 제공합니다.

### 5. 초고속 비동기 렌더링 & GPU 가속
- **부드러운 줌 애니메이션**: 앵커 기준 지수 보간을 적용한 부드러운 마우스 휠 줌(`StartZoomAnimation`).
- **360도 전방향 지도 회전**: `CDisplayRotate`를 통해 0.0° ~ 359.9° 자유 회전 및 Head-Up, Course-Up 인터페이스 대응.
- **종합 스모크 테스트(Smoke Tests) 내장**: S101, S102, S104, S111, Alaska 대용량 데이터, GPU 프레젠테이션, 캔버스 리필은 물론 **Globe Overview** 및 **Polar 투영계 5종(Drag, Auto, S102, S104, S111)** 검증용 자동화 스모크 테스트 루틴을 내장하여 안정성을 보증합니다.

---

## 🛠 기술 스택 및 외부 라이브러리 생태계

### 핵심 런타임 및 컴파일러
- **Language**: C++17 / C++20
- **Framework**: Microsoft Foundation Classes (MFC Ribbon Framework), Win32 API
- **Build System**: Visual Studio 2022 (MSVC Toolset v143), x64 Architecture

### 전문 GIS 및 공간정보 생태계 (`STRLibrary`)
해양 및 지리공간 처리를 위해 최고 수준의 산업 표준 C/C++ 오픈소스 라이브러리와 연동되어 있습니다.

```text
STRLibrary
├── Spatial & Projection : PROJ (proj_9.dll), GDAL, GEOS, SpatiaLite, Qhull
├── Scientific Storage   : HDF5 (hdf5.dll, hdf5_hl.dll), NetCDF, Lerc
├── Parsing & Network    : PugiXML, LibXML2, JSON-C, nlohmann/json, LibCURL, OpenSSL
├── Graphic & Image      : LibTIFF, LibPNG, LibJPEG, WebP, zlib, zstd, minizip
└── Hardware Security    : Sentinel HASP SRM (hasp_windows_x64)
```

---

## 🎮 UI 구성 및 조작 체계 (리본 UI & 단축키)

### 1. 커스텀 리본(Ribbon) 인터페이스 (`CViewerRibbonVisualManager`)
해양 차트 가독성에 맞춘 커스텀 비주얼 매니저 기반의 리본 바를 제공합니다:
- **Display Information**: 실시간 위·경도 입력 이동 및 축척 콤보박스 (`1:1,000` ~ `1:1,000,000`)
- **Display**: Display Mode, Display Color, Setting(등심선 설정), DualFuel, Rotate 제어
- **Globe**: `Globe` (지구본 개요 열기/닫기), `Open Chart` (선택 지점 차트 열기), `Close Globe`
- **S-102 / S-104 / S-111**: 각 레이어 토글, Alaska/자료 위치 즉시 이동, 조류 시계열 `Prev`/`Next` 탐색

### 2. 원터치 키보드 단축키 및 HUD 가이드
우측 상단 `ViewerShortcutHud` 및 하단 `ViewerNavigationBar`를 통해 현재 좌표, 축척, 상태 및 주요 단축키를 실시간 안내합니다.

| 분류 | 키 (Key) | 기능 설명 |
|:---|:---:|:---|
| **도움말 & 활동** | `F1` | 키보드 가이드 HUD 보이기 / 숨기기 |
| | `F2` | 최근 활동 로그 및 상세 내역(Activity Log) 창 열기 |
| **레이어 제어** | `F5` | S-102 격자 수심 레이어 토글 (ON / OFF) |
| | `F6` | S-104 조위/수위 시계열 제어 다이얼로그 열기 |
| | `F7` | S-111 표층 조류 레이어 토글 (ON / OFF) |
| **커서 위치 즉시 조회** | `1` | 커서 위치 S-101 전자해도 수심 조회 (Sounding) |
| | `2` | 커서 위치 S-102 정밀 격자 수심 조회 (Grid Depth) |
| | `3` | 커서 위치 S-104 실시간 조위/수위 조회 (Water Level) |
| | `4` | 커서 위치 S-111 표층 조류 유향/유속 조회 (Current) |
| **지구본 & 투영 제어** | `Ctrl+Shift+G` | 3D Globe Overview 모드 열기 / 닫기 |
| | `Enter` | *(Globe 모드)* 선택 지점 또는 중심 좌표로 평면 차트 열기 (`Open Chart Here`) |
| | `Esc` | *(Globe 모드)* 지구본 모드 종료 및 이전 차트 복귀 |
| | `Ctrl+Shift+P` | 평면 투영계 수동 순환 (Mercator ↔ Polar North ↔ Polar South) |
| | `Ctrl+Shift+A` | 위도 기반 자동 투영 전환(Auto Projection) 토글 |
| **지도 제어** | `Home` | 해도 전체 영역 맞춤 (Fit to Screen) |
| | `R` | 해도 데이터 다시 읽기 (Reload) |
| | `K` | 한반도 해역으로 즉시 이동 (Go to Korea) |
| | `A` | 알래스카 S-102 고해상도 수심 데이터 영역으로 이동 |
| **항로 및 검사** | `L` | 항로 안전 검증 상세 근거 확인 (Route Evidence) |
| | `PgUp` / `PgDn` | 항로 검사 결과 페이지 이전 / 다음 이동 |
| | `Esc` | *(차트 모드)* 항로 모드 취소 및 검사 오버레이 초기화 |
| **마우스 조작** | `Drag` | 지도 이동 (Pan) / 지구본 회전 |
| | `Wheel` | 커서 중심 부드러운 줌인 / 줌아웃 (Smooth Zoom) |
| | `좌클릭 / 우클릭` | *(Globe 모드)* 좌클릭: 타겟 지점 선택<br>*(항로 모드)* 좌클릭: 웨이포인트 추가 / 우클릭: 검증 실행 |

---

## 📂 프로젝트 디렉토리 구조

```text
S100Viewer/
├── S100Viewer.sln                    # Visual Studio 통합 솔루션 파일
├── .gitignore                        # Git 제외 파일 설정
├── README.md                         # 프로젝트 안내 문서 (본 문서)
│
├── S100Viewer/                       # S100Viewer 메인 애플리케이션 소스
│   ├── MainFrm.h / .cpp              # 리본 프레임 윈도우, CViewerRibbonVisualManager
│   ├── res/ribbon.mfcribbon-ms       # 리본 UI 리소스 정의 XML
│   ├── S100ViewerDoc.h / .cpp        # MFC Document 클래스
│   ├── S100ViewerView.h / .cpp       # 메인 뷰, 이벤트 루프, 투영 정책 및 렌더링 조율
│   ├── GlobeOverviewIntegration.inl  # 3D Globe Overview 및 OpenChartHere 회전 정합 로직
│   ├── S101ViewerRenderWorker.*      # S-101 비동기 렌더링 작업자 스레드
│   ├── S102ViewerLayer.*             # S-102 수심 표면 레이어 및 수심 질의
│   ├── S104ViewerLayer.*             # S-104 조위 데이터 레이어
│   ├── S104ViewerDialog.*            # S-104 시간/조위 제어 대화상자
│   ├── S111ViewerLayer.*             # S-111 표층 조류 벡터 레이어
│   ├── StrRuntimeAdapter.*           # S-57 STRLib 동적 로딩 및 듀얼퓨얼 어댑터
│   ├── ViewerNavigationIntegration.* # 항로 안전 검사, S-124 및 UKC 종합 분석
│   ├── ViewerChrome.h                # 네비게이션 바, 단축키 HUD, UI 컴포넌트
│   ├── CMainSetting.*                # 등심선(Shallow/Safety/Deep) 수심 설정 다이얼로그
│   ├── CDisplayRotate.*              # 화면 회전(0~359.9도) 설정 다이얼로그
│   ├── GlobeViewModeSmoke.inl        # 지구본 개요 & 전환 검증 스모크 테스트
│   ├── Polar*Smoke.inl               # 극지방 투영(Drag/Auto/S102/S104/S111) 스모크 테스트
│   └── *Smoke.inl                    # 기타 단위 기능 및 인터랙션 스모크 테스트 루틴
│
└── STRLibrary/                       # GIS / 해양 공간정보 서드파티 엔진 및 라이브러리
    ├── Release/library/              # 빌드용 헤더, lib 및 런타임 DLL (GDAL, HDF5, PROJ 등)
    └── ...
```

---

## 💻 빌드 및 실행 환경

### 필수 요구사항
- **OS**: Windows 10 / 11 (64-bit)
- **IDE**: Visual Studio 2022 (v143 도구 집합 및 C++ MFC 구성 요소 설치 필수)
- **SDK**: Windows 10/11 SDK 최신 버전

### 빌드 절차
1. 저장소를 로컬에 복제합니다:
   ```bash
   git clone https://github.com/hoonyhoony/S100Viewer.git
   cd S100Viewer
   ```
2. `S100Viewer.sln` 솔루션 파일을 Visual Studio 2022로 엽니다.
3. 빌드 구성을 **`Release` / `x64`**로 설정합니다.
4. 솔루션을 빌드합니다 (`Ctrl + Shift + B`).
5. `STRLibrary`의 의존성 DLL 파일들이 실행 파일 출력 디렉터리(`x64/Release/`)에 위치하는지 확인 후 실행합니다.

---

## 🔒 라이선스
본 소프트웨어와 포함된 알고리즘 및 엔진 어댑터 코드는 인가된 사용자 전용 독점 소프트웨어(Proprietary)입니다. 무단 복제, 배포 및 상업적 이용을 금합니다.
