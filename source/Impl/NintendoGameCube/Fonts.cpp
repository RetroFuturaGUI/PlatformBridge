// The console has no installed fonts. A program brings its own
#include "Fonts.hpp"

void PlatformBridge::Fonts::setFontsInformation()
{
    _fontProperties.clear();
    _fallbackFonts.clear();
}

const std::vector<std::pair<uint32_t, uint32_t>>& PlatformBridge::Fonts::GetUnicodeRanges(const FontProperty&)
{
    static const std::vector<std::pair<uint32_t, uint32_t>> none {};
    return none;
}