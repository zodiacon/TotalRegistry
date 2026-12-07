#include "pch.h"
#include "CopyKeyCommand.h"
#include "Registry.h"
#include "KeyBackup.h"

namespace {
	bool KeyExists(HKEY hParent, PCWSTR name) {
		HKEY hKey;
		// a link is opened itself, so a link to a missing key still counts
		auto error = ::RegOpenKeyEx(hParent, name, REG_OPTION_OPEN_LINK, KEY_QUERY_VALUE, &hKey);
		if (error == ERROR_SUCCESS)
			::RegCloseKey(hKey);
		return error != ERROR_FILE_NOT_FOUND && error != ERROR_PATH_NOT_FOUND;
	}
}

CopyKeyCommand::CopyKeyCommand(PCWSTR path, PCWSTR name, PCWSTR targetPath, AppCommandCallback<CopyKeyCommand> cb)
	: RegAppCommandBase(L"Paste Key " + CString(name), path, name, cb), m_TargetPath(targetPath) {
}

const CString& CopyKeyCommand::GetTargetPath() const {
	return m_TargetPath;
}

const CString& CopyKeyCommand::GetTargetName() const {
	return m_TargetName;
}

bool CopyKeyCommand::Execute() {
	auto sourcePath = m_Path + L"\\" + m_Name;
	auto source = Registry::OpenKey(sourcePath, KEY_READ);
	if (!source)
		return false;

	auto parent = Registry::OpenKey(m_TargetPath, KEY_QUERY_VALUE | KEY_CREATE_SUB_KEY);
	if (!parent)
		return false;

	//
	// pasting into the key itself or into one of its subkeys: RegCopyTree would copy
	// the new key into itself without end, so copy a clone made before the new key exists
	//
	KeyBackup clone;
	bool cloned = Registry::IsKeyInTree(m_TargetPath, sourcePath);
	if (cloned) {
		auto error = clone.Save(source.Get(), L"", false);
		if (error != ERROR_SUCCESS) {
			::SetLastError(error);
			return false;
		}
	}

	m_TargetName = Registry::GetCopyName(m_Name, [&](auto& name) { return KeyExists(parent.Get(), name); });
	CRegKey target;
	DWORD disposition;
	auto error = target.Create(parent.Get(), m_TargetName, nullptr, 0, KEY_ALL_ACCESS, nullptr, &disposition);
	if (error == ERROR_SUCCESS && disposition != REG_CREATED_NEW_KEY)
		error = ERROR_ALREADY_EXISTS;	// created meanwhile; Undo would delete it
	if (error != ERROR_SUCCESS) {
		::SetLastError(error);
		return false;
	}

	error = cloned ? clone.Restore(target) : ::RegCopyTree(source.Get(), nullptr, target);
	if (error != ERROR_SUCCESS) {
		target.Close();
		::RegDeleteTree(parent.Get(), m_TargetName);
		::SetLastError(error);
		return false;
	}

	return InvokeCallback(true);
}

bool CopyKeyCommand::Undo() {
	// delete the copy (never the source)
	auto key = Registry::OpenKey(m_TargetPath, KEY_QUERY_VALUE | KEY_ENUMERATE_SUB_KEYS | DELETE);
	if (!key)
		return false;

	LSTATUS error;
	if (ERROR_SUCCESS != (error = ::RegDeleteTree(key.Get(), m_TargetName))) {
		::SetLastError(error);
		return false;
	}
	return InvokeCallback(false);
}
