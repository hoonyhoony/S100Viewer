#pragma once
#include <array>
#include <algorithm>

enum class ViewerAction {Help,Activity,Depth101,Depth102,Water104,Current111,Toggle111,Toggle102,Move102,Open104,Korea,Reload,Fit,RouteDetails,Previous,Next,Cancel};
struct ViewerShortcut {UINT key;ViewerAction action;const wchar_t* label;const wchar_t* description;bool repeat;const wchar_t* group;};
// 키 처리·안내·전체 참조는 같은 목록과 목적별 순서를 사용한다.
inline const std::array<ViewerShortcut,17>& ViewerShortcuts() {
    static const std::array<ViewerShortcut,17> keys{{
        {VK_F1,ViewerAction::Help,L"F1",L"Show / hide keys",false,L"HELP"},
        {VK_F2,ViewerAction::Activity,L"F2",L"Activity / details",false,L"HELP"},
        {VK_F5,ViewerAction::Toggle102,L"F5",L"S-102 depth layer",false,L"LAYERS"},
        {VK_F6,ViewerAction::Open104,L"F6",L"S-104 water / time",false,L"LAYERS"},
        {VK_F7,ViewerAction::Toggle111,L"F7",L"S-111 currents",false,L"LAYERS"},
        {'1',ViewerAction::Depth101,L"1",L"S-101 sounding",false,L"QUERY AT CURSOR"},
        {'2',ViewerAction::Depth102,L"2",L"S-102 grid depth",false,L"QUERY AT CURSOR"},
        {'3',ViewerAction::Water104,L"3",L"S-104 water level",false,L"QUERY AT CURSOR"},
        {'4',ViewerAction::Current111,L"4",L"S-111 current",false,L"QUERY AT CURSOR"},
        {VK_HOME,ViewerAction::Fit,L"Home",L"Fit map",false,L"MAP"},
        {'R',ViewerAction::Reload,L"R",L"Reload charts",false,L"MAP"},
        {'K',ViewerAction::Korea,L"K",L"Go to Korea",false,L"MAP"},
        {'A',ViewerAction::Move102,L"A",L"Go to Alaska data",false,L"MAP"},
        {'L',ViewerAction::RouteDetails,L"L",L"Route evidence",false,L"ROUTE"},
        {VK_PRIOR,ViewerAction::Previous,L"PgUp",L"Previous page",true,L"ROUTE"},
        {VK_NEXT,ViewerAction::Next,L"PgDn",L"Next page",true,L"ROUTE"},
        {VK_ESCAPE,ViewerAction::Cancel,L"Esc",L"Cancel / clear route",false,L"ROUTE"}
    }};return keys;
}
inline const ViewerShortcut* FindViewerShortcut(UINT key) {for(const auto& x:ViewerShortcuts())if(x.key==key)return &x;return nullptr;}
inline CString ViewerKeyboardReference() {
    CString text=L"KEYBOARD SHORTCUTS\r\n\r\n";
    const wchar_t* group=L"";
    for(const auto& x:ViewerShortcuts()){if(wcscmp(group,x.group)){group=x.group;text+=L"\r\n";text+=group;text+=L"\r\n";}text+=x.label;text+=L"\t";text+=x.description;text+=L"\r\n";}
    text+=L"\r\nMOUSE\r\nDrag\tPan map / rotate globe\r\nWheel\tZoom at cursor\r\nRoute mode: left click adds points; right click starts the check.\r\n";
    return text;
}

struct ViewerFonts {
    CFont body,caption,heading;UINT dpi=0;
    void Ensure(UINT value) {
        if(value==dpi && body.GetSafeHandle())return;dpi=value?value:96;
        body.DeleteObject();caption.DeleteObject();heading.DeleteObject();
        const auto create=[&](CFont& font,int pt,int weight,const wchar_t* face) {
            font.CreateFont(-MulDiv(pt,int(dpi),72),0,0,0,weight,FALSE,FALSE,0,DEFAULT_CHARSET,
                OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH|FF_DONTCARE,face);
        };
        create(body,10,FW_NORMAL,L"Malgun Gothic");
        create(caption,9,FW_NORMAL,L"Segoe UI");create(heading,10,FW_SEMIBOLD,L"Segoe UI");
    }
};

