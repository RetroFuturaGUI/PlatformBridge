#include "PlatformBridge.hpp"
#include <chrono>
#include <format>
#include <print>
#include <string>
#include <string_view>
#include <vector>

//PlatformBridge as a program. Each command starts only the part it needs, so nothing else (no input hook, no threads)
//runs for it:
//  fonts --json       the installed fonts as JSON
//  fonts --benchmark  how long reading the installed fonts takes

namespace
{
    //A JSON string's content: quotes, backslashes and control characters escaped, UTF-8 kept as it is.
    std::string escapeJson(const std::string_view text)
    {
        std::string escaped {};
        escaped.reserve(text.size());

        for(const char ch : text)
        {
            switch(ch)
            {
            case '"':
                escaped += "\\\"";
                break;
            case '\\':
                escaped += "\\\\";
                break;
            case '\n':
                escaped += "\\n";
                break;
            case '\r':
                escaped += "\\r";
                break;
            case '\t':
                escaped += "\\t";
                break;
            default:
                if(0x20 > static_cast<unsigned char>(ch))
                    escaped += std::format("\\u{:04x}", static_cast<unsigned char>(ch));
                else
                    escaped.push_back(ch);
            }
        }

        return escaped;
    }

    std::string_view slantName(const PlatformBridge::Fonts::Slant slant)
    {
        switch(slant)
        {
        case PlatformBridge::Fonts::Slant::Italic:
            return "Italic";
        case PlatformBridge::Fonts::Slant::Oblique:
            return "Oblique";
        default:
            return "Roman";
        }
    }

    //One object per face: [{"family":"Arial","style":"Bold","weight":700,"slant":"Roman","path":"C:\\...","faceIndex":0}].
    int printFontsJson()
    {
        PlatformBridge::Fonts::Refresh();
        const auto& fonts { PlatformBridge::Fonts::GetFontProperties() };
        std::string json { "[" };

        for(size_t index { 0 }; index < fonts.size(); ++index)
        {
            const auto& font { fonts[index] };
            json += std::format("{}\n{{\"family\":\"{}\",\"style\":\"{}\",\"weight\":{},\"slant\":\"{}\",\"path\":\"{}\",\"faceIndex\":{}}}",
                0 == index ? "" : ",", escapeJson(font._Name), escapeJson(font._Style), static_cast<int32_t>(font._Weight),
                slantName(font._Slant), escapeJson(font._Path), font._FaceIndex);
        }

        json += "\n]";
        std::println("{}", json);
        return 0;
    }

    int runFontsBenchmark()
    {
        const auto startTime = std::chrono::steady_clock::now();
        PlatformBridge::Fonts::Refresh();

        std::println("Installed Fonts:");
        for(const auto& font : PlatformBridge::Fonts::GetFontProperties())
        {
            if(font._Name.find("Arial") != std::string::npos)
            {
                std::println("\033[127;40;255;127;0mName:\033[0m {}\n    Path: {},\n    Style: {},\n    Weight: {},\n    Slant: {}",
                font._Name, font._Path, font._Style, static_cast<int32_t>(font._Weight), static_cast<int32_t>(font._Slant));

                std::println("    Unicode Ranges:");
                for(const auto& range : PlatformBridge::Fonts::GetUnicodeRanges(font))
                {
                    std::println("        U+{:06X} - U+{:06X}", range.first, range.second);
                }

                std::println();
            }
        }

        const auto endTime = std::chrono::steady_clock::now();
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(endTime - startTime).count();
        std::println("Benchmark: {} ms", elapsedMs);
        return 0;
    }
}

int32_t main(int32_t argc, char* argv[])
{
    const std::vector<std::string_view> arguments(argv + 1, argv + argc);

    if(2 == arguments.size() && "fonts" == arguments[0] && "--json" == arguments[1])
        return printFontsJson();

    if(2 == arguments.size() && "fonts" == arguments[0] && "--benchmark" == arguments[1])
        return runFontsBenchmark();

    std::println(stderr, "Usage: PlatformBridge fonts --json | --benchmark");
    return 1;
}