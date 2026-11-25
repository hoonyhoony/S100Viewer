#pragma once
#include "afxdialogex.h"

// CDisplayRotate 대화 상자
class CDisplayRotate : public CDialogEx
{
	DECLARE_DYNAMIC(CDisplayRotate)

public:
	explicit CDisplayRotate(CWnd* pParent = nullptr);
	virtual ~CDisplayRotate();

	void SetInitialRotation(double degrees) noexcept { m_rotationDegrees = degrees; }
	double GetRotationDegrees() const noexcept { return m_rotationDegrees; }

	// 입력 문자열 검증 및 0.0 ~ 359.9도 정규화 헬퍼 (테스트 가능)
	static bool ParseAndNormalize(const CString& text, double& outDegrees, CString& outErrorMsg);

#ifdef AFX_DESIGN_TIME
	enum { IDD = IDD_DIALOG_DISPLAY_ROTATE };
#endif

protected:
	virtual void DoDataExchange(CDataExchange* pDX) override;
	virtual BOOL OnInitDialog() override;
	virtual void OnOK() override;

	double m_rotationDegrees{ 0.0 };
	CEdit m_editRotate;

	DECLARE_MESSAGE_MAP()
};
