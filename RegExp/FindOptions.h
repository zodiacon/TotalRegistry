#pragma once

enum class FindOptions {
	None = 0,
	SearchKeys = 1,
	SearchValues = 2,
	SearchData = 4,
	SearchRealRegistry = 8,
	SearchStdRegistry = 16,
	MatchCase = 0x20,
	MatchWholeWords = 0x40,
	SearchSelected = 0x80,
	SkipDuplicates = 0x100,	// Options / Skip Duplicate Keys in Searches, not saved with the other options
};
DEFINE_ENUM_FLAG_OPERATORS(FindOptions);
