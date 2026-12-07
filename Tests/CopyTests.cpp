#include "pch.h"
#include <catch2/catch_test_macros.hpp>
#include "TestHelpers.h"
#include "Registry.h"
#include "KeyBackup.h"
#include "CopyKeyCommand.h"
#include "CopyValueCommand.h"

using namespace TestHelpers;

namespace {
	// number of backups (here, clones) this process currently keeps in the Registry
	DWORD RegistryBackupCount() {
		CRegKey key;
		if (ERROR_SUCCESS != key.Open(HKEY_CURRENT_USER, KeyBackup::GetProcessBackupPath(), KEY_READ))
			return 0;
		DWORD subkeys = 0;
		::RegQueryInfoKey(key, nullptr, nullptr, nullptr, &subkeys, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr);
		return subkeys;
	}

	void CreateSource(ScratchKey const& scratch, PCWSTR sub) {
		CString path(sub);
		scratch.SetString(path, L"v1", L"one");
		scratch.SetDword(path + L"\\Sub1\\Deep", L"n", 7);
		scratch.CreateKey(path + L"\\Sub2");
	}
}

TEST_CASE("Paste key into another key, undo and redo", "[copy]") {
	ScratchKey scratch;
	CreateSource(scratch, L"Source");
	scratch.CreateKey(L"Target");
	auto source = scratch.Dump(L"Source");

	CopyKeyCommand cmd(scratch.Path(), L"Source", scratch / L"Target");
	REQUIRE(cmd.Execute());
	CHECK(cmd.GetTargetName() == L"Source");
	CHECK(scratch.Dump(L"Target\\Source") == source);
	CHECK(scratch.Dump(L"Source") == source);

	// undo deletes the copy, not the source
	REQUIRE(cmd.Undo());
	CHECK_FALSE(scratch.Exists(L"Target\\Source"));
	CHECK(scratch.Dump(L"Source") == source);

	REQUIRE(cmd.Execute());
	CHECK(scratch.Dump(L"Target\\Source") == source);
}

TEST_CASE("Paste key next to itself makes a copy with a new name (#88)", "[copy]") {
	ScratchKey scratch;
	CreateSource(scratch, L"Parent\\Child");
	auto child = scratch.Dump(L"Parent\\Child");

	CopyKeyCommand first(scratch / L"Parent", L"Child", scratch / L"Parent");
	REQUIRE(first.Execute());
	CHECK(first.GetTargetName() == L"Copy Of Child");
	CHECK(scratch.Dump(L"Parent\\Copy Of Child") == child);

	CopyKeyCommand second(scratch / L"Parent", L"Child", scratch / L"Parent");
	REQUIRE(second.Execute());
	CHECK(second.GetTargetName() == L"Copy(2) Of Child");
	CHECK(scratch.Dump(L"Parent\\Copy(2) Of Child") == child);

	REQUIRE(second.Undo());
	REQUIRE(first.Undo());
	CHECK_FALSE(scratch.Exists(L"Parent\\Copy Of Child"));
	CHECK_FALSE(scratch.Exists(L"Parent\\Copy(2) Of Child"));
	CHECK(scratch.Dump(L"Parent\\Child") == child);
}

TEST_CASE("Paste key where a key of that name exists leaves the existing key alone", "[copy]") {
	ScratchKey scratch;
	CreateSource(scratch, L"Source\\Item");
	scratch.SetString(L"Target\\Item", L"keep", L"me");
	auto existing = scratch.Dump(L"Target\\Item");

	CopyKeyCommand cmd(scratch / L"Source", L"Item", scratch / L"Target");
	REQUIRE(cmd.Execute());
	CHECK(cmd.GetTargetName() == L"Copy Of Item");
	CHECK(scratch.Dump(L"Target\\Item") == existing);

	REQUIRE(cmd.Undo());
	CHECK(scratch.Dump(L"Target\\Item") == existing);
}

