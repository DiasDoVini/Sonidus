#pragma once

#include <juce_core/juce_core.h>

namespace sonidus
{
/** juce::String (const char*) assumes ASCII; the Portuguese translations in I18n.cpp (and a few symbols) contain accents, so literals with non-ASCII text go through this:
    "Música"_u. Sources are compiled with /utf-8, so the literal bytes are UTF-8. */
inline juce::String operator""_u (const char* text, size_t length)
{
    return juce::String::fromUTF8 (text, (int) length);
}
} // namespace sonidus
