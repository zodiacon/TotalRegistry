#include "pch.h"
#include <catch2/catch_test_macros.hpp>
#include "TestHelpers.h"
#include "CommandLine.h"
#include "LocationManager.h"

using namespace TestHelpers;

TEST_CASE("Command line: TotalReg with a key", "[cmdline]") {
	CHECK(CommandLine::Parse(L"").StartKey.IsEmpty());

	auto args = CommandLine::Parse(L"HKEY_CURRENT_USER\\Software\\My App");
	CHECK(args.StartKey == L"HKEY_CURRENT_USER\\Software\\My App");
	CHECK_FALSE(args.AsRegEdit);
	CHECK(args.ImportFile.IsEmpty());

	CHECK(CommandLine::Parse(L"\"HKLM\\SOFTWARE\\Some Key\"").StartKey == L"HKLM\\SOFTWARE\\Some Key");
	// a key named like a file is still a key
	CHECK(CommandLine::Parse(L"HKEY_CLASSES_ROOT\\.reg").StartKey == L"HKEY_CLASSES_ROOT\\.reg");
}

TEST_CASE("Command line: TotalReg with a .reg file", "[cmdline]") {
	TempDir dir;
	auto file = dir / L"some file.reg";
	WriteUnicodeFile(file, L"Windows Registry Editor Version 5.00\r\n");

	auto args = CommandLine::Parse(L"\"" + file + L"\"");
	CHECK(args.ImportFile == file);
	CHECK(args.StartKey.IsEmpty());
}

TEST_CASE("Command line: TotalReg /s imports silently", "[cmdline]") {
	auto args = CommandLine::Parse(L"/s \"C:\\My Files\\settings.reg\"");
	CHECK(args.Silent);
	CHECK(args.ImportFile == L"C:\\My Files\\settings.reg");
	CHECK(args.StartKey.IsEmpty());
	CHECK_FALSE(args.AsRegEdit);

	args = CommandLine::Parse(L"-S settings.reg");
	CHECK(args.Silent);
	CHECK(args.ImportFile == L"settings.reg");

	args = CommandLine::Parse(L"/s");
	CHECK(args.Silent);
	CHECK(args.ImportFile.IsEmpty());
}

TEST_CASE("Command line: started in place of RegEdit", "[cmdline]") {
	auto args = CommandLine::Parse(L"\"C:\\Windows\\regedit.exe\"");
	CHECK(args.AsRegEdit);
	CHECK(args.StartKey.IsEmpty());
	CHECK(args.ImportFile.IsEmpty());
	CHECK_FALSE(args.Silent);

	// double-clicking a .reg file
	args = CommandLine::Parse(L"\"C:\\Windows\\regedit.exe\" \"C:\\My Files\\settings.reg\"");
	CHECK(args.AsRegEdit);
	CHECK(args.ImportFile == L"C:\\My Files\\settings.reg");
	CHECK_FALSE(args.Silent);

	args = CommandLine::Parse(L"C:\\Windows\\REGEDIT.EXE /s C:\\temp\\a.reg");
	CHECK(args.AsRegEdit);
	CHECK(args.Silent);
	CHECK(args.ImportFile == L"C:\\temp\\a.reg");
	CHECK(args.Unsupported.IsEmpty());

	args = CommandLine::Parse(L"regedit -m");
	CHECK(args.AsRegEdit);
	CHECK(args.Unsupported.IsEmpty());

	// an export names a file that must not be imported
	args = CommandLine::Parse(L"C:\\Windows\\regedit.exe /e C:\\temp\\out.reg HKEY_CURRENT_USER\\Software");
	CHECK(args.Unsupported == L"/e");
	CHECK(args.ImportFile.IsEmpty());
}

TEST_CASE("Command line: RegEdit's last key", "[cmdline]") {
	CHECK(CommandLine::FromRegEditPath(L"Computer\\HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft") == L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft");
	// "Computer" is localized
	CHECK(CommandLine::FromRegEditPath(L"Ordinateur\\HKEY_CURRENT_USER\\Software") == L"HKEY_CURRENT_USER\\Software");
	CHECK(CommandLine::FromRegEditPath(L"HKEY_CURRENT_USER\\Software") == L"HKEY_CURRENT_USER\\Software");
	CHECK(CommandLine::FromRegEditPath(L"HKLM\\SOFTWARE") == L"HKLM\\SOFTWARE");
	CHECK(CommandLine::FromRegEditPath(L"Computer\\HKEY_USERS") == L"HKEY_USERS");
	CHECK(CommandLine::FromRegEditPath(L"Computer").IsEmpty());
	CHECK(CommandLine::FromRegEditPath(L"").IsEmpty());
	CHECK(CommandLine::FromRegEditPath(L"Computer\\Something\\Else").IsEmpty());

	CHECK(CommandLine::ToRegEditPath(L"HKEY_CURRENT_USER\\Software") == L"Computer\\HKEY_CURRENT_USER\\Software");
	CHECK(CommandLine::ToRegEditPath(L"\\REGISTRY\\MACHINE").IsEmpty());
	CHECK(CommandLine::ToRegEditPath(L"\\\\SERVER\\HKEY_LOCAL_MACHINE").IsEmpty());
	CHECK(CommandLine::FromRegEditPath(CommandLine::ToRegEditPath(L"HKEY_CLASSES_ROOT\\.txt")) == L"HKEY_CLASSES_ROOT\\.txt");
}

TEST_CASE("RegEdit favorites are imported as locations", "[cmdline]") {
	ScratchKey scratch;
	scratch.CreateKey(L"Favorites");
	scratch.SetString(L"Favorites", L"Services", L"Computer\\HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services");
	scratch.SetString(L"Favorites", L"My/App", L"Computer\\HKEY_CURRENT_USER\\Software\\My App");
	scratch.SetString(L"Favorites", L"Already There", L"Computer\\HKEY_CURRENT_USER\\Software");
	scratch.SetString(L"Favorites", L"Not A Key", L"Computer\\Nowhere");
	scratch.SetDword(L"Favorites", L"Not A String", 1);

	CRegKey key;
	REQUIRE(ERROR_SUCCESS == key.Open(HKEY_CURRENT_USER, scratch.Path().Mid(18) + L"\\Favorites", KEY_QUERY_VALUE));

	LocationManager locations;
	locations.Add(L"Software (Current User)", L"hkey_current_user\\software");
	CHECK(locations.ImportRegEditFavorites(key) == 2);
	CHECK(locations.GetCount() == 3);
	CHECK(locations.GetPathByName(L"RegEdit Favorites/Services") == L"HKEY_LOCAL_MACHINE\\SYSTEM\\CurrentControlSet\\Services");
	// a slash would start a submenu
	CHECK(locations.GetPathByName(L"RegEdit Favorites/My-App") == L"HKEY_CURRENT_USER\\Software\\My App");

	// importing again adds nothing
	CHECK(locations.ImportRegEditFavorites(key) == 0);
	CHECK(locations.GetCount() == 3);
}
