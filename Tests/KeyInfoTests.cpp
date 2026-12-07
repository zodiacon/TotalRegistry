#include "pch.h"
#include <catch2/catch_test_macros.hpp>
#include "TestHelpers.h"
#include "Registry.h"
#include "Helpers.h"

using namespace TestHelpers;

namespace {
	CString UserKernelPath() {
		return L"\\REGISTRY\\USER\\" + Helpers::GetCurrentUserSid();
	}
}

TEST_CASE("Key info of a regular key", "[keyinfo]") {
	ScratchKey scratch;
	scratch.SetString(L"Key", L"a", L"1");
	scratch.SetString(L"Key", L"b", L"2");
	scratch.CreateKey(L"Key\\Sub");

	KeyInfo info;
	REQUIRE(Registry::GetKeyInfo(scratch / L"Key", info));
	CHECK(info.KernelPath.CompareNoCase(UserKernelPath() + (scratch / L"Key").Mid(17)) == 0);
	CHECK(info.SubKeys == 1);
	CHECK(info.Values == 2);
	CHECK_FALSE(info.Volatile);
	CHECK_FALSE(info.IsLink);
	CHECK(info.Class.IsEmpty());
	CHECK_FALSE(info.Owner.IsEmpty());
	CHECK(info.HiveKey.CompareNoCase(UserKernelPath()) == 0);
	CHECK(info.HiveFile.Right(10).CompareNoCase(L"NTUSER.DAT") == 0);
	CHECK_FALSE(info.IsHiveRoot);

	FILETIME now;
	::GetSystemTimeAsFileTime(&now);
	auto age = ULARGE_INTEGER{ now.dwLowDateTime, now.dwHighDateTime }.QuadPart - ULARGE_INTEGER{ info.LastWrite.dwLowDateTime, info.LastWrite.dwHighDateTime }.QuadPart;
	CHECK(age < 60ULL * 10000000);	// written within the last minute
}

TEST_CASE("Key info: class name, volatile and link keys", "[keyinfo]") {
	ScratchKey scratch;
	auto sub = scratch.Path().Mid(18);

	SECTION("class name") {
		CRegKey key;
		WCHAR className[] = L"MyClass";
		REQUIRE(ERROR_SUCCESS == key.Create(HKEY_CURRENT_USER, sub + L"\\Classy", className));
		KeyInfo info;
		REQUIRE(Registry::GetKeyInfo(scratch / L"Classy", info));
		CHECK(info.Class == L"MyClass");
	}

	SECTION("volatile") {
		CRegKey key;
		REQUIRE(ERROR_SUCCESS == key.Create(HKEY_CURRENT_USER, sub + L"\\Volatile", REG_NONE, REG_OPTION_VOLATILE));
		KeyInfo info;
		REQUIRE(Registry::GetKeyInfo(scratch / L"Volatile", info));
		CHECK(info.Volatile);
	}

	SECTION("a link describes itself, not its target") {
		scratch.SetString(L"Target", L"t", L"x");
		auto parent = Registry::OpenKey(scratch.Path(), KEY_ALL_ACCESS);
		auto target = Registry::StdPathToKernelPath(scratch / L"Target");
		REQUIRE(ERROR_SUCCESS == Registry::CreateLinkKey(parent, L"Link", target));

		KeyInfo info;
		bool ok = Registry::GetKeyInfo(scratch / L"Link", info);
		Registry::DeleteLinkKey(parent, L"Link");
		REQUIRE(ok);
		CHECK(info.IsLink);
		CHECK(info.LinkTarget == target);
		CHECK(info.KernelPath.Right(5) == L"\\Link");
		CHECK(info.Values == 1);		// SymbolicLinkValue, not the target's value
	}
}

TEST_CASE("Key info of special keys", "[keyinfo]") {
	KeyInfo info;

	SECTION("an HKEY_CLASSES_ROOT key shows where it really is") {
		REQUIRE(Registry::GetKeyInfo(L"HKEY_CLASSES_ROOT\\.txt", info));
		CHECK(info.KernelPath.Left(10).CompareNoCase(L"\\REGISTRY\\") == 0);
	}

	SECTION("a hive root") {
		REQUIRE(Registry::GetKeyInfo(L"HKEY_CURRENT_USER", info));
		CHECK(info.KernelPath.CompareNoCase(UserKernelPath()) == 0);
		CHECK(info.IsHiveRoot);
		CHECK(info.HiveFile.Right(10).CompareNoCase(L"NTUSER.DAT") == 0);
	}

	SECTION("a hive kept only in memory has no file") {
		REQUIRE(Registry::GetKeyInfo(L"HKEY_LOCAL_MACHINE\\HARDWARE\\DESCRIPTION", info));
		CHECK(info.HiveKey.CompareNoCase(L"\\REGISTRY\\MACHINE\\HARDWARE") == 0);
		CHECK(info.HiveFile.IsEmpty());
	}

	SECTION("a missing key") {
		CHECK_FALSE(Registry::GetKeyInfo(L"HKEY_CURRENT_USER\\Software\\TotalRegistryTests-NoSuchKey", info));
	}
}

