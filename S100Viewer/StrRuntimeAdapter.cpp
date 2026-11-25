#include "pch.h"
#include "StrRuntimeAdapter.h"
#include <algorithm>
#include <sstream>

bool StrRuntimeAdapter::Initialize(const std::filesystem::path& dllPath,
	const std::filesystem::path& encDataDir,
	const std::filesystem::path& progDataDir,
	HWND parentHwnd,
	int x, int y, int width, int height,
	std::wstring& outErrorMessage)
{
	Shutdown();

	if (!std::filesystem::exists(dllPath)) {
		std::wostringstream oss;
		oss << L"STRLib.dll 파일을 찾을 수 없습니다: " << dllPath.wstring();
		outErrorMessage = oss.str();
		return false;
	}

	if (!std::filesystem::exists(encDataDir)) {
		std::wostringstream oss;
		oss << L"S-57 ENC 데이터 디렉터리를 찾을 수 없습니다: " << encDataDir.wstring();
		outErrorMessage = oss.str();
		return false;
	}

	if (!std::filesystem::exists(progDataDir)) {
		std::wostringstream oss;
		oss << L"S-57 ProgramData 디렉터리를 찾을 수 없습니다: " << progDataDir.wstring();
		outErrorMessage = oss.str();
		return false;
	}

	// 이전 DLL 검색 디렉터리 백업
	wchar_t prevDllDir[MAX_PATH] = { 0 };
	::GetDllDirectoryW(MAX_PATH, prevDllDir);

	std::filesystem::path libDir = dllPath.parent_path();
	::SetDllDirectoryW(libDir.c_str());

	m_hModule = ::LoadLibraryExW(dllPath.c_str(), nullptr, LOAD_WITH_ALTERED_SEARCH_PATH);
	DWORD loadErr = ::GetLastError();

	// 원래 DLL 검색 디렉터리로 복원
	::SetDllDirectoryW(prevDllDir[0] ? prevDllDir : nullptr);

	if (!m_hModule) {
		std::wostringstream oss;
		oss << L"STRLib.dll 로드에 실패했습니다 (오류 코드: " << loadErr << L"). 종속 DLL을 확인하십시오.";
		outErrorMessage = oss.str();
		return false;
	}

	// 심볼 바인딩
#define BIND_STR_PROC(member, procName, type) \
	m_##member = reinterpret_cast<type>(::GetProcAddress(m_hModule, procName)); \
	if (!m_##member) { \
		std::wostringstream oss; \
		oss << L"STRLib.dll에서 필수 함수 '" << procName << L"' 심볼을 찾을 수 없습니다."; \
		outErrorMessage = oss.str(); \
		Shutdown(); \
		return false; \
	}

	BIND_STR_PROC(fnCreateClass, "CreateClass", FnCreateClass)
	BIND_STR_PROC(fnDeleteClass, "DeleteClass", FnDeleteClass)
	BIND_STR_PROC(fnGetENCLicenseState, "GetENCLicenseState", FnGetENCLicenseState)
	BIND_STR_PROC(fnGetENCLastHaspStatus, "GetENCLastHaspStatus", FnGetENCLastHaspStatus)
	BIND_STR_PROC(fnSetEncChartDir, "SetEncChartDir", FnSetEncChartDir)
	BIND_STR_PROC(fnSetProgramDataDir, "SetProgramDataDir", FnSetProgramDataDir)
	BIND_STR_PROC(fnInitializeENC, "InitializeENC", FnInitializeENC)
	BIND_STR_PROC(fnCreateENCNativeView, "CreateENCNativeView", FnCreateENCNativeView)
	BIND_STR_PROC(fnSetENCNativeViewBounds, "SetENCNativeViewBounds", FnSetENCNativeViewBounds)
	BIND_STR_PROC(fnInvalidateENCNativeView, "InvalidateENCNativeView", FnInvalidateENCNativeView)
	BIND_STR_PROC(fnDestroyENCNativeView, "DestroyENCNativeView", FnDestroyENCNativeView)
	BIND_STR_PROC(fnMoveMapWorld, "MoveMapWorld", FnMoveMapWorld)
	BIND_STR_PROC(fnGetMapCenter, "GetMapCenter", FnGetMapCenter)
	BIND_STR_PROC(fnSetScale, "SetScale", FnSetScale)
	BIND_STR_PROC(fnGetScale, "GetScale", FnGetScale)
	BIND_STR_PROC(fnSetRotate, "SetRotate", FnSetRotate)
	BIND_STR_PROC(fnGetRotate, "GetRotate", FnGetRotate)
	BIND_STR_PROC(fnSetDisplayMode, "SetDisplayMode", FnSetDisplayMode)
	BIND_STR_PROC(fnGetDisplayMode, "GetDisplayMode", FnGetDisplayMode)
	BIND_STR_PROC(fnSetDisplayColor, "SetDisplayColor", FnSetDisplayColor)
	BIND_STR_PROC(fnGetDisplayColor, "GetDisplayColor", FnGetDisplayColor)
	BIND_STR_PROC(fnGetDevicePoint, "GetDevicePoint", FnGetDevicePoint)
	BIND_STR_PROC(fnGetWorldPoint, "GetWorldPoint", FnGetWorldPoint)
#undef BIND_STR_PROC

	// ENC 객체 생성
	m_encObj = m_fnCreateClass();
	if (!m_encObj) {
		outErrorMessage = L"STR ENC 객체 생성(CreateClass)에 실패했습니다.";
		Shutdown();
		return false;
	}

	// 라이선스 확인
	int licState = m_fnGetENCLicenseState(m_encObj);
	int haspStatus = m_fnGetENCLastHaspStatus(m_encObj);
	if (licState != 0) {
		std::wostringstream oss;
		oss << L"STR 라이선스가 유효하지 않습니다 (상태: " << licState << L", HASP 상태: " << haspStatus << L").";
		outErrorMessage = oss.str();
		Shutdown();
		return false;
	}

	// 경로 설정
	std::wstring chartDirStr = encDataDir.wstring();
	std::wstring progDirStr = progDataDir.wstring();
	if (!m_fnSetEncChartDir(m_encObj, chartDirStr.c_str())) {
		outErrorMessage = L"S-57 해도 디렉터리 설정(SetEncChartDir)에 실패했습니다.";
		Shutdown();
		return false;
	}
	if (!m_fnSetProgramDataDir(m_encObj, progDirStr.c_str())) {
		outErrorMessage = L"S-57 프로그램 데이터 디렉터리 설정(SetProgramDataDir)에 실패했습니다.";
		Shutdown();
		return false;
	}

	// 초기화
	int initW = (width > 0) ? width : 1024;
	int initH = (height > 0) ? height : 768;
	if (!m_fnInitializeENC(m_encObj, initW, initH)) {
		outErrorMessage = L"STR ENC 초기화(InitializeENC)에 실패했습니다.";
		Shutdown();
		return false;
	}

	// Native Child View 생성
	if (parentHwnd) {
		HWND childHwnd = nullptr;
		if (!m_fnCreateENCNativeView(m_encObj, parentHwnd, x, y, initW, initH, &childHwnd) || !childHwnd) {
			outErrorMessage = L"STR Native View 창 생성(CreateENCNativeView)에 실패했습니다.";
			Shutdown();
			return false;
		}
		m_viewHwnd = childHwnd;
	}

	return true;
}

