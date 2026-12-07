#include "pch.h"
#include <catch2/catch_test_macros.hpp>
#include "TestHelpers.h"
#include "Registry.h"
#include "SecurityInformation.h"
#include <wil\resource.h>
#include <sddl.h>

using namespace TestHelpers;

namespace {
	CString GetDaclSddl(HKEY hKey, SECURITY_DESCRIPTOR_CONTROL* control = nullptr) {
		PSECURITY_DESCRIPTOR sd = nullptr;
		REQUIRE(ERROR_SUCCESS == ::GetSecurityInfo(hKey, SE_REGISTRY_KEY, DACL_SECURITY_INFORMATION, nullptr, nullptr, nullptr, nullptr, &sd));
		wil::unique_hlocal_security_descriptor guard(sd);
		if (control) {
			DWORD revision;
			::GetSecurityDescriptorControl(sd, control, &revision);
		}
		PWSTR text = nullptr;
		REQUIRE(::ConvertSecurityDescriptorToStringSecurityDescriptor(sd, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &text, nullptr));
		CString result(text);
		::LocalFree(text);
		return result;
	}

	// a DACL as the permissions editor passes it to SetSecurity: the whole DACL, inherited ACEs included,
	// with an ACE added (or the inherited ACEs removed, if inheritance is turned off)
	wil::unique_hlocal_security_descriptor EditorDacl(CSecurityInformation& si, PCWSTR addAce, bool protect = false) {
		PSECURITY_DESCRIPTOR current = nullptr;
		REQUIRE(SUCCEEDED(si.GetSecurity(DACL_SECURITY_INFORMATION, &current, FALSE)));
		wil::unique_hlocal_security_descriptor guard(current);
		PWSTR text = nullptr;
		REQUIRE(::ConvertSecurityDescriptorToStringSecurityDescriptor(current, SDDL_REVISION_1, DACL_SECURITY_INFORMATION, &text, nullptr));
		CString sddl(text);
		::LocalFree(text);

		// "D:<flags>(ace)(ace)..."
		auto aces = sddl.Find(L'(');
		REQUIRE(aces > 0);
		CString flags = sddl.Mid(2, aces - 2);
		CString list = sddl.Mid(aces);
		if (protect) {
			flags += L"P";
			// keep the inherited ACEs as explicit ones, as the editor offers to
			list.Replace(L"ID;", L";");
		}
		sddl = L"D:" + flags + L"AR" + addAce + list;

		PSECURITY_DESCRIPTOR sd = nullptr;
		REQUIRE(::ConvertStringSecurityDescriptorToSecurityDescriptor(sddl, SDDL_REVISION_1, &sd, nullptr));
		return wil::unique_hlocal_security_descriptor(sd);
	}
}

TEST_CASE("Changing permissions keeps inheritance (#89)", "[security]") {
	ScratchKey scratch;
	scratch.CreateKey(L"Key\\Sub");
	auto key = Registry::OpenKey(scratch / L"Key", READ_CONTROL | WRITE_DAC | WRITE_OWNER | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE);
	REQUIRE(key);

	SECURITY_DESCRIPTOR_CONTROL control;
	auto before = GetDaclSddl(key.Get(), &control);
	// a new key under HKEY_CURRENT_USER\Software inherits its parent's permissions
	REQUIRE((control & SE_DACL_PROTECTED) == 0);
	REQUIRE(before.Find(L"ID;") > 0);
	{
		auto sub = Registry::OpenKey(scratch / L"Key\\Sub", READ_CONTROL);
		REQUIRE(sub);
		auto subBefore = GetDaclSddl(sub.Get(), &control);
		INFO("subkey before: " << ToUtf8(subBefore));
		REQUIRE((control & SE_DACL_PROTECTED) == 0);
	}

	CSecurityInformation si(key.Get(), scratch / L"Key", false);
	auto sd = EditorDacl(si, L"(A;CI;KR;;;BU)");
	REQUIRE(SUCCEEDED(si.SetSecurity(DACL_SECURITY_INFORMATION, sd.get())));

	auto after = GetDaclSddl(key.Get(), &control);
	INFO("before: " << ToUtf8(before) << "\nafter: " << ToUtf8(after));
	CHECK((control & SE_DACL_PROTECTED) == 0);
	CHECK((control & SE_DACL_AUTO_INHERITED) != 0);
	CHECK(after.Find(L"ID;") > 0);
	CHECK(after.Find(L"(A;CI;KR;;;BU)") > 0);

	// the new inheritable ACE reaches the existing subkey
	auto sub = Registry::OpenKey(scratch / L"Key\\Sub", READ_CONTROL);
	REQUIRE(sub);
	auto subDacl = GetDaclSddl(sub.Get());
	INFO("subkey: " << ToUtf8(subDacl));
	CHECK(subDacl.Find(L"(A;CIID;KR;;;BU)") > 0);
}

TEST_CASE("Turning inheritance off in the permissions editor protects the DACL", "[security]") {
	ScratchKey scratch;
	scratch.CreateKey(L"Key");
	auto key = Registry::OpenKey(scratch / L"Key", READ_CONTROL | WRITE_DAC | WRITE_OWNER | KEY_ENUMERATE_SUB_KEYS | KEY_QUERY_VALUE);
	REQUIRE(key);

	CSecurityInformation si(key.Get(), scratch / L"Key", false);
	auto sd = EditorDacl(si, L"", true);
	REQUIRE(SUCCEEDED(si.SetSecurity(DACL_SECURITY_INFORMATION | PROTECTED_DACL_SECURITY_INFORMATION, sd.get())));

	SECURITY_DESCRIPTOR_CONTROL control;
	auto after = GetDaclSddl(key.Get(), &control);
	INFO("after: " << ToUtf8(after));
	CHECK((control & SE_DACL_PROTECTED) != 0);
	CHECK(after.Find(L"ID;") < 0);
	// the former inherited ACEs are kept as explicit ones, so access doesn't change
	CHECK(after.Find(L"(A;") > 0);
}
