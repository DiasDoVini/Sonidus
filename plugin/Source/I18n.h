#pragma once

#include "Utf8.h"

namespace sonidus
{
/** UI translations. English is the default language; Brazilian Portuguese is optional.

    Source text is written in English: `tr ("Open folder")`. When the language is pt-BR the string is looked up in the
    table in I18n.cpp (English -> Portuguese); anything missing falls back to the English text.

    The language comes from, in order: the SONIDUS_LANG environment variable ("en" or "pt-BR"), then the file
    `language.txt` in the Sonidus data folder (written by the Settings menu), then English. It is read once, when the
    first string is translated, so a change made in the Settings menu applies after restarting Sonidus. The engine is
    started with the same SONIDUS_LANG, so its messages follow the UI language. */
enum class Language { english, portugueseBrazil };

Language currentLanguage();

/** Saves the choice (language.txt) for the next start. */
void saveLanguage (Language);

/** Translates an English UI string (UTF-8) to the current language. */
juce::String tr (const char* english);
} // namespace sonidus