TEST_CASE("The same key under HKEY_USERS or HKEY_LOCAL_MACHINE", "[keyinfo]") {
	auto sid = Helpers::GetCurrentUserSid();
	REQUIRE_FALSE(sid.IsEmpty());
	auto same = [](CString const& path) {
		KeyInfo info;
		REQUIRE(Registry::GetKeyInfo(path, info));
		return Registry::GetSameKeyPath(path, info.KernelPath);
	};

	SECTION("HKEY_CURRENT_USER is the user's key in HKEY_USERS") {
		CHECK(same(L"HKEY_CURRENT_USER") == L"HKEY_USERS\\" + sid);
		CHECK(same(L"HKEY_CURRENT_USER\\Software") == L"HKEY_USERS\\" + sid + L"\\Software");
		ScratchKey scratch;
		CHECK(same(scratch.Path()) == L"HKEY_USERS\\" + sid + scratch.Path().Mid(17));
	}
	SECTION("its Software\\Classes is a link (to the user's classes hive), in the user's key") {
		CHECK(same(L"HKEY_CURRENT_USER\\Software\\Classes").CompareNoCase(L"HKEY_USERS\\" + sid + L"\\Software\\Classes") == 0);
	}
	SECTION("a key of HKEY_CLASSES_ROOT comes from HKEY_LOCAL_MACHINE or the user's classes") {
		auto path = same(L"HKEY_CLASSES_ROOT\\CLSID");
		INFO(ToUtf8(path));
		CHECK((path.CompareNoCase(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Classes\\CLSID") == 0
			|| path.CompareNoCase(L"HKEY_USERS\\" + sid + L"_Classes\\CLSID") == 0));
	}
	SECTION("HKEY_CURRENT_CONFIG is the current hardware profile under HKEY_LOCAL_MACHINE") {
		auto path = same(L"HKEY_CURRENT_CONFIG\\System");
		INFO(ToUtf8(path));
		CHECK(path.Left(37).CompareNoCase(L"HKEY_LOCAL_MACHINE\\SYSTEM\\ControlSet0") == 0);
		CHECK(path.Find(L"\\Hardware Profiles\\") > 0);
		CHECK(path.Right(7) == L"\\System");
	}
	SECTION("nothing for keys that are where their path says") {
		CHECK(same(L"HKEY_LOCAL_MACHINE\\SOFTWARE").IsEmpty());
		CHECK(same(L"HKEY_USERS\\" + sid).IsEmpty());
		CHECK(same(L"HKEY_USERS\\.DEFAULT").IsEmpty());
	}
	SECTION("nothing for the real Registry's paths or without a kernel path") {
		CHECK(Registry::GetSameKeyPath(L"\\REGISTRY\\MACHINE\\SOFTWARE", L"\\REGISTRY\\MACHINE\\SOFTWARE").IsEmpty());
		CHECK(Registry::GetSameKeyPath(L"HKEY_CURRENT_USER", L"").IsEmpty());
		CHECK(Registry::GetSameKeyPath(L"HKEY_CURRENT_USER", L"\\REGISTRY\\USERS_NOT").IsEmpty());
	}
}

TEST_CASE("Root keys that show other keys are described", "[keyinfo]") {
	CHECK(Registry::DescribeRootKey(L"HKEY_CURRENT_USER", L"S-1-5-21-1").Find(L"HKEY_USERS\\S-1-5-21-1 ") > 0);
	CHECK(Registry::DescribeRootKey(L"HKEY_CURRENT_USER", L"S-1-5-21-1").Find(L"HKEY_USERS\\S-1-5-21-1_Classes") > 0);
	CHECK(Registry::DescribeRootKey(L"HKEY_CLASSES_ROOT", L"").Find(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Classes") > 0);
	CHECK(Registry::DescribeRootKey(L"HKEY_CURRENT_CONFIG", L"").Find(L"Hardware Profiles") > 0);
	CHECK(Registry::DescribeRootKey(L"HKEY_LOCAL_MACHINE", L"").IsEmpty());
	CHECK(Registry::DescribeRootKey(L"HKEY_USERS", L"").IsEmpty());
}
