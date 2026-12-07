#pragma once

#include "VirtualListView.h"
#include "Registry.h"
#include "AppSettings.h"
#include "CommandManager.h"
#include "FindDlg.h"
#include "IMainFrame.h"
#include "EnumStrings.h"
#include "DeleteKeyCommand.h"
#include "DeleteValueCommand.h"
#include "WTLHelper.h"
#include "LocationManager.h"
#include "KeysHandlesDlg.h"
#include "SortedFilteredVector.h"
#include "QuickFilterBar.h"
#include "NavigationManager.h"
#include "KeyWatcher.h"
#include "SnapshotDlg.h"
#include "MonitorDlg.h"
#include "RegEditBridge.h"
#include <CustomSplitterWindow.h>

class CFindAllDlg;

enum class NodeType {
	None = 0,
	Key = 1,
	Predefined = 2,
	RegistryRoot = 0x10,
	StandardRoot = 0x20,
	Hive = 0x40,
	Link = 0x80,
	Loaded = 0x100,
	Machine = 0x200,
	AccessDenied = 0x400,
	RemoteRegistry = 0x800,
	Bookmark = 0x1000,
	Bookmarks = 0x2000,
};
DEFINE_ENUM_FLAG_OPERATORS(NodeType);

class CMainFrame :
	public CFrameWindowImpl<CMainFrame>,
	public CAutoUpdateUI<CMainFrame>,
	public CVirtualListView<CMainFrame>,
	public CCustomDraw<CMainFrame>,
	public IMainFrame,
	public CMessageFilter,
	public CIdleHandler {
public:
	DECLARE_FRAME_WND_CLASS(L"RegExpWndClass", IDR_MAINFRAME)

	CMainFrame() : m_FindDlg(this), m_HandlesDlg(this), m_AddressBar(this, 2), m_QuickFilter(this) {}

	const UINT WM_BUILD_TREE = WM_APP + 11;
	const UINT WM_FIND_UPDATE = WM_APP + 12;
	const UINT WM_RUN = WM_APP + 13;
	const UINT WM_KEY_CHANGED = WM_APP + 14;	// wParam: watch cookie
	const UINT TreeId = 123;

	BOOL PreTranslateMessage(MSG* pMsg) override;
	BOOL OnIdle() override;

	DWORD OnPrePaint(int, LPNMCUSTOMDRAW cd);
	DWORD OnItemPrePaint(int, LPNMCUSTOMDRAW cd);
	DWORD OnSubItemPrePaint(int, LPNMCUSTOMDRAW cd);

	void RunOnUiThread(std::function<void()> f);
	// quiet: the key is only a suggestion (RegEdit's last key), so a missing key isn't reported
	void SetStartKey(const CString& key, bool quiet = false);
	// a .reg file to import (with a preview) once the main window is ready
	void SetImportFile(const CString& fileName);
	void SetStatusText(PCWSTR text);

	// IMainFrame
	HWND GetHwnd() const override;
	void OnFindNext(PCWSTR path, PCWSTR name, PCWSTR data) override;
	void OnFindStart();
	void OnFindEnd(bool cancelled);
	bool GoToItem(PCWSTR path, PCWSTR name, PCWSTR data) override;
	BOOL TrackPopupMenu(HMENU hMenu, DWORD flags, int x, int y, HWND hWnd = nullptr) override;
	CString GetCurrentKeyPath() override;
	void DisplayError(PCWSTR msg, HWND hWnd = nullptr, DWORD error = ::GetLastError()) const override;
	void QuickFilter(PCWSTR text) override;
	bool DeleteItems(std::vector<RegistryItemRef> const& items, HWND hWnd) override;

	CString GetColumnText(HWND, int row, int col) const;

	int GetRowImage(HWND, int row, int) const;
	void DoSort(const SortInfo* si);
	bool IsSortable(HWND, int col) const;
	BOOL OnRightClickList(HWND, int row, int col, const POINT&);
	BOOL OnDoubleClickList(HWND, int row, int col, const POINT& pt);

	bool DrawItem(LPDRAWITEMSTRUCT dis);

	enum {
		ID_LOCATION_FIRST = 1500, ID_LOCATION_LAST = 1799
	};

	BEGIN_MSG_MAP(CMainFrame)
		MESSAGE_HANDLER(WM_TIMER, OnTimer)
		MESSAGE_HANDLER(WM_SETFOCUS, OnSetFocus)
		MESSAGE_HANDLER(WM_DRAWITEM, OnDrawItem)
		NOTIFY_CODE_HANDLER(NM_SETFOCUS, OnFocusChanged)
		NOTIFY_CODE_HANDLER(TVN_ITEMEXPANDING, OnTreeItemExpanding)
		NOTIFY_CODE_HANDLER(TVN_SELCHANGED, OnTreeSelChanged)
		NOTIFY_CODE_HANDLER(LVN_ITEMCHANGED, OnListItemChanged)
		NOTIFY_CODE_HANDLER(TVN_BEGINLABELEDIT, OnTreeBeginEdit)
		NOTIFY_CODE_HANDLER(TVN_ENDLABELEDIT, OnTreeEndEdit)
		NOTIFY_CODE_HANDLER(LVN_ENDLABELEDIT, OnListEndEdit)
		NOTIFY_CODE_HANDLER(LVN_BEGINLABELEDIT, OnListBeginEdit)
		NOTIFY_HANDLER(TreeId, NM_RCLICK, OnTreeContextMenu)
		NOTIFY_CODE_HANDLER(TVN_KEYDOWN, OnTreeKeyDown)
		NOTIFY_HANDLER(TreeId, TVN_GETINFOTIP, OnTreeGetInfoTip)
		NOTIFY_CODE_HANDLER(LVN_KEYDOWN, OnListKeyDown)
		MESSAGE_HANDLER(WM_COPYDATA, OnGoToKeyExternal)
		MESSAGE_HANDLER(WM_BUILD_TREE, OnBuildTree)
		MESSAGE_HANDLER(WM_FIND_UPDATE, OnFindUpdate)
		MESSAGE_HANDLER(WM_RUN, OnRunOnUIThread)
		MESSAGE_HANDLER(WM_KEY_CHANGED, OnWatchedKeyChanged)
		MESSAGE_HANDLER(WM_MENUSELECT, OnMenuSelect)
		COMMAND_ID_HANDLER(ID_FILE_RUNASADMIN, OnRunAsAdmin)
		COMMAND_ID_HANDLER(IDM_EXIT, OnExit)
		COMMAND_ID_HANDLER(ID_VIEW_REFRESH, OnViewRefresh)
		COMMAND_ID_HANDLER(ID_OPTIONS_SHOWEXTRAHIVES, OnShowExtraHives)
		COMMAND_ID_HANDLER(ID_EDIT_READONLY, OnEditReadOnly)
		COMMAND_ID_HANDLER(ID_OPTIONS_ALWAYSONTOP, OnAlwaysOnTop)
		COMMAND_ID_HANDLER(ID_OPTIONS_AUTOREFRESH, OnAutoRefresh)
		COMMAND_ID_HANDLER(ID_OPTIONS_SKIPDUPLICATEKEYS, OnSkipDuplicateKeys)
		COMMAND_ID_HANDLER(ID_VIEW_DECIMALNUMBERS, OnDecimalNumbers)
		COMMAND_ID_HANDLER(ID_VIEW_SHOWKEYSINLIST, OnShowKeysInList)
		COMMAND_ID_HANDLER(ID_NEW_KEY, OnNewKey)
		COMMAND_ID_HANDLER(ID_NEW_VOLATILEKEY, OnNewKey)
		COMMAND_ID_HANDLER(ID_NEW_LINK, OnNewLink)
		COMMAND_ID_HANDLER(ID_VIEW_BACK, OnViewGoBack)
		COMMAND_ID_HANDLER(ID_VIEW_FORWARD, OnViewGoForward)
		COMMAND_ID_HANDLER(ID_VIEW_UP, OnViewGoUp)
		COMMAND_RANGE_HANDLER(ID_NEW_DWORDVALUE, ID_NEW_BINARYVALUE, OnNewValue)
		COMMAND_ID_HANDLER(ID_TOOLS_SCANKEYHANDLES, OnShowKeysHandles)
		COMMAND_ID_HANDLER(ID_TOOLS_SNAPSHOTS, OnSnapshots)
		COMMAND_ID_HANDLER(ID_TOOLS_MONITOR, OnMonitor)
		COMMAND_ID_HANDLER(ID_EDIT_COPY, OnEditCopy)
		COMMAND_ID_HANDLER(ID_EDIT_CUT, OnEditCut)
		COMMAND_ID_HANDLER(ID_EDIT_PASTE, OnEditPaste)
		COMMAND_ID_HANDLER(ID_EDIT_FIND, OnEditFind)
		COMMAND_ID_HANDLER(ID_EDIT_RENAME, OnEditRename)
		COMMAND_ID_HANDLER(ID_EDIT_DELETE, OnEditDelete)
		COMMAND_ID_HANDLER(ID_VIEW_SELECTALL, OnViewSelectAll)
		COMMAND_ID_HANDLER(ID_TREE_REFRESH, OnTreeRefresh)
		COMMAND_ID_HANDLER(ID_SEARCH_FINDNEXT, OnSearchFindNext)
		COMMAND_ID_HANDLER(ID_SEARCH_FINDPREVIOUS, OnSearchFindPrevious)
		COMMAND_ID_HANDLER(ID_EDIT_UNDO, OnEditUndo)
		COMMAND_ID_HANDLER(ID_EDIT_REDO, OnEditRedo)
		COMMAND_ID_HANDLER(ID_COPY_FULLNAME, OnCopyFullKeyName)
		COMMAND_ID_HANDLER(ID_COPY_NAME, OnCopyKeyName)
		COMMAND_ID_HANDLER(ID_EDIT_COPYASREGADD, OnCopyAsRegAdd)
		COMMAND_ID_HANDLER(ID_SEARCH_FINDALL, OnFindAll)
		COMMAND_RANGE_HANDLER(ID_LOCATION_FIRST, ID_LOCATION_LAST, OnKnownLocation)
		COMMAND_ID_HANDLER(ID_KEY_PERMISSIONS, OnKeyPermissions)
		COMMAND_ID_HANDLER(ID_KEY_PROPERTIES, OnProperties)
		COMMAND_ID_HANDLER(ID_SEARCH_QUICKFIND, OnQuickFind)
		COMMAND_ID_HANDLER(ID_KEY_GOTO, OnGotoKey)
		COMMAND_ID_HANDLER(ID_EDIT_ADDRESSBAR, OnEditAddressBar)
		COMMAND_ID_HANDLER(ID_FILE_EXPORT, OnExport)
		COMMAND_ID_HANDLER(ID_FILE_IMPORT, OnImport)
		COMMAND_ID_HANDLER(ID_FILE_CONNECTREMOTEREGISTRY, OnConnectRemote)
		COMMAND_ID_HANDLER(ID_FILE_DISCONNECT, OnDisconnectRemote)
		COMMAND_ID_HANDLER(ID_APP_ABOUT, OnAbout)
		COMMAND_ID_HANDLER(ID_OPTIONS_REPLACEREGEDIT, OnReplaceRegEdit)
		COMMAND_ID_HANDLER(ID_OPTIONS_DARKMODE, OnTheme)
		COMMAND_ID_HANDLER(ID_OPTIONS_PORTABLEMODE, OnPortableMode)
		COMMAND_ID_HANDLER(ID_THEME_LIGHT, OnTheme)
		COMMAND_ID_HANDLER(ID_THEME_SYSTEM, OnTheme)
		MESSAGE_HANDLER(WM_SETTINGCHANGE, OnSettingChange)
		MESSAGE_HANDLER(WM_DPICHANGED, OnDpiChanged)
		COMMAND_ID_HANDLER(ID_OPTIONS_ALLOWSINGLEINSTANCE, OnSingleInstance)
		COMMAND_ID_HANDLER(ID_FILE_LOADHIVE, OnLoadHive)
		COMMAND_ID_HANDLER(ID_FILE_UNLOADHIVE, OnUnloadHive)
		COMMAND_ID_HANDLER(ID_VIEW_ADDRESSBAR, OnViewAddressBar)
		COMMAND_ID_HANDLER(ID_VIEW_TOOLBAR, OnViewToolBar)
		COMMAND_ID_HANDLER(ID_VIEW_STATUSBAR, OnViewStatusBar)
		COMMAND_ID_HANDLER(ID_OPTIONS_FONT, OnOptionsFont)
		COMMAND_ID_HANDLER(ID_KEY_JUMPTOHIVEFILE, OnJumpToHiveFile)
		COMMAND_ID_HANDLER(ID_KEY_ADDBOOKMARK, OnAddBookmark)
		COMMAND_ID_HANDLER(ID_DELETE_BOOKMARK, OnDeleteBookmark)
		COMMAND_ID_HANDLER(ID_LOCATIONS_MANAGE, OnManageLocations)
		COMMAND_ID_HANDLER(ID_LOCATIONS_IMPORTREGEDITFAVORITES, OnImportRegEditFavorites)
		COMMAND_ID_HANDLER(ID_GOTOHIVE_CURRENTUSER, OnGotoHive)
		COMMAND_ID_HANDLER(ID_GOTOHIVE_LOCALMACHINE, OnGotoHive)
		COMMAND_ID_HANDLER(ID_GOTOHIVE_CLASSESROOT, OnGotoHive)
		MESSAGE_HANDLER(WM_SHOWWINDOW, OnShowWindow)
		MESSAGE_HANDLER(WM_CREATE, OnCreate)
		MESSAGE_HANDLER(WM_DESTROY, OnDestroy)
		COMMAND_ID_HANDLER(ID_OPTIONS_RESTOREDEFAULTFONT, OnRestoreDefaultFont)
		CHAIN_MSG_MAP(CAutoUpdateUI<CMainFrame>)
		CHAIN_MSG_MAP(CCustomDraw<CMainFrame>)
		//CHAIN_MSG_MAP(COwnerDraw<CMainFrame>)
		CHAIN_MSG_MAP(CVirtualListView<CMainFrame>)
		CHAIN_MSG_MAP(CFrameWindowImpl<CMainFrame>)
		REFLECT_NOTIFICATIONS_EX()
	ALT_MSG_MAP(2)
		MESSAGE_HANDLER(WM_KEYDOWN, OnEditKeyDown)
	END_MSG_MAP()

	// Handler prototypes (uncomment arguments if needed):
	//	LRESULT MessageHandler(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/)
	//	LRESULT CommandHandler(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/)
	//	LRESULT NotifyHandler(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/)

private:
	enum class StatusPane {
		Icon,
		Key
	};
	struct FindData {
		PCWSTR Path;
		PCWSTR Name;
		PCWSTR Data;
	};

	enum class ColumnType {
		Name, Type, Value, Details, Size, TimeStamp
	};
	enum class Operation {
		None,
		RenameKey,
		CreateKey,
		CreateVolatileKey,
		CreateValue,
		RenameValue,
	};
	enum class ClipboardOperation {
		Copy, Cut
	};
	struct ClipboardItem {
		CString Path;
		CString Name;
		bool Key;
	};

	struct LocalClipboard {
		ClipboardOperation Operation;
		std::vector<ClipboardItem> Items;
	};

	LRESULT OnCreate(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnDestroy(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnDrawItem(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnTimer(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnSetFocus(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnEditPaint(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnShowWindow(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnMenuSelect(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnFindUpdate(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnExit(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnAbout(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnBuildTree(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnTreeSelChanged(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnRunAsAdmin(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnListItemChanged(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnViewRefresh(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnTreeItemExpanding(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnShowExtraHives(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnAutoRefresh(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnSkipDuplicateKeys(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnDecimalNumbers(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnWatchedKeyChanged(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnShowKeysInList(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnAlwaysOnTop(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnFocusChanged(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnNewKey(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnNewLink(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnEditReadOnly(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnTreeBeginEdit(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnTreeEndEdit(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnEditUndo(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnEditRedo(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnTreeContextMenu(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnTreeKeyDown(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnTreeGetInfoTip(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnListKeyDown(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnEditFind(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnRunOnUIThread(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnSearchFindNext(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnSearchFindPrevious(WORD, WORD, HWND, BOOL&);
	LRESULT OnEditRename(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnEditCopy(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnEditCut(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnEditPaste(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnEditDelete(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnTreeRefresh(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnCopyFullKeyName(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnCopyKeyName(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnCopyAsRegAdd(WORD, WORD, HWND, BOOL&);
	LRESULT OnKnownLocation(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnFindAll(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnKeyPermissions(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnNewValue(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnListEndEdit(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnListBeginEdit(int /*idCtrl*/, LPNMHDR /*pnmh*/, BOOL& /*bHandled*/);
	LRESULT OnProperties(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnExport(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnImport(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnLoadHive(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnUnloadHive(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnReplaceRegEdit(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnTheme(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnPortableMode(WORD, WORD, HWND, BOOL&);
	// TotalReg.ini next to the executable: if it exists, the settings are kept there instead of in the Registry
	static CString GetIniPath();
	LRESULT OnSettingChange(UINT, WPARAM, LPARAM, BOOL&);
	void UpdateThemeUI();
	LRESULT OnSingleInstance(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnGotoKey(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnGoToKeyExternal(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnEditKeyDown(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	LRESULT OnEditAddressBar(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnViewAddressBar(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnViewToolBar(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnViewStatusBar(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnConnectRemote(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnDisconnectRemote(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnOptionsFont(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnRestoreDefaultFont(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnShowKeysHandles(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnSnapshots(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnMonitor(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnJumpToHiveFile(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnQuickFind(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnViewGoBack(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnViewGoForward(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnViewGoUp(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnAddBookmark(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnDeleteBookmark(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnManageLocations(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnImportRegEditFavorites(WORD, WORD, HWND, BOOL&);
	// quiet: report only when favorites were added
	int ImportRegEditFavorites(bool quiet);
	LRESULT OnViewSelectAll(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);
	LRESULT OnGotoHive(WORD /*wNotifyCode*/, WORD /*wID*/, HWND /*hWndCtl*/, BOOL& /*bHandled*/);

	void ConnectRemoteRegistry(CString hostname);
	void InitMenu(HMENU hMenu);
	BOOL ShowContextMenu(HMENU hMenu, DWORD flags, int x, int y, HWND hWnd = nullptr);
	void InitToolBar(CToolBarCtrl& tb);
	// for the window's DPI (and Windows' text size): the tree and list images, the fonts, the bars' sizes
	void UpdateImages();
	void UpdateFonts();
	void UpdateBars();
	LRESULT OnDpiChanged(UINT /*uMsg*/, WPARAM /*wParam*/, LPARAM /*lParam*/, BOOL& /*bHandled*/);
	CTreeItem InsertTreeItem(PCWSTR text, int image, NodeType type, HTREEITEM hParent = TVI_ROOT, HTREEITEM hAfter = TVI_SORT);
	CTreeItem InsertTreeItem(PCWSTR text, int image, int selectedImage, NodeType type, HTREEITEM hParent = TVI_ROOT, HTREEITEM hAfter = TVI_SORT);

	HTREEITEM BuildTree(HTREEITEM hRoot, HKEY hKey, PCWSTR name = nullptr);
	void InitTree();
	CString GetFullNodePath(HTREEITEM hItem) const;
	CString GetFullParentNodePath(HTREEITEM hItem) const;
	NodeType GetNodeData(HTREEITEM hItem) const;
	void SetNodeData(HTREEITEM hItem, NodeType type);
	void ExpandItem(HTREEITEM hItem);
	void RefreshFull(HTREEITEM hItem);
	HKEY GetKeyFromNode(HTREEITEM hItem) const;
	CTreeItem InsertKeyItem(HTREEITEM hParent, PCWSTR name, NodeType type = NodeType::Key);
	HTREEITEM FindItemByPath(PCWSTR path) const;
	void InvokeTreeContextMenu(const CPoint& pt);
	CString GetKeyDetails(const RegistryItem& item) const;
	CString GetValueDetails(const RegistryItem& item) const;
	CString ComputeValueDetails(const RegistryItem& item) const;
	bool RefreshItem(HTREEITEM hItem);
	void DisplayBackupRestorePrivilegeError();
	bool OfferElevation(PCWSTR text, HWND hWnd = nullptr) override;
	// restarts elevated at the current key; false if the elevated instance didn't start
	bool RestartElevated();
	// saves the settings, bookmarks and locations (on exit, and before restarting elevated)
	void SaveSettings();
	void ShowExtraHives(bool show);
	// for commands that create a key: adds its tree item, and removes it when undone
	auto CreatedKeyCallback() {
		return [this](auto& cmd, bool execute) {
			if (execute) {
				auto hParent = FindItemByPath(cmd.GetPath());
				ATLASSERT(hParent);
				auto hItem = InsertKeyItem(hParent, cmd.GetName());
				m_Tree.EnsureVisible(hItem);
			}
			else {
				auto hItem = FindItemByPath(cmd.GetPath() + L"\\" + cmd.GetName());
				ATLASSERT(hItem);
				m_Tree.DeleteItem(hItem);
			}
			return true;
		};
	}
	// auto refresh
	void UpdateWatch();
	void RefreshWatchedKey();
	bool CanAutoRefreshNow() const;
	std::map<CString, size_t> TakeSnapshot() const;
	bool IsHighlighted(RegistryItem const& item) const;
	void SyncTreeItem(HTREEITEM hItem);
	void ImportRegFile(CString const& fileName);
	void ImportHiveFile(CString const& fileName);
	int GetKeyImage(const RegistryItem& item) const;
	INT_PTR ShowValueProperties(RegistryItem& item, int index);
	void SetDarkMode(bool dark);
	HTREEITEM GotoKey(const CString& path, bool knownToExist = false);
	// the rebar's bands, in the order OnCreate adds them
	enum : UINT { ToolBarBand, QuickFilterBand, AddressBarBand };
	void ShowBand(UINT id, bool show);
	void RemoveNewValueRow();
	void UpdateRegEditBridge();
	void InitLocations();
	HTREEITEM BuildKeyPath(const CString& path, bool accessible);
	CTreeItem AddBookmark(HTREEITEM hItem);

	AppCommandCallback<DeleteKeyCommand> GetDeleteKeyCommandCallback();

	void UpdateUI();
	void UpdateFilter();
	void UpdateList(bool newLocation = false);

	CommandManager m_CmdMgr;
	LocationManager m_Locations;
	LocalClipboard m_Clipboard;
	mutable RegistryKey m_CurrentKey;
	CString m_CurrentPath;
	CCustomSplitterWindow m_MainSplitter;
	CQuickFilterBar m_QuickFilter;
	CMultiPaneStatusBarCtrl m_StatusBar;
	CListViewCtrl m_List;
	CContainedWindowT<CEdit> m_AddressBar;
	mutable CTreeViewCtrlEx m_Tree;
	CListViewCtrl m_Details;
	SortedFilteredVector<RegistryItem> m_Items;
	CTreeItem m_hLocalRoot, m_hStdReg, m_hRealReg, m_hBookmarks;
	NodeType m_CurrentNodeType{ NodeType::None };
	int m_CurrentSelectedItem{ -1 };
	// the list's label edit in progress (or about to start)
	Operation m_CurrentOperation{ Operation::None };
	// the placeholder item of a key being created in the tree; any other tree edit is a rename
	HTREEITEM m_NewKeyItem{ nullptr };
	bool m_NewKeyVolatile{ false };
	CFindDlg m_FindDlg;
	CEdit m_QuickSearch;
	HANDLE m_hSingleInstMutex{ nullptr };
	CString m_StartKey;
	bool m_StartKeyQuiet{ false };
	CString m_ImportFile;
	CComObject<CEnumStrings>* m_AutoCompleteStrings{ nullptr };
	CFont m_Font;		// chosen in Options / Font (none: m_UIFont)
	CFont m_UIFont;		// Windows' font for controls, at the window's DPI
	CImageList m_Images;	// the tree's and the list's
	HWND m_hToolBar{ nullptr };
	UINT m_Dpi{ USER_DEFAULT_SCREEN_DPI };
	CKeysHandlesDlg m_HandlesDlg;
	CString m_StatusText;
	CString m_QuickFilterText;
	CString m_LastKey;
	NavigationManager<HTREEITEM> m_Navigation;
	CFindAllDlg* m_pFindAll{ nullptr };
	std::unique_ptr<CSnapshotDlg> m_Snapshots;
	std::unique_ptr<CMonitorDlg> m_MonitorDlg;
	// stands in for RegEdit's window while TotalReg replaces RegEdit
	std::unique_ptr<CRegEditBridge> m_RegEditBridge;
	bool m_ReadOnly{ true };
	bool m_UpdateNoDelay{ false };
	bool m_NewLocation{ false };
	// auto refresh: the watched key, its contents when last refreshed, and recently changed items (with expiry ticks)
	KeyWatcher m_Watcher;
	WPARAM m_WatchCookie{ 0 };
	std::map<CString, size_t> m_Snapshot;
	std::map<CString, ULONGLONG> m_Highlights;
};
