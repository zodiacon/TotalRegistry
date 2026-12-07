#include "pch.h"
#include "RegEditBridge.h"
#include "Registry.h"
#include "CommandLine.h"

CRegEditBridge::CRegEditBridge(std::function<void(CString const&)> navigate, HWND hMain) : m_Navigate(std::move(navigate)), m_hMain(hMain) {
}

bool CRegEditBridge::Create() {
	// owned by the main window, never shown; RegEdit's title, for tools that look for it
	return CWindowImpl::Create(m_hMain, rcDefault, L"Registry Editor", WS_OVERLAPPEDWINDOW) != nullptr;
}

LRESULT CRegEditBridge::OnCreate(UINT, WPARAM, LPARAM, BOOL&) {
	m_Tree.Create(m_hWnd, rcDefault, nullptr,
		WS_CHILD | WS_VISIBLE | TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS, 0, 1);
	m_AddressBar.Create(m_hWnd, rcDefault, nullptr, WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL, 0, 2);
	::SetWindowSubclass(m_AddressBar, AddressBarProc, 0, reinterpret_cast<DWORD_PTR>(this));

	// RegEdit's tree: Computer, with the root keys under it
	m_hComputer = m_Tree.InsertItem(L"Computer", TVI_ROOT, TVI_LAST);
	for (auto name : { L"HKEY_CLASSES_ROOT", L"HKEY_CURRENT_USER", L"HKEY_LOCAL_MACHINE", L"HKEY_USERS", L"HKEY_CURRENT_CONFIG" }) {
		TVINSERTSTRUCT tvis{ m_hComputer, TVI_LAST };
		tvis.item.mask = TVIF_TEXT | TVIF_CHILDREN;
		tvis.item.pszText = const_cast<PWSTR>(name);
		tvis.item.cChildren = 1;
		m_Tree.InsertItem(&tvis);
	}
	m_Tree.Expand(m_hComputer, TVE_EXPAND);
	m_Tree.SelectItem(m_hComputer);
	return 0;
}

LRESULT CRegEditBridge::OnWindowPosChanging(UINT, WPARAM, LPARAM lp, BOOL&) {
	// tools show the window they drive; this one stays hidden
	reinterpret_cast<WINDOWPOS*>(lp)->flags &= ~SWP_SHOWWINDOW;
	return 0;
}

LRESULT CRegEditBridge::OnActivate(UINT, WPARAM wp, LPARAM, BOOL&) {
	// tools bring the window they drive to the front: bring the main window instead
	if (LOWORD(wp) != WA_INACTIVE) {
		if (::IsIconic(m_hMain))
			::ShowWindow(m_hMain, SW_RESTORE);
		::SetForegroundWindow(m_hMain);
	}
	return 0;
}

LRESULT CRegEditBridge::OnItemExpanding(int, LPNMHDR hdr, BOOL&) {
	auto tv = reinterpret_cast<NMTREEVIEW*>(hdr);
	auto hItem = tv->itemNew.hItem;
	if (tv->action != TVE_EXPAND || hItem == m_hComputer || m_Tree.GetChildItem(hItem))
		return FALSE;

	// fill in the subkeys the first time, in RegEdit's order
	std::vector<CString> names;
	if (auto key = Registry::OpenKey(GetPath(hItem), KEY_ENUMERATE_SUB_KEYS)) {
		Registry::EnumSubKeys(key.Get(), [&](auto name, const auto&) {
			names.push_back(name);
			return true;
			});
	}
	std::ranges::sort(names, [](auto& n1, auto& n2) { return n1.CompareNoCase(n2) < 0; });
	for (auto& name : names) {
		TVINSERTSTRUCT tvis{ hItem, TVI_LAST };
		tvis.item.mask = TVIF_TEXT | TVIF_CHILDREN;
		tvis.item.pszText = const_cast<PWSTR>((PCWSTR)name);
		tvis.item.cChildren = 1;
		m_Tree.InsertItem(&tvis);
	}
	if (names.empty()) {
		TVITEM item{ TVIF_CHILDREN, hItem };
		m_Tree.SetItem(&item);
	}
	return FALSE;
}

LRESULT CRegEditBridge::OnSelChanged(int, LPNMHDR, BOOL&) {
	// tools select one key after another on the way: show where they stop
	SetTimer(NavigateTimer, 300);
	return 0;
}

LRESULT CRegEditBridge::OnTimer(UINT, WPARAM id, LPARAM, BOOL& handled) {
	if (id != NavigateTimer) {
		handled = FALSE;
		return 0;
	}
	KillTimer(NavigateTimer);
	Navigate(GetPath(m_Tree.GetSelectedItem()));
	return 0;
}

LRESULT CALLBACK CRegEditBridge::AddressBarProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR, DWORD_PTR data) {
	// a path typed into the address bar, then Enter
	if ((msg == WM_KEYDOWN && wp == VK_RETURN) || (msg == WM_CHAR && wp == L'\r')) {
		if (msg == WM_KEYDOWN) {
			CString text;
			CWindow(hWnd).GetWindowText(text);
			reinterpret_cast<CRegEditBridge*>(data)->Navigate(CommandLine::FromRegEditPath(text));
		}
		return 0;
	}
	return ::DefSubclassProc(hWnd, msg, wp, lp);
}

CString CRegEditBridge::GetPath(HTREEITEM hItem) const {
	CString path;
	for (; hItem && hItem != m_hComputer; hItem = m_Tree.GetParentItem(hItem)) {
		CString name;
		m_Tree.GetItemText(hItem, name);
		path = path.IsEmpty() ? name : name + L"\\" + path;
	}
	return path;
}

void CRegEditBridge::Navigate(CString const& path) {
	if (!path.IsEmpty())
		m_Navigate(path);
}