class ViewerNavigationBar : public CWnd {
public:
    CString navigation=L"LAT --   LON --   1 : --",display=L"",status=L"Ready";
    bool Create(CWnd* parent,UINT id) {
        return CreateEx(0,AfxRegisterWndClass(0,LoadCursor(nullptr,IDC_ARROW)),L"Navigation",WS_CHILD|WS_VISIBLE,
            CRect(0,0,1,1),parent,id)!=FALSE;
    }
    void SetFields(const CString& n,const CString& d,const CString& s) {
        if(navigation==n&&display==d&&status==s)return;navigation=n;display=d;status=s;Invalidate(FALSE);
    }
    void Draw(CDC& dc,CRect r) {
        fonts_.Ensure(GetDpiForWindow(GetSafeHwnd()));const int saved=dc.SaveDC();
        dc.FillSolidRect(r,RGB(21,29,40));dc.FillSolidRect(r.left,r.top,r.Width(),1,RGB(49,64,81));
        dc.SetBkMode(TRANSPARENT);dc.SelectObject(&fonts_.caption);dc.SetTextColor(RGB(215,225,237));
        int pad=MulDiv(12,fonts_.dpi,96);CRect line=r;line.DeflateRect(pad,1);
        const int statusWidth=(std::min)(MulDiv(210,fonts_.dpi,96),r.Width()/3);
        CRect right=line;right.left=(std::max)(line.left,right.right-statusWidth);
        CString left=navigation;
        if(r.Width()>MulDiv(930,fonts_.dpi,96)&&!display.IsEmpty())left+=L"    |    "+display;
        line.right=right.left-pad;dc.DrawText(left,line,DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);
        dc.SetTextColor(status.Find(L"Attention")>=0?RGB(255,197,113):RGB(143,188,213));
        dc.DrawText(status,right,DT_RIGHT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS|DT_NOPREFIX);dc.RestoreDC(saved);
    }
protected:
    LRESULT WindowProc(UINT message,WPARAM w,LPARAM l) override {
        if(message==WM_ERASEBKGND)return 1;
        if(message==WM_PAINT){CPaintDC dc(this);CRect r;GetClientRect(&r);Draw(dc,r);return 0;}
        return CWnd::WindowProc(message,w,l);
    }
private:mutable ViewerFonts fonts_;
};

