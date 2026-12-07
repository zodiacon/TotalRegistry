#pragma once

#include "DialogHelper.h"
#include "Registry.h"

//
// details of a key: its real location, type (volatile, link), times, counts, class, owner and hive
//
class CKeyPropertiesDlg :
	public CDialogImpl<CKeyPropertiesDlg>,
	public CDynamicDialogLayout<CKeyPropertiesDlg>,
	public CDialogHelper<CKeyPropertiesDlg> {
public:
	enum { IDD = IDD_KEYPROPERTIES };

	CKeyPropertiesDlg(CString const& path, KeyInfo const& info);

	// DoModal returns this when the user asks to go to the same key elsewhere (GetSamePath)
	static const INT_PTR IDC_GOTO_SAME = 100;
	CString const& GetSamePath() const {
		return m_SamePath;
	}

	BEGIN_MSG_MAP(CKeyPropertiesDlg)
		CHAIN_MSG_MAP(CDialogHelper<CKeyPropertiesDlg>)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDCANCEL, OnClose)
		COMMAND_ID_HANDLER(IDC_SHOWHIVE, OnShowHive)
		COMMAND_ID_HANDLER(IDC_COPY, OnCopy)
		NOTIFY_HANDLER(IDC_LIST, NM_DBLCLK, OnListDoubleClick)
		CHAIN_MSG_MAP(CDynamicDialogLayout<CKeyPropertiesDlg>)
	END_MSG_MAP()

private:
	void AddRow(PCWSTR name, CString const& value);

	LRESULT OnInitDialog(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnClose(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnShowHive(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnCopy(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnListDoubleClick(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);

	CString m_Path;
	KeyInfo m_Info;
	CListViewCtrl m_List;
	CString m_SamePath;
	int m_SameRow{ -1 };
};
