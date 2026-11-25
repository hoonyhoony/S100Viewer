// CDisplayRotate.cpp: 구현 파일
#include "pch.h"
#include "S100Viewer.h"
#include "afxdialogex.h"
#include "CDisplayRotate.h"
#include "resource.h"
#include <cmath>
#include <cwchar>
#include <cwctype>

IMPLEMENT_DYNAMIC(CDisplayRotate, CDialogEx)

CDisplayRotate::CDisplayRotate(CWnd* pParent /*=nullptr*/)
	: CDialogEx(IDD_DIALOG_DISPLAY_ROTATE, pParent)
{
}

CDisplayRotate::~CDisplayRotate()
{
}

void CDisplayRotate::DoDataExchange(CDataExchange* pDX)
{
	CDialogEx::DoDataExchange(pDX);
	DDX_Control(pDX, IDC_EDIT_DISPLAY_ROTATE, m_editRotate);
}

BEGIN_MESSAGE_MAP(CDisplayRotate, CDialogEx)
END_MESSAGE_MAP()

bool CDisplayRotate::ParseAndNormalize(const CString& text, double& outDegrees, CString& outErrorMsg)
{
	CString trimmed = text;
	trimmed.Trim();

	if (trimmed.IsEmpty()) {
		outErrorMsg = L"회전 각도를 입력해 주십시오.";
		return false;
	}

	if (trimmed.GetLength() > 64) {
		outErrorMsg = L"입력 길이가 너무 깁니다 (최대 64자).";
		return false;
	}

	// 음수 기호 거절 (-0, -0.0 포함)
	if (trimmed.Find(L'-') != -1) {
		outErrorMsg = L"회전 각도는 0 이상의 비음수 값이어야 합니다.";
		return false;
	}

	// 선택적 선행 '+' 처리
	int startIdx = 0;
	if (trimmed[0] == L'+') {
		startIdx = 1;
		if (trimmed.GetLength() == 1) {
			outErrorMsg = L"올바른 숫자를 입력해 주십시오.";
			return false;
		}
	}

	int dotCount = 0;
	int digitCount = 0;
	for (int i = startIdx; i < trimmed.GetLength(); ++i) {
		wchar_t ch = trimmed[i];
		if (ch == L'.') {
			dotCount++;
			if (dotCount > 1) {
				outErrorMsg = L"소수점이 2개 이상 포함되어 있습니다.";
				return false;
			}
		}
		else if (std::iswdigit(ch)) {
			digitCount++;
		}
		else {
			outErrorMsg = L"숫자와 소수점(.)만 입력할 수 있습니다.";
			return false;
		}
	}

	if (digitCount == 0) {
		outErrorMsg = L"숫자가 포함되어 있지 않습니다.";
		return false;
	}

	wchar_t* endPtr = nullptr;
	errno = 0;
	double val = wcstod(trimmed.GetString(), &endPtr);
	if (endPtr != trimmed.GetString() + trimmed.GetLength() || errno == ERANGE || !std::isfinite(val) || val < 0.0) {
		outErrorMsg = L"유효한 십진수 범위를 초과했거나 올바르지 않은 값입니다.";
		return false;
	}

	// 유한 double 확인 -> fmod(value, 360.0) -> 소수점 한 자리 반올림 -> 360.0이면 0.0
	double modVal = std::fmod(val, 360.0);
	if (modVal < 0.0) modVal += 360.0;

	// 0.05 더하여 반올림 (또는 std::round(modVal * 10.0) / 10.0)
	double rounded = std::round(modVal * 10.0) / 10.0;
	if (rounded >= 360.0 || std::abs(rounded - 360.0) < 1e-6) {
		rounded = 0.0;
	}

	outDegrees = rounded;
	return true;
}

BOOL CDisplayRotate::OnInitDialog()
{
	CDialogEx::OnInitDialog();

	// 소수점 1자리로 표시
	CString str;
	str.Format(L"%.1f", m_rotationDegrees);
	m_editRotate.SetWindowText(str);

	// 편집 가능 상태 및 전체 선택
	m_editRotate.SetFocus();
	m_editRotate.SetSel(0, -1);

	return FALSE; // 직접 포커스를 설정했으므로 FALSE 반환
}

void CDisplayRotate::OnOK()
{
	CString text;
	m_editRotate.GetWindowText(text);

	double normDeg = 0.0;
	CString errMsg;
	if (!ParseAndNormalize(text, normDeg, errMsg)) {
		AfxMessageBox(errMsg, MB_OK | MB_ICONWARNING);
		m_editRotate.SetFocus();
		m_editRotate.SetSel(0, -1);
		return;
	}

	m_rotationDegrees = normDeg;
	CDialogEx::OnOK();
}
