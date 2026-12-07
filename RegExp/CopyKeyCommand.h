#pragma once

#include "AppCommandBase.h"

//
// copies the key path\name under targetPath; if a key of that name is already there,
// the copy gets a new name ("Copy Of name"...), so the command never changes an existing key
//
struct CopyKeyCommand : public RegAppCommandBase<CopyKeyCommand> {
	CopyKeyCommand(PCWSTR path, PCWSTR name, PCWSTR targetPath, AppCommandCallback<CopyKeyCommand> cb = nullptr);

	const CString& GetTargetPath() const;
	// the name of the copy, after Execute
	const CString& GetTargetName() const;

	bool Execute() override;
	bool Undo() override;

private:
	CString m_TargetPath;
	CString m_TargetName;
};