TEST_CASE("Paste key into itself copies it once (#87)", "[copy]") {
	ScratchKey scratch;
	CreateSource(scratch, L"Test");
	auto before = scratch.Dump();
	auto original = scratch.Dump(L"Test");
	auto backups = RegistryBackupCount();

	CopyKeyCommand cmd(scratch.Path(), L"Test", scratch / L"Test");
	REQUIRE(cmd.Execute());
	CHECK(cmd.GetTargetName() == L"Test");
	CHECK(scratch.Dump(L"Test\\Test") == original);
	CHECK_FALSE(scratch.Exists(L"Test\\Test\\Test"));
	// the clone is gone
	CHECK(RegistryBackupCount() == backups);

	REQUIRE(cmd.Undo());
	CHECK(scratch.Dump() == before);

	REQUIRE(cmd.Execute());
	CHECK(scratch.Dump(L"Test\\Test") == original);
}

TEST_CASE("Paste key into one of its subkeys copies it once", "[copy]") {
	ScratchKey scratch;
	CreateSource(scratch, L"Test");
	auto original = scratch.Dump(L"Test");

	CopyKeyCommand cmd(scratch.Path(), L"Test", scratch / L"Test\\Sub1\\Deep");
	REQUIRE(cmd.Execute());
	CHECK(scratch.Dump(L"Test\\Sub1\\Deep\\Test") == original);
	CHECK_FALSE(scratch.Exists(L"Test\\Sub1\\Deep\\Test\\Sub1\\Deep\\Test"));
}

TEST_CASE("Paste value into its own key makes a copy with a new name", "[copy]") {
	ScratchKey scratch;
	scratch.SetString(L"Key", L"v", L"data");
	auto before = scratch.Dump();

	CopyValueCommand first(scratch / L"Key", L"v", scratch / L"Key");
	REQUIRE(first.Execute());
	CopyValueCommand second(scratch / L"Key", L"v", scratch / L"Key");
	REQUIRE(second.Execute());

	CRegKey key;
	REQUIRE(ERROR_SUCCESS == key.Open(HKEY_CURRENT_USER, (scratch / L"Key").Mid(CString(L"HKEY_CURRENT_USER\\").GetLength()), KEY_READ));
	WCHAR text[32];
	ULONG chars = _countof(text);
	CHECK(ERROR_SUCCESS == key.QueryStringValue(L"Copy Of v", text, &chars));
	chars = _countof(text);
	CHECK(ERROR_SUCCESS == key.QueryStringValue(L"Copy(2) Of v", text, &chars));

	REQUIRE(second.Undo());
	REQUIRE(first.Undo());
	CHECK(scratch.Dump() == before);
}

TEST_CASE("IsKeyInTree and IsSameKey", "[copy]") {
	ScratchKey scratch;
	scratch.CreateKey(L"Key\\Sub");
	scratch.CreateKey(L"Key2");

	CHECK(Registry::IsSameKey(scratch / L"Key", scratch / L"Key"));
	// other spellings of the same key
	CHECK(Registry::IsSameKey(scratch / L"Key", (scratch / L"Key").MakeLower()));
	CHECK(Registry::IsSameKey(L"HKCU\\" + (scratch / L"Key").Mid(CString(L"HKEY_CURRENT_USER\\").GetLength()), scratch / L"Key"));
	CHECK_FALSE(Registry::IsSameKey(scratch / L"Key\\Sub", scratch / L"Key"));

	CHECK(Registry::IsKeyInTree(scratch / L"Key", scratch / L"Key"));
	CHECK(Registry::IsKeyInTree(scratch / L"Key\\Sub", scratch / L"Key"));
	CHECK_FALSE(Registry::IsKeyInTree(scratch / L"Key", scratch / L"Key\\Sub"));
	// a name that starts like the root's is not under it
	CHECK_FALSE(Registry::IsKeyInTree(scratch / L"Key2", scratch / L"Key"));
}