void StrRuntimeAdapter::Shutdown()
{
	if (m_encObj) {
		if (m_viewHwnd && m_fnDestroyENCNativeView) {
			m_fnDestroyENCNativeView(m_encObj);
			m_viewHwnd = nullptr;
		}
		if (m_fnDeleteClass) {
			m_fnDeleteClass(m_encObj);
		}
		m_encObj = nullptr;
	}

	if (m_hModule) {
		::FreeLibrary(m_hModule);
		m_hModule = nullptr;
	}

	m_fnCreateClass = nullptr;
	m_fnDeleteClass = nullptr;
	m_fnGetENCLicenseState = nullptr;
	m_fnGetENCLastHaspStatus = nullptr;
	m_fnSetEncChartDir = nullptr;
	m_fnSetProgramDataDir = nullptr;
	m_fnInitializeENC = nullptr;
	m_fnCreateENCNativeView = nullptr;
	m_fnSetENCNativeViewBounds = nullptr;
	m_fnInvalidateENCNativeView = nullptr;
	m_fnDestroyENCNativeView = nullptr;
	m_fnMoveMapWorld = nullptr;
	m_fnGetMapCenter = nullptr;
	m_fnSetScale = nullptr;
	m_fnGetScale = nullptr;
	m_fnSetRotate = nullptr;
	m_fnGetRotate = nullptr;
	m_fnSetDisplayMode = nullptr;
	m_fnGetDisplayMode = nullptr;
	m_fnSetDisplayColor = nullptr;
	m_fnGetDisplayColor = nullptr;
	m_fnGetDevicePoint = nullptr;
	m_fnGetWorldPoint = nullptr;
}

