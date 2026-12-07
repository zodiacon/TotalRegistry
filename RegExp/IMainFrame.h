#pragma once

struct AppSettings;

// a key (Path is its parent's path) or a value (Path is its key's path)
struct RegistryItemRef {
	CString Path;
	CString Name;
	bool Key;
};

struct IMainFrame abstract {
	virtual void OnFindStart() = 0;
	virtual void OnFindNext(PCWSTR path, PCWSTR name, PCWSTR data) = 0;
	virtual void OnFindEnd(bool cancelled) = 0;
	virtual bool GoToItem(PCWSTR path, PCWSTR name, PCWSTR data) = 0;
	virtual CString GetCurrentKeyPath() = 0;
	virtual BOOL TrackPopupMenu(HMENU hMenu, DWORD flags, int x, int y, HWND hWnd = nullptr) = 0;
	virtual HWND GetHwnd() const = 0;
	virtual void DisplayError(PCWSTR text, HWND hWnd = nullptr, DWORD err = ::GetLastError()) const = 0;
	virtual HTREEITEM GotoKey(CString const&, bool knownToExist) = 0;
	virtual void QuickFilter(PCWSTR text) = 0;
	// deletes the items as one command that can be undone; shows errors over hWnd; false if nothing was deleted
	virtual bool DeleteItems(std::vector<RegistryItemRef> const& items, HWND hWnd) = 0;
	// when not running elevated: shows the text and offers to restart elevated at the current key;
	// true if the restart is under way (this instance closes)
	virtual bool OfferElevation(PCWSTR text, HWND hWnd = nullptr) = 0;
};