// Separate sibling HWND keeps the guide above an HWND-backed GPU map, without
// disabling GPU presentation or rebaking the map when only guide state changes.
class ViewerShortcutHud : public CWnd {
public:
    bool guide=true,busy=false;
    bool Create(CWnd* parent) {
        return CreateEx(WS_EX_NOACTIVATE,AfxRegisterWndClass(0,LoadCursor(nullptr,IDC_ARROW)),L"Keyboard guide",
            WS_CHILD|WS_VISIBLE|WS_CLIPSIBLINGS,CRect(0,0,1,1),parent,4199)!=FALSE;
    }
    CSize Size(UINT dpi,const CRect& viewport) const {
        fonts_.Ensure(dpi);CDC dc;dc.CreateCompatibleDC(nullptr);auto* old=dc.SelectObject(&fonts_.caption);
        const int pad=MulDiv(12,dpi,96),row=MulDiv(19,dpi,96),gap=MulDiv(10,dpi,96);
        int keyWidth=0,description=0,groups=0;const wchar_t* group=L"";
        for(const auto& key:ViewerShortcuts()) {
            keyWidth=(std::max)(keyWidth,int(dc.GetTextExtent(key.label).cx));
            description=(std::max)(description,int(dc.GetTextExtent(key.description).cx));
            if(wcscmp(group,key.group)){++groups;group=key.group;}
        }
        int wantedWidth=keyWidth+gap+description+2*pad;
        dc.SelectObject(&fonts_.heading);wantedWidth=(std::max)(wantedWidth,int(dc.GetTextExtent(L"KEYBOARD SHORTCUTS").cx)+2*pad);
        dc.SelectObject(old);
        if(!guide)wantedWidth=MulDiv(180,dpi,96);
        const int wantedHeight=guide?2*pad+row*(int(ViewerShortcuts().size())+3)+groups*MulDiv(17,dpi,96):MulDiv(34,dpi,96);
        return {(std::max)(1,(std::min)(wantedWidth,viewport.Width()-2*pad)),
            (std::max)(1,(std::min)(wantedHeight,viewport.Height()-2*pad))};
    }
    void SetState(bool showGuide,bool working) {
        if(guide==showGuide&&busy==working)return;guide=showGuide;busy=working;Invalidate(FALSE);
    }
    void Draw(CDC& dc,CRect r) {
        fonts_.Ensure(GetDpiForWindow(GetSafeHwnd()));const int saved=dc.SaveDC();
        const int pad=MulDiv(12,fonts_.dpi,96),row=MulDiv(19,fonts_.dpi,96),groupRow=MulDiv(17,fonts_.dpi,96);
        dc.FillSolidRect(r,RGB(23,34,48));dc.FillSolidRect(r.left,r.top,3,r.Height(),RGB(72,165,205));
        dc.SetBkMode(TRANSPARENT);dc.SetTextColor(RGB(231,239,248));dc.SelectObject(&fonts_.heading);
        CRect text=r;text.DeflateRect(pad,7);text.bottom=text.top+row;
        dc.DrawText(guide?L"KEYBOARD SHORTCUTS":L"F1 Keys   F2 Activity",text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
        if(guide) {
            dc.SelectObject(&fonts_.caption);text.OffsetRect(0,row+3);
            int keyWidth=0;for(const auto& key:ViewerShortcuts())keyWidth=(std::max)(keyWidth,int(dc.GetTextExtent(key.label).cx));
            keyWidth+=MulDiv(10,fonts_.dpi,96);const wchar_t* group=L"";
            for(const auto& key:ViewerShortcuts()) {
                if(text.bottom>r.bottom-row*2)break;
                if(wcscmp(group,key.group)) {
                    group=key.group;dc.SetTextColor(RGB(155,174,195));
                    dc.DrawText(group,text,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);text.OffsetRect(0,groupRow);
                }
                if(text.bottom>r.bottom-row*2)break;
                CRect label=text;label.right=label.left+keyWidth;dc.SetTextColor(RGB(113,203,232));
                dc.DrawText(key.label,label,DT_SINGLELINE|DT_VCENTER|DT_NOPREFIX);
                label.left=label.right;label.right=r.right-pad;dc.SetTextColor(RGB(205,218,233));
                dc.DrawText(key.description,label,DT_SINGLELINE|DT_VCENTER|DT_END_ELLIPSIS|DT_NOPREFIX);text.OffsetRect(0,row);
            }
            CRect footer(pad,r.bottom-row*2-5,r.right-pad,r.bottom-5);dc.SetTextColor(RGB(143,188,213));
            dc.DrawText(busy?L"Loading...  F2 Details\nDrag pan / Wheel zoom":L"F2 Full reference\nDrag pan / Wheel zoom",footer,DT_LEFT|DT_NOPREFIX);
        }
        dc.RestoreDC(saved);
    }

protected:
    LRESULT WindowProc(UINT message,WPARAM w,LPARAM l) override {
        if(message==WM_NCHITTEST)return HTTRANSPARENT;
        if(message==WM_MOUSEACTIVATE)return MA_NOACTIVATE;
        if(message==WM_ERASEBKGND)return 1;
        if(message==WM_PAINT){CPaintDC dc(this);CRect r;GetClientRect(&r);Draw(dc,r);return 0;}
        return CWnd::WindowProc(message,w,l);
    }
private:mutable ViewerFonts fonts_;
};
