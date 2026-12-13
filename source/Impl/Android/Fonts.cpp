// Android's own font list (fonts.xml) names, with the faces of a collection it takes and the chain it falls
// back on for what a font lacks (CJK, emoji), then the other files in /system/fonts. There is no Fontconfig, so a family's
// name comes from its file's (Roboto-Bold.ttf, NotoSansCJK-Regular.ttc, with the region for a CJK face: Noto Sans CJK JP), and
// the characters a face has from its own cmap table, read here
#include "Fonts.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <map>
#include <regex>
#include <set>
#include <string_view>

namespace
{
    const std::filesystem::path systemFonts { "/system/fonts" };

    /// @brief A family name from a file name's first part, a space before each word: NotoSansCJK -> Noto Sans CJK
    std::string familyOf(std::string_view stem)
    {
        const std::string_view base { stem.substr(0, stem.find('-')) };
        std::string family {};

        for(std::size_t index { 0 }; index < base.size(); ++index)
        {
            const bool startsWord { 0 < index && std::isupper(static_cast<unsigned char>(base[index])) && std::islower(static_cast<unsigned char>(base[index - 1])) };

            if(startsWord)
                family += ' ';

            family += base[index];
        }

        return family;
    }

    /// @brief The style part of a file name: Roboto-BoldItalic -> BoldItalic, Regular without one
    std::string styleOf(std::string_view stem)
    {
        const std::size_t dash { stem.find('-') };

        if(std::string_view::npos == dash)
            return "Regular";

        return std::string { stem.substr(dash + 1) };
    }

    PlatformBridge::Fonts::Weight weightOf(std::string_view style)
    {
        using Weight = PlatformBridge::Fonts::Weight;

        //The longer names first, so ExtraBold isn't taken for Bold
        constexpr std::array<std::pair<std::string_view, Weight>, 10> names
        {{
            { "ExtraLight", Weight::ExtraLight },
            { "ExtraBold", Weight::ExtraBold },
            { "SemiBold", Weight::SemiBold },
            { "Thin", Weight::Thin },
            { "Light", Weight::Light },
            { "Medium", Weight::Medium },
            { "Bold", Weight::Bold },
            { "Black", Weight::Black },
            { "Heavy", Weight::Black },
            { "Regular", Weight::Normal }
        }};

        for(const auto& [name, weight] : names)
        {
            if(std::string_view::npos != style.find(name))
                return weight;
        }

        return Weight::Normal;
    }

    uint32_t readU16(const std::vector<uint8_t>& data, const std::size_t at)
    {
        if(data.size() < at + 2)
            return 0;

        return (static_cast<uint32_t>(data[at]) << 8) | data[at + 1];
    }

    uint32_t readU32(const std::vector<uint8_t>& data, const std::size_t at)
    {
        if(data.size() < at + 4)
            return 0;

        return (readU16(data, at) << 16) | readU16(data, at + 2);
    }

    /// @brief Where a face's table directory starts. Te file's start, or for a collection (.ttc) the face's own offset
    std::size_t faceOffset(const std::vector<uint8_t>& data, const uint32_t faceIndex)
    {
        constexpr uint32_t collectionTag { 0x74746366 }; //'ttcf'

        if(collectionTag != readU32(data, 0))
            return 0;

        if(faceIndex >= readU32(data, 8))
            return 0;

        return readU32(data, 12 + 4 * static_cast<std::size_t>(faceIndex));
    }

    /// @brief The ranges of characters a cmap subtable of format 4 (the Basic Multilingual Plane) or 12 (all of Unicode) maps
    std::vector<std::pair<uint32_t, uint32_t>> readSubtable(const std::vector<uint8_t>& data, const std::size_t at)
    {
        std::vector<std::pair<uint32_t, uint32_t>> ranges {};
        const uint32_t format { readU16(data, at) };

        if(12 == format)
        {
            const uint32_t groups { readU32(data, at + 12) };

            for(uint32_t group { 0 }; group < groups; ++group)
            {
                const std::size_t entry { at + 16 + 12 * static_cast<std::size_t>(group) };
                ranges.emplace_back(readU32(data, entry), readU32(data, entry + 4));
            }

            return ranges;
        }

        if(4 != format)
            return ranges;

        const uint32_t segments { readU16(data, at + 6) / 2 };
        const std::size_t
            ends { at + 14 },
            starts { ends + 2 * static_cast<std::size_t>(segments) + 2 };

        for(uint32_t segment { 0 }; segment < segments; ++segment)
        {
            const uint32_t
                start { readU16(data, starts + 2 * static_cast<std::size_t>(segment)) },
                end { readU16(data, ends + 2 * static_cast<std::size_t>(segment)) };

            if(0xFFFF == start)
                continue;

            ranges.emplace_back(start, end);
        }

        return ranges;
    }

