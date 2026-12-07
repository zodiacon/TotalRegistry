#include "pch.h"
#include "resource.h"
#include "FindDlg.h"

CFindDlg::CFindDlg(IMainFrame* frame) : m_pFrame(frame) {
}

void CFindDlg::UpdateUI() {
    auto options = AppSettings::Get().Find();
    CheckButton(IDC_SEARCH_KEYS, options, FindOptions::SearchKeys);
    CheckButton(IDC_SEARCH_VALUES, options, FindOptions::SearchValues);
    CheckButton(IDC_SEARCH_DATA, options, FindOptions::SearchData);
    if (!CheckButton(IDC_SEARCH_SELECTED, options, FindOptions::SearchSelected))
        CheckDlgButton(IDC_SEARCH_ALL, BST_CHECKED);
    CheckButton(IDC_SEARCH_MATCHWHOLE, options, FindOptions::MatchWholeWords);
    CheckButton(IDC_SEARCH_CASE, options, FindOptions::MatchCase);
    CheckButton(IDC_SEARCH_STD, options, FindOptions::SearchStdRegistry);
    CheckButton(IDC_SEARCH_REAL, options, FindOptions::SearchRealRegistry);
    GetDlgItem(IDC_CANCEL).EnableWindow(m_Searcher.IsRunning());

}

void CFindDlg::Cancel() {
    m_Searcher.Cancel();
}

void CFindDlg::FindNext() {
    if (GetDlgItem(IDC_FIND).IsWindowEnabled())
        SendMessage(WM_COMMAND, IDC_FIND);
}

void CFindDlg::FindPrevious() {
    if (GetDlgItem(IDC_FIND_PREVIOUS).IsWindowEnabled())
        SendMessage(WM_COMMAND, IDC_FIND_PREVIOUS);
}

bool CFindDlg::IsFindNextAvailable() const {
    return IsWindow() && GetDlgItem(IDC_TEXT).GetWindowTextLength() > 0;
}

bool CFindDlg::IsFindPreviousAvailable() const {
    return IsWindow() && GetDlgItem(IDC_FIND_PREVIOUS).IsWindowEnabled();
}

bool CFindDlg::ResultsMatch() const {
    CString text;
    GetDlgItemText(IDC_TEXT, text);
    std::lock_guard lock(m_ResultsLock);
    return !m_Results.empty() && text == m_ResultsText && AppSettings::Get().SearchOptions() == m_ResultsOptions;
}

void CFindDlg::ShowResult(size_t index) {
    Result result;
    {
        std::lock_guard lock(m_ResultsLock);
        if (index >= m_Results.size())
            return;
        m_Current = index;
        result = m_Results[index];
    }
    UpdateResultUI();
    m_pFrame->GoToItem(result.Path, result.Name, result.Data);
}

void CFindDlg::UpdateResultUI() {
    size_t current, count;
    {
        std::lock_guard lock(m_ResultsLock);
        current = m_Current;
        count = m_Results.size();
    }
    // the search is still waiting for Find Next while results are shown, so Find Previous stays enabled
    GetDlgItem(IDC_FIND_PREVIOUS).EnableWindow(count > 0 && current > 0 && !m_Progress.IsWindowVisible());
    if (count > 0)
        SetDlgItemText(IDC_STATUS, std::format(L"{} of {}", current + 1, count).c_str());
}

bool CFindDlg::CheckButton(UINT id, FindOptions options, FindOptions value) {
    bool check = (options & value) == value;
    CheckDlgButton(id, check ? BST_CHECKED : BST_UNCHECKED);
    return check;
}

FindOptions CFindDlg::UpdateOptions() {
    //
    // save options
    //
    auto options = FindOptions::None;
    if (IsDlgButtonChecked(IDC_SEARCH_KEYS))
        options |= FindOptions::SearchKeys;
    if (IsDlgButtonChecked(IDC_SEARCH_VALUES))
        options |= FindOptions::SearchValues;
    if (IsDlgButtonChecked(IDC_SEARCH_DATA))
        options |= FindOptions::SearchData;
    if (IsDlgButtonChecked(IDC_SEARCH_SELECTED))
        options |= FindOptions::SearchSelected;
    if (IsDlgButtonChecked(IDC_SEARCH_STD))
        options |= FindOptions::SearchStdRegistry;
    if (IsDlgButtonChecked(IDC_SEARCH_REAL))
        options |= FindOptions::SearchRealRegistry;
    if (IsDlgButtonChecked(IDC_SEARCH_MATCHWHOLE))
        options |= FindOptions::MatchWholeWords;
    if (IsDlgButtonChecked(IDC_SEARCH_CASE))
        options |= FindOptions::MatchCase;

    AppSettings::Get().Find(options);
    return AppSettings::Get().SearchOptions();
}

