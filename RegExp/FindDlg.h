#pragma once

#include "FindOptions.h"
#include "AppSettings.h"
#include "DialogHelper.h"
#include "RegistrySearcher.h"
#include "IMainFrame.h"

class CFindDlg : 
	public CDialogImpl<CFindDlg>,
	public CDialogHelper<CFindDlg> {
public:
	enum { IDD = IDD_FIND };

	CFindDlg(IMainFrame* frame);

	void UpdateUI();
	void Cancel();
	// the next result: one already found (after Find Previous), or the search goes on (or starts)
	void FindNext();
	// the result before the one shown, in this search
	void FindPrevious();
	bool IsFindNextAvailable() const;
	bool IsFindPreviousAvailable() const;

	BEGIN_MSG_MAP(CFindDlg)
		CHAIN_MSG_MAP(CDialogHelper<CFindDlg>)
		MESSAGE_HANDLER(WM_INITDIALOG, OnInitDialog)
		COMMAND_ID_HANDLER(IDC_FIND, OnFind)
		COMMAND_ID_HANDLER(IDCANCEL, OnCloseCmd)
		COMMAND_ID_HANDLER(IDC_CANCEL, OnCancel)
		COMMAND_ID_HANDLER(IDC_NEW, OnNewSearch)
		COMMAND_ID_HANDLER(IDC_FIND_PREVIOUS, OnFindPrevious)
		COMMAND_CODE_HANDLER(EN_CHANGE, OnTextChanged)
		COMMAND_CODE_HANDLER(BN_CLICKED, OnClick)
		REFLECT_NOTIFICATIONS_EX()
	END_MSG_MAP()

	// Handler prototypes (uncomment arguments if needed):
	//	LRESULT MessageHandler(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/)
	//	LRESULT CommandHandler(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/)
	//	LRESULT NotifyHandler(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/)

private:
	bool CheckButton(UINT id, FindOptions options, FindOptions value);
	FindOptions UpdateOptions();
	void ResetUI();
	// the results so far are for the text and options in the dialog
	bool ResultsMatch() const;
	void ShowResult(size_t index);
	void UpdateResultUI();

	LRESULT OnInitDialog(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnCloseCmd(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnFind(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnCancel(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnNewSearch(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnFindPrevious(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnTextChanged(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnClick(WORD /*wNotifyCode*/, WORD wID, HWND /*hWndCtl*/, BOOL& /*bHandled*/);

	IMainFrame* m_pFrame;
	RegistrySearcher m_Searcher;
	CProgressBarCtrl m_Progress;

	struct Result {
		CString Path, Name, Data;
	};
	// the results of the current search, in order; m_Current is the one shown
	// (results are added by the search thread, while the dialog waits)
	std::vector<Result> m_Results;
	size_t m_Current{ 0 };
	mutable std::mutex m_ResultsLock;
	CString m_ResultsText;
	FindOptions m_ResultsOptions{ FindOptions::None };
};
