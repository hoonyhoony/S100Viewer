#include "pch.h"
#include "S100Viewer.h"
#include "afxdialogex.h"
#include "CMainSetting.h"

#include <cmath>
#include <cwchar>

IMPLEMENT_DYNAMIC(CMainSetting, CDialogEx)

namespace {
// Viewer input limit only; the SDK contract accepts any finite, nonnegative depth.
constexpr double kMaximumDepthMeters = 12000.0;

bool ReadDepth(CWnd* dialog, UINT id, double& value)
{
    CString input;
    dialog->GetDlgItemText(id, input);
    input.Trim();
    if (input.IsEmpty()) return false;
    const wchar_t* first = input.GetString();
    wchar_t* end = nullptr;
    const double parsed = std::wcstod(first, &end);
    if (end == first || *end != L'\0' || !std::isfinite(parsed) ||
        parsed < 0.0 || parsed > kMaximumDepthMeters) return false;
    value = parsed;
    return true;
}

void ShowInvalidDepth(CWnd* dialog, UINT id)
{
    AfxMessageBox(L"Enter a depth from 0 to 12,000 m using a numeric value.", MB_ICONWARNING);
    if (CWnd* edit = dialog->GetDlgItem(id)) {
        edit->SetFocus();
        if (CEdit* input = DYNAMIC_DOWNCAST(CEdit, edit)) input->SetSel(0, -1);
    }
}
}

CMainSetting::CMainSetting(CWnd* pParent)
    : CDialogEx(IDD_DIALOG_MAIN_SETTING, pParent)
{
}

CMainSetting::~CMainSetting() = default;

void CMainSetting::DoDataExchange(CDataExchange* pDX)
{
    CDialogEx::DoDataExchange(pDX);
}

BOOL CMainSetting::OnInitDialog()
{
    CDialogEx::OnInitDialog();
    CheckRadioButton(IDC_RADIO_MAIN_SET_SHADE_1, IDC_RADIO_MAIN_SET_SHADE_2,
        m_settings.four_shades ? IDC_RADIO_MAIN_SET_SHADE_2 : IDC_RADIO_MAIN_SET_SHADE_1);
    auto setDepth = [this](UINT id, double value) {
        CString text;
        text.Format(L"%.17g", value);
        SetDlgItemText(id, text);
    };
    setDepth(IDC_EDIT_MAIN_SET_SAFETY_DEPTH, m_settings.safety_depth_meters);
    setDepth(IDC_EDIT_MAIN_SET_SHALLOW_CONTOUR, m_settings.shallow_contour_meters);
    setDepth(IDC_EDIT_MAIN_SET_SAFETY_CONTOUR, m_settings.safety_contour_meters);
    setDepth(IDC_EDIT_MAIN_SET_DEEP_CONTOUR, m_settings.deep_contour_meters);
    UpdateContourControls();
    return TRUE;
}

void CMainSetting::UpdateContourControls()
{
    const bool fourShades = IsDlgButtonChecked(IDC_RADIO_MAIN_SET_SHADE_2) == BST_CHECKED;
    GetDlgItem(IDC_EDIT_MAIN_SET_SHALLOW_CONTOUR)->EnableWindow(fourShades);
    GetDlgItem(IDC_EDIT_MAIN_SET_DEEP_CONTOUR)->EnableWindow(fourShades);
}

void CMainSetting::OnShadeChanged()
{
    UpdateContourControls();
}

void CMainSetting::OnOK()
{
    NxDepthPortrayalSettings next = m_settings;
    next.four_shades = IsDlgButtonChecked(IDC_RADIO_MAIN_SET_SHADE_2) == BST_CHECKED ? 1u : 0u;
    if (!ReadDepth(this, IDC_EDIT_MAIN_SET_SAFETY_DEPTH, next.safety_depth_meters)) {
        ShowInvalidDepth(this, IDC_EDIT_MAIN_SET_SAFETY_DEPTH); return;
    }
    if (!ReadDepth(this, IDC_EDIT_MAIN_SET_SAFETY_CONTOUR, next.safety_contour_meters)) {
        ShowInvalidDepth(this, IDC_EDIT_MAIN_SET_SAFETY_CONTOUR); return;
    }
    if (next.four_shades) {
        if (!ReadDepth(this, IDC_EDIT_MAIN_SET_SHALLOW_CONTOUR, next.shallow_contour_meters)) {
            ShowInvalidDepth(this, IDC_EDIT_MAIN_SET_SHALLOW_CONTOUR); return;
        }
        if (!ReadDepth(this, IDC_EDIT_MAIN_SET_DEEP_CONTOUR, next.deep_contour_meters)) {
            ShowInvalidDepth(this, IDC_EDIT_MAIN_SET_DEEP_CONTOUR); return;
        }
        if (next.shallow_contour_meters > next.safety_contour_meters ||
            next.safety_contour_meters > next.deep_contour_meters) {
            AfxMessageBox(L"Four shades require Shallow Contour <= Safety Contour <= Deep Contour.", MB_ICONWARNING);
            GetDlgItem(IDC_EDIT_MAIN_SET_SHALLOW_CONTOUR)->SetFocus();
            return;
        }
    }
    m_settings = next;
    CDialogEx::OnOK();
}

BEGIN_MESSAGE_MAP(CMainSetting, CDialogEx)
    ON_BN_CLICKED(IDC_RADIO_MAIN_SET_SHADE_1, &CMainSetting::OnShadeChanged)
    ON_BN_CLICKED(IDC_RADIO_MAIN_SET_SHADE_2, &CMainSetting::OnShadeChanged)
END_MESSAGE_MAP()
