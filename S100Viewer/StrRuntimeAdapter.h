#pragma once
#include <windows.h>
#include <string>
#include <filesystem>

// STR 좌표 구조체 (글로벌 네임스페이스 오염 방지)
struct StrWorldPoint {
	double x; // Longitude (경도)
	double y; // Latitude (위도)
};

struct StrDevicePoint {
	int x;
	int y;
};

// STRLib 동적 로딩 런타임 어댑터
class StrRuntimeAdapter {
public:
	StrRuntimeAdapter() = default;
	~StrRuntimeAdapter() { Shutdown(); }

	// 복사 및 대입 금지
	StrRuntimeAdapter(const StrRuntimeAdapter&) = delete;
	StrRuntimeAdapter& operator=(const StrRuntimeAdapter&) = delete;

	// 초기화: 설정된 DLL 경로 및 데이터 디렉터리로 STRLib 로드 및 ENC 인스턴스 생성
	bool Initialize(const std::filesystem::path& dllPath,
		const std::filesystem::path& encDataDir,
		const std::filesystem::path& progDataDir,
		HWND parentHwnd,
		int x, int y, int width, int height,
		std::wstring& outErrorMessage);

	// 정리 및 자원 해제
	void Shutdown();

	bool IsInitialized() const noexcept { return m_encObj != nullptr && m_viewHwnd != nullptr; }
	HWND GetViewHwnd() const noexcept { return m_viewHwnd; }

	// 뷰포트 크기 및 위치 설정
	bool SetBounds(int x, int y, int width, int height);
	void Show(bool bShow);
	void Invalidate(bool fullRefresh = true);

	// 카메라: 중심 (경도, 위도)
	bool SetCenter(double longitude, double latitude);
	bool GetCenter(double& outLongitude, double& outLatitude);

	// 카메라: 축척 (1,000 ~ 10,000,000 정수 축척)
	bool SetScale(int scale);
	int GetScale();

	// 카메라: 회전 (0.0 ~ 359.9도)
	bool SetRotate(double rotateDegrees);
	double GetRotate();

	// 표시 모드 및 컬러 테이블
	bool SetDisplayMode(int mode);
	int GetDisplayMode();
	bool SetDisplayColor(int color);
	int GetDisplayColor();

	// 좌표 변환 (정합 검증 및 픽셀 변환)
	bool GetDevicePoint(double longitude, double latitude, int& outX, int& outY);
	bool GetWorldPoint(int x, int y, double& outLongitude, double& outLatitude);

	// 라이선스 상태
	int GetLicenseState();
	int GetLastHaspStatus();

private:
	HMODULE m_hModule = nullptr;
	void* m_encObj = nullptr;
	HWND m_viewHwnd = nullptr;

	// 함수 포인터 정의
	using FnCreateClass = void* (__cdecl*)();
	using FnDeleteClass = void(__cdecl*)(void*);
	using FnGetENCLicenseState = int(__cdecl*)(void*);
	using FnGetENCLastHaspStatus = int(__cdecl*)(void*);
	using FnSetEncChartDir = bool(__cdecl*)(void*, const wchar_t*);
	using FnSetProgramDataDir = bool(__cdecl*)(void*, const wchar_t*);
	using FnInitializeENC = bool(__cdecl*)(void*, int, int);
	using FnCreateENCNativeView = bool(__cdecl*)(void*, HWND, int, int, int, int, HWND*);
	using FnSetENCNativeViewBounds = bool(__cdecl*)(void*, int, int, int, int);
	using FnInvalidateENCNativeView = void(__cdecl*)(void*, bool);
	using FnDestroyENCNativeView = void(__cdecl*)(void*);

	using FnMoveMapWorld = void(__cdecl*)(void*, StrWorldPoint);
	using FnGetMapCenter = StrWorldPoint(__cdecl*)(void*);
	using FnSetScale = bool(__cdecl*)(void*, int);
	using FnGetScale = int(__cdecl*)(void*);
	using FnSetRotate = bool(__cdecl*)(void*, double);
	using FnGetRotate = double(__cdecl*)(void*);

	using FnSetDisplayMode = bool(__cdecl*)(void*, int);
	using FnGetDisplayMode = int(__cdecl*)(void*);
	using FnSetDisplayColor = bool(__cdecl*)(void*, int);
	using FnGetDisplayColor = int(__cdecl*)(void*);

	using FnGetDevicePoint = StrDevicePoint(__cdecl*)(void*, StrWorldPoint);
	using FnGetWorldPoint = StrWorldPoint(__cdecl*)(void*, StrDevicePoint);

	FnCreateClass m_fnCreateClass = nullptr;
	FnDeleteClass m_fnDeleteClass = nullptr;
	FnGetENCLicenseState m_fnGetENCLicenseState = nullptr;
	FnGetENCLastHaspStatus m_fnGetENCLastHaspStatus = nullptr;
	FnSetEncChartDir m_fnSetEncChartDir = nullptr;
	FnSetProgramDataDir m_fnSetProgramDataDir = nullptr;
	FnInitializeENC m_fnInitializeENC = nullptr;
	FnCreateENCNativeView m_fnCreateENCNativeView = nullptr;
	FnSetENCNativeViewBounds m_fnSetENCNativeViewBounds = nullptr;
	FnInvalidateENCNativeView m_fnInvalidateENCNativeView = nullptr;
	FnDestroyENCNativeView m_fnDestroyENCNativeView = nullptr;

	FnMoveMapWorld m_fnMoveMapWorld = nullptr;
	FnGetMapCenter m_fnGetMapCenter = nullptr;
	FnSetScale m_fnSetScale = nullptr;
	FnGetScale m_fnGetScale = nullptr;
	FnSetRotate m_fnSetRotate = nullptr;
	FnGetRotate m_fnGetRotate = nullptr;

	FnSetDisplayMode m_fnSetDisplayMode = nullptr;
	FnGetDisplayMode m_fnGetDisplayMode = nullptr;
	FnSetDisplayColor m_fnSetDisplayColor = nullptr;
	FnGetDisplayColor m_fnGetDisplayColor = nullptr;

	FnGetDevicePoint m_fnGetDevicePoint = nullptr;
	FnGetWorldPoint m_fnGetWorldPoint = nullptr;
};