    /// @brief The characters a face maps, from its best cmap subtable: Unicode's full repertoire if it has one, else the BMP
    std::vector<std::pair<uint32_t, uint32_t>> readCoverage(const std::filesystem::path& path, const uint32_t faceIndex)
    {
        std::ifstream file { path, std::ios::binary };

        if(!file)
            return {};

        //Only the pieces it needs. A collection's header, the face's table directory and its cmap table, a few kilobytes of
        //a file that can hold tens of megabytes (the CJK collection), so asking a font doesn't hold up the app
        const auto readBytes { [&file](const std::size_t offset, const std::size_t count)
        {
            std::vector<uint8_t> bytes(count);
            file.clear();
            file.seekg(static_cast<std::streamoff>(offset));
            file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(count));
            bytes.resize(static_cast<std::size_t>(std::max<std::streamsize>(file.gcount(), 0)));
            return bytes;
        } };

        const std::vector<uint8_t> header { readBytes(0, 12 + 4 * (static_cast<std::size_t>(faceIndex) + 1)) };
        const std::size_t face { faceOffset(header, faceIndex) };
        const std::vector<uint8_t> offsetTable { readBytes(face, 12) };
        const uint32_t tableCount { readU16(offsetTable, 4) };
        const std::vector<uint8_t> directory { readBytes(face + 12, 16 * static_cast<std::size_t>(tableCount)) };
        constexpr uint32_t cmapTag { 0x636D6170 }; //'cmap'
        std::size_t
            cmapOffset { 0 },
            cmapLength { 0 };

        for(uint32_t table { 0 }; table < tableCount; ++table)
        {
            const std::size_t record { 16 * static_cast<std::size_t>(table) };

            if(cmapTag != readU32(directory, record))
                continue;

            cmapOffset = readU32(directory, record + 8);
            cmapLength = readU32(directory, record + 12);
        }

        if(0 == cmapOffset || 0 == cmapLength)
            return {};

        //From here on the offsets are within the cmap table
        const std::vector<uint8_t> data { readBytes(cmapOffset, cmapLength) };
        constexpr std::size_t cmap { 0 };

        std::size_t
            fullSubtable { 0 },
            bmpSubtable { 0 };
        const uint32_t subtableCount { readU16(data, cmap + 2) };

        for(uint32_t subtable { 0 }; subtable < subtableCount; ++subtable)
        {
            const std::size_t record { cmap + 4 + 8 * static_cast<std::size_t>(subtable) };
            const uint32_t
                platform { readU16(data, record) },
                encoding { readU16(data, record + 2) };
            const std::size_t offset { cmap + readU32(data, record + 4) };

            //Unicode's own platform (0), or Windows (3) with UCS-4 (10) or the BMP (1)
            if((3 == platform && 10 == encoding) || (0 == platform && (4 == encoding || 6 == encoding)))
                fullSubtable = offset;
            else if((3 == platform && 1 == encoding) || (0 == platform && 3 >= encoding))
                bmpSubtable = offset;
        }

        const std::size_t chosen { 0 != fullSubtable ? fullSubtable : bmpSubtable };

        if(0 == chosen)
            return {};

        std::vector<std::pair<uint32_t, uint32_t>> ranges { readSubtable(data, chosen) };
        std::ranges::sort(ranges);
        return ranges;
    }
}

