#pragma once

namespace fez {
// Matches the bank directory in tools/languages.py. Only the two-letter
// code is persisted, so a different set of installed languages is safe.
inline constexpr const char* Languages[]={"en","ru","fr","it","de","es","pt","ja","ko","zh"};
inline constexpr unsigned LanguageCount=sizeof(Languages)/sizeof(*Languages);
enum class Setting { Language, Scale, Original, ShortOriginal, Front, Back, Text, RedOn, RedOff, Count };
}
