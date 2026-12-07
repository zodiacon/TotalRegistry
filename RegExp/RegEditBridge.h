#pragma once

//
// a hidden stand-in for RegEdit's main window, for tools that drive RegEdit (Sysinternals RegJump, Registry Key Jumper):
// they find the window by its class (RegEdit_RegEdit), then type a path into its tree view (SysTreeView32), whose root is
// "Computer" with the HKEY_* keys under it, or into its address bar (an Edit control). Whatever the tool selects is shown
// in the main window. Created only when TotalReg replaces RegEdit, so it doesn't take over from a real RegEdit otherwise.
//
class CRegEditBridge : public CWindowImpl<CRegEditBridge> {
public:
	DECLARE_WND_CLASS_EX(L"RegEdit_RegEdit", 0, COLOR_WINDOW)

	// navigate is called with a standard path once the tool stops typing
	explicit CRegEditBridge(std::function<void(CString const&)> navigate, HWND hMain);

	bool Create();

	BEGIN_MSG_MAP(CRegEditBridge)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_WINDOWPOSCHANGING, OnWindowPosChanging)
		MESSAGE_HANDLER(WM_ACTIVATE, OnActivate)
		MESSAGE_HANDLER(WM_TIMER, OnTimer)
		NOTIFY_CODE_HANDLER(TVN_ITEMEXPANDING, OnItemExpanding)
		NOTIFY_CODE_HANDLER(TVN_SELCHANGED, OnSelChanged)
	END_MSG_MAP()

private:
	LRESULT OnCreate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnWindowPosChanging(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnActivate(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnTimer(UINT, WPARAM, LPARAM, BOOL&);
	LRESULT OnItemExpanding(int, LPNMHDR, BOOL&);
	LRESULT OnSelChanged(int, LPNMHDR, BOOL&);

	static LRESULT CALLBACK AddressBarProc(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);

	CString GetPath(HTREEITEM hItem) const;
	void Navigate(CString const& path);

	std::function<void(CString const&)> m_Navigate;
	HWND m_hMain;
	CTreeViewCtrl m_Tree;
	CEdit m_AddressBar;
	HTREEITEM m_hComputer{ nullptr };

	static constexpr UINT_PTR NavigateTimer = 1;
};
