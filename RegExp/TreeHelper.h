#pragma once

struct TreeHelper {
	explicit TreeHelper(CTreeViewCtrlEx& tv) : m_TV(tv) {}
	HTREEITEM FindChild(HTREEITEM item, PCWSTR name) const;
	HTREEITEM FindItem(HTREEITEM hParent, PCWSTR name);
	// the deepest item along path that is already in the tree, without expanding anything; hParent if none
	HTREEITEM FindLoadedItem(HTREEITEM hParent, PCWSTR path) const;
	int DeleteChildren(HTREEITEM hItem);
	void DoForEachItem(HTREEITEM hRoot, DWORD state, std::function<void(HTREEITEM, DWORD)> action);
	std::map<CString, HTREEITEM> GetChildItems(HTREEITEM hItem);

private:
	CTreeViewCtrlEx& m_TV;
};
