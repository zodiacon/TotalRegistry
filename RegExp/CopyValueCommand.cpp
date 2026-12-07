#include "pch.h"
#include "CopyValueCommand.h"
#include "Registry.h"

CopyValueCommand::CopyValueCommand(PCWSTR path, PCWSTR name, PCWSTR targetPath, AppCommandCallback<CopyValueCommand> cb) 
	: RegAppCommandBase(L"Paste value " + CString(name), path, name, cb), m_TargetPath(targetPath) {
}

bool CopyValueCommand::Execute() {
	auto key = Registry::OpenKey(GetPath(), KEY_QUERY_VALUE);
	if (!key)
		return false;

	auto target = Registry::OpenKey(m_TargetPath, KEY_WRITE | KEY_READ);
	if (!target)
		return false;

	LSTATUS error = ERROR_SUCCESS;
	m_TargetName = Registry::GetCopyName(m_Name, [&](auto& name) {
		DWORD size = 0;
		auto status = target.QueryValue(name, nullptr, nullptr, &size);
		if (status != ERROR_SUCCESS && status != ERROR_FILE_NOT_FOUND)
			error = status;
		return status != ERROR_FILE_NOT_FOUND;
		});
	if (error != ERROR_SUCCESS) {
		::SetLastError(error);
		return false;
	}

	if (!Registry::CopyValue(key.Get(), target.Get(), GetName(), m_TargetName))
		return false;

	return InvokeCallback(true);
}

bool CopyValueCommand::Undo() {
	auto target = Registry::OpenKey(m_TargetPath, KEY_WRITE);
	if (!target)
		return false;

	auto error = target.DeleteValue(m_TargetName);
	::SetLastError(error);
	if (ERROR_SUCCESS != error)
		return false;

	return InvokeCallback(false);
}
