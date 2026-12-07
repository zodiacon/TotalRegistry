#include "pch.h"
#include "SecurityInformation.h"

#pragma comment(lib, "Aclui.lib")

CSecurityInformation::~CSecurityInformation() {
}

STDMETHODIMP CSecurityInformation::QueryInterface(REFIID riid, void** ppvObj) {
	if (riid == IID_IUnknown || riid == IID_ISecurityInformation)
		return *ppvObj = this, S_OK;
	return E_NOINTERFACE;
}

STDMETHODIMP CSecurityInformation::GetObjectInformation(PSI_OBJECT_INFO pInfo) {
	pInfo->dwFlags = SI_ADVANCED | SI_EDIT_OWNER | SI_CONTAINER | (m_ReadOnly ? (SI_READONLY | SI_OWNER_READONLY) : 0);
	pInfo->hInstance = nullptr;
	pInfo->pszPageTitle = nullptr;
	pInfo->pszObjectName = (LPWSTR)(LPCWSTR)m_Name;

	return S_OK;
}

STDMETHODIMP CSecurityInformation::GetAccessRights(const GUID* pguidObjectType,
	DWORD dwFlags, PSI_ACCESS* ppAccess, ULONG* pcAccesses, ULONG* piDefaultAccess) {
	// the same rights RegEdit shows
	static SI_ACCESS access[] = {
		{ &GUID_NULL, KEY_ALL_ACCESS, L"Full Control", SI_ACCESS_GENERAL | SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, KEY_READ, L"Read", SI_ACCESS_GENERAL },
		{ &GUID_NULL, KEY_QUERY_VALUE, L"Query Value", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, KEY_SET_VALUE, L"Set Value", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, KEY_CREATE_SUB_KEY, L"Create Subkey", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, KEY_ENUMERATE_SUB_KEYS, L"Enumerate Subkeys", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, KEY_NOTIFY, L"Notify", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, KEY_CREATE_LINK, L"Create Link", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, DELETE, L"Delete", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, WRITE_DAC, L"Write DAC", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, WRITE_OWNER, L"Write Owner", SI_ACCESS_SPECIFIC },
		{ &GUID_NULL, READ_CONTROL, L"Read Control", SI_ACCESS_SPECIFIC },
	};

	*ppAccess = access;
	*pcAccesses = _countof(access);
	*piDefaultAccess = 1;	// Read

	return S_OK;
}

STDMETHODIMP CSecurityInformation::GetInheritTypes(PSI_INHERIT_TYPE* ppInheritTypes, ULONG* pcInheritTypes) {
	static SI_INHERIT_TYPE types[] = {
		{ &GUID_NULL, 0, L"This key only" },
		{ &GUID_NULL, CONTAINER_INHERIT_ACE, L"This key and subkeys" },
		{ &GUID_NULL, CONTAINER_INHERIT_ACE | INHERIT_ONLY_ACE, L"Subkeys only" },
	};
	*ppInheritTypes = types;
	*pcInheritTypes = _countof(types);
	return S_OK;
}

STDMETHODIMP CSecurityInformation::SetSecurity(SECURITY_INFORMATION SecurityInformation, PSECURITY_DESCRIPTOR pSecurityDescriptor) {
	//
	// SetKernelObjectSecurity stores the descriptor as is, which breaks inheritance (#89);
	// SetSecurityInfo recomputes the inherited ACEs and propagates inheritable ones to the subkeys, like RegEdit
	//
	auto si = SecurityInformation;
	SECURITY_DESCRIPTOR_CONTROL control = 0;
	DWORD revision;
	if (!::GetSecurityDescriptorControl(pSecurityDescriptor, &control, &revision))
		return HRESULT_FROM_WIN32(::GetLastError());

	BOOL present, defaulted;
	PSID owner = nullptr, group = nullptr;
	PACL dacl = nullptr, sacl = nullptr;
	if (si & OWNER_SECURITY_INFORMATION)
		::GetSecurityDescriptorOwner(pSecurityDescriptor, &owner, &defaulted);
	if (si & GROUP_SECURITY_INFORMATION)
		::GetSecurityDescriptorGroup(pSecurityDescriptor, &group, &defaulted);
	if (si & DACL_SECURITY_INFORMATION) {
		::GetSecurityDescriptorDacl(pSecurityDescriptor, &present, &dacl, &defaulted);
		// whether the key inherits from its parent
		if ((si & (PROTECTED_DACL_SECURITY_INFORMATION | UNPROTECTED_DACL_SECURITY_INFORMATION)) == 0)
			si |= (control & SE_DACL_PROTECTED) ? PROTECTED_DACL_SECURITY_INFORMATION : UNPROTECTED_DACL_SECURITY_INFORMATION;
	}
	if (si & SACL_SECURITY_INFORMATION) {
		::GetSecurityDescriptorSacl(pSecurityDescriptor, &present, &sacl, &defaulted);
		if ((si & (PROTECTED_SACL_SECURITY_INFORMATION | UNPROTECTED_SACL_SECURITY_INFORMATION)) == 0)
			si |= (control & SE_SACL_PROTECTED) ? PROTECTED_SACL_SECURITY_INFORMATION : UNPROTECTED_SACL_SECURITY_INFORMATION;
	}
	return HRESULT_FROM_WIN32(::SetSecurityInfo(m_hObject, SE_REGISTRY_KEY, si, owner, group, dacl, sacl));
}

STDMETHODIMP CSecurityInformation::MapGeneric(const GUID* pguidObjectType, UCHAR* pAceFlags, ACCESS_MASK* pMask) {
	static GENERIC_MAPPING mapping = { KEY_READ, KEY_WRITE, KEY_EXECUTE, KEY_ALL_ACCESS };
	// keys have no child objects, only child containers
	*pAceFlags &= ~OBJECT_INHERIT_ACE;
	::MapGenericMask(pMask, &mapping);
	return S_OK;
}

STDMETHODIMP CSecurityInformation::PropertySheetPageCallback(HWND hwnd, UINT uMsg, SI_PAGE_TYPE uPage) {
	return S_OK;
}

STDMETHODIMP CSecurityInformation::GetSecurity(SECURITY_INFORMATION RequestedInformation,
	PSECURITY_DESCRIPTOR* ppSecurityDescriptor, BOOL fDefault) {
	auto code = ::GetSecurityInfo(m_hObject, SE_REGISTRY_KEY, RequestedInformation,
		nullptr, nullptr, nullptr, nullptr, ppSecurityDescriptor);

	return HRESULT_FROM_WIN32(code);
}