namespace
{
    /// @brief An element's attributes: weight="400" index="2" ...
    std::map<std::string, std::string> attributesOf(const std::string& text)
    {
        static const std::regex attribute { R"re((\w+)\s*=\s*"([^"]*)")re" };
        std::map<std::string, std::string> attributes {};

        for(std::sregex_iterator match { text.begin(), text.end(), attribute }; std::sregex_iterator {} != match; ++match)
            attributes[(*match)[1].str()] = (*match)[2].str();

        return attributes;
    }

    /// @brief An element's attribute or fallback
    std::string attributeOr(const std::map<std::string, std::string>& attributes, const std::string& name, const std::string& fallback)
    {
        const auto found { attributes.find(name) };

        if(attributes.end() == found)
            return fallback;

        return found->second;
    }

    /// @brief The region a CJK collection's face is for, as its family names say it: Noto Sans CJK JP for Japanese
    std::string_view cjkRegionOf(std::string_view language)
    {
        if(language.starts_with("ja"))
            return "JP";

        if(language.starts_with("ko"))
            return "KR";

        if(language.starts_with("zh-Hans"))
            return "SC";

        if(language.starts_with("zh-Hant-HK") || language.starts_with("zh-HK"))
            return "HK";

        if(language.starts_with("zh-Hant"))
            return "TC";

        return {};
    }

    /// @brief The list Android draws its own text with: font_fallback.xml from Android 15, fonts.xml before
    std::string readFontList()
    {
        for(const char* file : { "/system/etc/font_fallback.xml", "/system/etc/fonts.xml" })
        {
            std::ifstream list { file };

            if(list)
                return std::string { std::istreambuf_iterator<char> { list }, std::istreambuf_iterator<char> {} };
        }

        return {};
    }
}

void PlatformBridge::Fonts::setFontsInformation()
{
    _fontProperties.clear();
    _fallbackFonts.clear();

    {
        const std::lock_guard lock { _unicodeRangesMutex };
        _unicodeRanges.clear();
    }

    //Android's own list: its named families (sans-serif is Roboto), then the families it falls back to for what those lack, in
    //the order it tries them, with the face of a collection each takes (the CJK one holds Japanese, Korean and Chinese)
    const std::string list { readFontList() };
    static const std::regex familyElement { R"re(<family\b([^>]*)>([\s\S]*?)</family>)re" };
    static const std::regex fontElement { R"re(<font\b([^>]*)>\s*([^<\s]+))re" };
    std::set<std::pair<std::string, uint32_t>> listed {};

    for(std::sregex_iterator family { list.begin(), list.end(), familyElement }; std::sregex_iterator {} != family; ++family)
    {
        const std::map<std::string, std::string> familyAttributes { attributesOf((*family)[1].str()) };

        //A family Android leaves out itself, such as the emoji font replaced by a newer one
        if("true" == attributeOr(familyAttributes, "ignore", {}))
            continue;

        const std::string
            familyName { attributeOr(familyAttributes, "name", {}) },
            language { attributeOr(familyAttributes, "lang", {}) },
            body { (*family)[2].str() };
        bool hasFallbackFont { false };

        for(std::sregex_iterator font { body.begin(), body.end(), fontElement }; std::sregex_iterator {} != font; ++font)
        {
            const std::map<std::string, std::string> fontAttributes { attributesOf((*font)[1].str()) };

            //The serif forms of a sans-serif family's fallback
            if(fontAttributes.contains("fallbackFor"))
                continue;

            const std::filesystem::path path { systemFonts / (*font)[2].str() };
            const std::string stem { path.stem().string() };
            const uint32_t faceIndex { static_cast<uint32_t>(std::stoul(attributeOr(fontAttributes, "index", "0"))) };
            const int32_t weight { std::stoi(attributeOr(fontAttributes, "weight", "400")) };
            const bool isItalic { "italic" == attributeOr(fontAttributes, "style", {}) };
            const std::string_view region { std::string_view::npos != stem.find("CJK") ? cjkRegionOf(language) : std::string_view {} };
            std::string name { familyOf(stem) };

            if(!region.empty())
                name += " " + std::string { region };

            const FontProperty property
            {
                ._Name = name,
                ._Path = path.string(),
                ._Style = styleOf(stem),
                ._Weight = static_cast<Weight>(weight),
                ._Slant = isItalic ? Slant::Italic : Slant::Roman,
                ._FaceIndex = faceIndex
            };

            //A face once, though the list names a variable font once per weight. A named family can be asked for by its name too. sans-serif, serif, monospace
            if(listed.insert({ property._Path, faceIndex }).second)
            {
                _fontProperties.push_back(property);

                if(!familyName.empty() && familyName != property._Name)
                    _fontProperties.push_back(FontProperty { familyName, property._Path, property._Style, property._Weight, property._Slant, property._FaceIndex });
            }

            //Each family Android falls back to adds its regular face to the chain, in the list's order
            if(familyName.empty() && !hasFallbackFont && !isItalic)
            {
                _fallbackFonts.push_back(property);
                hasFallbackFont = true;
            }
        }
    }

    //The files the list doesn't name, by their file names
    std::error_code error {};

    for(const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator { systemFonts, error })
    {
        const std::filesystem::path& path { entry.path() };
        const std::string extension { path.extension().string() };

        if(".ttf" != extension && ".otf" != extension && ".ttc" != extension)
            continue;

        if(listed.contains({ path.string(), 0u }))
            continue;

        const std::string
            stem { path.stem().string() },
            style { styleOf(stem) };

        _fontProperties.push_back(FontProperty
        {
            ._Name = familyOf(stem),
            ._Path = path.string(),
            ._Style = style,
            ._Weight = weightOf(style),
            ._Slant = std::string_view::npos != style.find("Italic") ? Slant::Italic : Slant::Roman,
            ._FaceIndex = 0
        });
    }
}

const std::vector<std::pair<uint32_t, uint32_t>>& PlatformBridge::Fonts::GetUnicodeRanges(const FontProperty& font)
{
    const std::lock_guard lock { _unicodeRangesMutex };
    const std::pair<std::string, uint32_t> key { font._Path, font._FaceIndex };
    const auto found { _unicodeRanges.find(key) };

    if(_unicodeRanges.end() != found)
        return found->second;

    return _unicodeRanges.emplace(key, readCoverage(font._Path, font._FaceIndex)).first->second;
}