LRESULT CFindDlg::OnInitDialog(UINT, WPARAM, LPARAM, BOOL&) {
    CenterWindow(m_pFrame->GetHwnd());
    SetDialogIcon(IDI_FIND);
    AddIconToButton(IDC_CANCEL, IDI_DELETE);
    AddIconToButton(IDC_FIND, IDI_FIND_NEXT);
    AddIconToButton(IDC_NEW, IDI_FIND);

    m_Progress.Attach(GetDlgItem(IDC_PROGRESS));
    ::SetWindowTheme(m_Progress, L"Explorer", L"");
    m_Progress.SetMarquee(TRUE);
    UpdateUI();

    return 0;
}

LRESULT CFindDlg::OnCloseCmd(WORD, WORD wID, HWND, BOOL&) {
    m_Searcher.Cancel();
    UpdateOptions();
    ShowWindow(SW_HIDE);
    return 0;
}

LRESULT CFindDlg::OnFind(WORD, WORD wID, HWND, BOOL&) {
    auto options = UpdateOptions();
    // after Find Previous, go forward through the results already found first
    if (ResultsMatch()) {
        size_t next;
        {
            std::lock_guard lock(m_ResultsLock);
            next = m_Current + 1 < m_Results.size() ? m_Current + 1 : 0;
        }
        if (next > 0) {
            ShowResult(next);
            return 0;
        }
    }

    GetDlgItem(IDC_FIND).EnableWindow(FALSE);
    GetDlgItem(IDC_FIND_PREVIOUS).EnableWindow(FALSE);
    GetDlgItem(IDC_NEW).EnableWindow(FALSE);
    GetDlgItem(IDC_CANCEL).EnableWindow();
    m_Progress.ShowWindow(SW_SHOW);

    CString text;
    GetDlgItemText(IDC_TEXT, text);
    m_Searcher.SetText(text);
    m_Searcher.SetOptions(options);
    SetDlgItemText(IDC_STATUS, L"Searching...");
    if (m_Searcher.CanContinue()) {
        m_Searcher.Continue();
        return 0;
    }
  
    {
        std::lock_guard lock(m_ResultsLock);
        m_Results.clear();
        m_Current = 0;
        m_ResultsText = text;
        m_ResultsOptions = options;
    }
    m_Searcher.SetStartKey(m_pFrame->GetCurrentKeyPath());
    m_Searcher.Find([&](auto path, auto name, auto data) {
        ResetUI();
        if (path == nullptr) {
            // search done
            UpdateResultUI();
            m_pFrame->OnFindEnd(m_Searcher.IsCancelled());
        }
        else {
            {
                std::lock_guard lock(m_ResultsLock);
                m_Results.push_back({ path, name ? name : L"", data ? data : L"" });
                m_Current = m_Results.size() - 1;
            }
            UpdateResultUI();
            m_pFrame->OnFindNext(path, name, data);
        }
        });

    return 0;
}

LRESULT CFindDlg::OnCancel(WORD, WORD wID, HWND, BOOL&) {
    if(m_Searcher.IsRunning())
        m_Searcher.Cancel();

    return 0;
}

LRESULT CFindDlg::OnNewSearch(WORD, WORD wID, HWND, BOOL&) {
    m_Searcher.Cancel();
    {
        std::lock_guard lock(m_ResultsLock);
        m_Results.clear();
        m_Current = 0;
    }
    UpdateResultUI();
    SetDlgItemText(IDC_STATUS, L"");
    return 0;
}

LRESULT CFindDlg::OnFindPrevious(WORD, WORD wID, HWND, BOOL&) {
    UpdateOptions();
    if (!ResultsMatch()) {
        // the text or options changed: these results are for another search
        GetDlgItem(IDC_FIND_PREVIOUS).EnableWindow(FALSE);
        return 0;
    }
    size_t current;
    {
        std::lock_guard lock(m_ResultsLock);
        current = m_Current;
    }
    if (current > 0)
        ShowResult(current - 1);
    return 0;
}

LRESULT CFindDlg::OnTextChanged(WORD, WORD wID, HWND, BOOL&) {
    GetDlgItem(IDC_FIND).EnableWindow(GetDlgItem(IDC_TEXT).GetWindowTextLength() > 0);
    GetDlgItem(IDC_FIND_PREVIOUS).EnableWindow(FALSE);
    return 0;
}

LRESULT CFindDlg::OnClick(WORD, WORD wID, HWND, BOOL&) {
    if (GetDlgItem(IDC_FIND).IsWindowEnabled()) {
        if (IsDlgButtonChecked(IDC_SEARCH_STD) == BST_UNCHECKED && IsDlgButtonChecked(IDC_SEARCH_REAL) == BST_UNCHECKED)
            GetDlgItem(IDC_FIND).EnableWindow(FALSE);
    }
    return 0;
}

void CFindDlg::ResetUI() {
    GetDlgItem(IDC_FIND).EnableWindow(TRUE);
    GetDlgItem(IDC_CANCEL).EnableWindow(FALSE);
    GetDlgItem(IDC_NEW).EnableWindow();
    m_Progress.ShowWindow(SW_HIDE);
    SetDlgItemText(IDC_STATUS, L"");
}
