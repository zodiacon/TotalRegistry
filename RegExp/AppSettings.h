#pragma once

#include <Settings.h>
#include "FindOptions.h"
#include "WTLHelper.h"

// Options / Theme
enum class AppTheme {
	Light, Dark, System
};

struct AppSettings : Settings {
	BEGIN_SETTINGS(AppSettings)
		SETTING(MainWindowPlacement, WINDOWPLACEMENT{}, SettingType::Binary);
		SETTING(Font, LOGFONT{}, SettingType::Binary);
		SETTING(ShowExtraHives, 0, SettingType::Bool);
		SETTING(ShowKeysInList, 0, SettingType::Bool);
		SETTING_STRING(LastKey, L"");
		SETTING(AlwaysOnTop, 0, SettingType::Bool);
		SETTING(ViewAddressBar, 1, SettingType::Bool);
		SETTING(ViewToolBar, 1, SettingType::Bool);
		SETTING(ViewStatusBar, 1, SettingType::Bool);
		SETTING(ReadOnly, 0, SettingType::Bool);
		SETTING(ReplaceRegEdit, 0, SettingType::Bool);
		// an AppTheme value (was a Bool: 0 light, 1 dark)
		SETTING(DarkMode, (int)AppTheme::System, SettingType::Int32);
		SETTING(SingleInstance, 0, SettingType::Bool);
		SETTING(AutoRefresh, 0, SettingType::Bool);
		SETTING(DecimalNumbers, 0, SettingType::Bool);
		SETTING(SkipDuplicateKeys, 0, SettingType::Bool);
		SETTING(Find, FindOptions::SearchKeys | FindOptions::SearchValues | FindOptions::SearchData | FindOptions::SearchStdRegistry | FindOptions::SearchSelected, SettingType::Int32);
	END_SETTINGS

	DEF_SETTING(ShowExtraHives, int)
	DEF_SETTING(AlwaysOnTop, int)
	DEF_SETTING(ShowKeysInList, int)
	DEF_SETTING(ReadOnly, int)
	DEF_SETTING(MainWindowPlacement, WINDOWPLACEMENT)
	DEF_SETTING(Font, LOGFONT)
	DEF_SETTING(Find, FindOptions)
	DEF_SETTING(ReplaceRegEdit, int)
	DEF_SETTING(DarkMode, int)

	// whether the theme in the settings is dark now
	bool IsDarkTheme() const {
		auto theme = (AppTheme)DarkMode();
		return theme == AppTheme::Dark || (theme == AppTheme::System && WTLHelper::IsSystemInDarkMode());
	}
	DEF_SETTING(SingleInstance, int)
	DEF_SETTING(AutoRefresh, int)
	DEF_SETTING(DecimalNumbers, int)
	DEF_SETTING(SkipDuplicateKeys, int)

	// the Find options, with Options / Skip Duplicate Keys in Searches
	FindOptions SearchOptions() {
		auto options = Find();
		if (SkipDuplicateKeys())
			options |= FindOptions::SkipDuplicates;
		return options;
	}
	DEF_SETTING(ViewAddressBar, int)
	DEF_SETTING(ViewToolBar, int)
	DEF_SETTING(ViewStatusBar, int)
	DEF_SETTING_MULTI(Bookmarks)
	DEF_SETTING_STRING(LastKey)
};