bool StrRuntimeAdapter::SetBounds(int x, int y, int width, int height)
{
	if (!IsInitialized()) return false;
	bool ok = m_fnSetENCNativeViewBounds(m_encObj, x, y, width, height);
	if (m_viewHwnd && ::IsWindow(m_viewHwnd)) {
		::SetWindowPos(m_viewHwnd, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
	}
	return ok;
}

void StrRuntimeAdapter::Show(bool bShow)
{
	if (m_viewHwnd && ::IsWindow(m_viewHwnd)) {
		::ShowWindow(m_viewHwnd, bShow ? SW_SHOW : SW_HIDE);
	}
}

void StrRuntimeAdapter::Invalidate(bool fullRefresh)
{
	if (IsInitialized()) {
		m_fnInvalidateENCNativeView(m_encObj, fullRefresh);
	}
}

bool StrRuntimeAdapter::SetCenter(double longitude, double latitude)
{
	if (!IsInitialized()) return false;
	StrWorldPoint pt{ longitude, latitude };
	m_fnMoveMapWorld(m_encObj, pt);
	return true;
}

bool StrRuntimeAdapter::GetCenter(double& outLongitude, double& outLatitude)
{
	if (!IsInitialized()) return false;
	StrWorldPoint pt = m_fnGetMapCenter(m_encObj);
	outLongitude = pt.x;
	outLatitude = pt.y;
	return true;
}

bool StrRuntimeAdapter::SetScale(int scale)
{
	if (!IsInitialized()) return false;
	int clampedScale = std::clamp(scale, 1000, 10000000);
	return m_fnSetScale(m_encObj, clampedScale);
}

int StrRuntimeAdapter::GetScale()
{
	if (!IsInitialized()) return 0;
	return m_fnGetScale(m_encObj);
}

bool StrRuntimeAdapter::SetRotate(double rotateDegrees)
{
	if (!IsInitialized()) return false;
	return m_fnSetRotate(m_encObj, rotateDegrees);
}

double StrRuntimeAdapter::GetRotate()
{
	if (!IsInitialized()) return 0.0;
	return m_fnGetRotate(m_encObj);
}

int StrRuntimeAdapter::GetLicenseState()
{
	if (!IsInitialized()) return -1;
	return m_fnGetENCLicenseState(m_encObj);
}

int StrRuntimeAdapter::GetLastHaspStatus()
{
	if (!IsInitialized()) return -1;
	return m_fnGetENCLastHaspStatus(m_encObj);
}

bool StrRuntimeAdapter::SetDisplayMode(int mode)
{
	if (!IsInitialized() || !m_fnSetDisplayMode) return false;
	return m_fnSetDisplayMode(m_encObj, mode);
}

int StrRuntimeAdapter::GetDisplayMode()
{
	if (!IsInitialized() || !m_fnGetDisplayMode) return -1;
	return m_fnGetDisplayMode(m_encObj);
}

bool StrRuntimeAdapter::SetDisplayColor(int color)
{
	if (!IsInitialized() || !m_fnSetDisplayColor) return false;
	return m_fnSetDisplayColor(m_encObj, color);
}

int StrRuntimeAdapter::GetDisplayColor()
{
	if (!IsInitialized() || !m_fnGetDisplayColor) return -1;
	return m_fnGetDisplayColor(m_encObj);
}

bool StrRuntimeAdapter::GetDevicePoint(double longitude, double latitude, int& outX, int& outY)
{
	if (!IsInitialized() || !m_fnGetDevicePoint) return false;
	StrWorldPoint wp{ longitude, latitude };
	StrDevicePoint dp = m_fnGetDevicePoint(m_encObj, wp);
	outX = dp.x;
	outY = dp.y;
	return true;
}

bool StrRuntimeAdapter::GetWorldPoint(int x, int y, double& outLongitude, double& outLatitude)
{
	if (!IsInitialized() || !m_fnGetWorldPoint) return false;
	StrDevicePoint dp{ x, y };
	StrWorldPoint wp = m_fnGetWorldPoint(m_encObj, dp);
	outLongitude = wp.x;
	outLatitude = wp.y;
	return true;
}
