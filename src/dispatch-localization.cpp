#include "dispatch-localization.h"

#include "vicehook-api.h"

#include <algorithm>
#include <optional>
#include <charconv>
#include <regex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace radio_subtitles {
namespace {

struct Translation {
    std::string_view english;
    std::string_view chinese;
};

constexpr Translation TEMPLATES[] = {
#include "../data/dispatch-templates-zh-hans.inc"
};

constexpr Translation DESCRIPTIVE_TERMS[] = {
#include "../data/dispatch-terms-zh-hans.inc"
};

constexpr Translation GAME_TERMS[] = {
#include "../data/dispatch-game-terms-zh-hans.inc"
};

struct Pattern {
    std::regex expression;
    std::vector<std::string> slots;
    std::string_view chinese;
};

std::string_view trim(std::string_view text) {
    const auto first = text.find_first_not_of(" \t\r\n");
    return first == std::string_view::npos ? std::string_view{} :
        text.substr(first, text.find_last_not_of(" \t\r\n") - first + 1);
}

std::string lowerAscii(std::string_view text) {
    std::string result(text);
    for (auto& c : result) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c + ('a' - 'A'));
        }
    }
    return result;
}

std::string normalizeSentence(std::string_view text) {
    text = trim(text);
    while (!text.empty() && std::string_view(".!?").find(text.back()) != std::string_view::npos) {
        text.remove_suffix(1);
    }
    std::string result(trim(text));
    for (auto i = result.find("’"); i != std::string::npos; i = result.find("’", i + 1)) {
        result.replace(i, std::string_view("’").size(), "'");
    }
    return result;
}

const std::unordered_map<std::string, std::string_view>& terms() {
    static const auto table = [] {
        std::unordered_map<std::string, std::string_view> result;
        result.reserve(std::size(GAME_TERMS) + std::size(DESCRIPTIVE_TERMS));
        for (const auto& entry : GAME_TERMS) {
            result.try_emplace(lowerAscii(entry.english), entry.chinese);
        }
        for (const auto& entry : DESCRIPTIVE_TERMS) {
            result.try_emplace(lowerAscii(entry.english), entry.chinese);
        }
        return result;
    }();
    return table;
}

std::string_view knownTerm(std::string_view text) {
    const auto& table = terms();
    const auto found = table.find(lowerAscii(trim(text)));
    return found == table.end() ? std::string_view{} : found->second;
}

std::string_view stripArticle(std::string_view text) {
    for (const std::string_view article : {"an ", "a ", "the "}) {
        if (lowerAscii(text.substr(0, article.size())) == article) {
            return trim(text.substr(article.size()));
        }
    }
    return text;
}

std::string termOrOriginal(std::string_view text) {
    const auto known = knownTerm(text);
    return std::string(known.empty() ? text : known);
}

std::string translatePlace(std::string_view text) {
    if (const auto known = knownTerm(text); !known.empty()) {
        return std::string(known);
    }
    // 先使用完整官方译名，再把方位和已知地名组合。
    const auto lower = lowerAscii(text);
    for (const auto& [prefix, suffix] : {Translation{"central ", "中部"}, Translation{"north ", "北部"},
            Translation{"south ", "南部"}, Translation{"west ", "西部"}, Translation{"east ", "东部"}}) {
        if (!lower.starts_with(prefix)) continue;
        const auto name = knownTerm(text.substr(prefix.size()));
        if (!name.empty()) return std::string(name) + std::string(suffix);
    }
    const auto on = lower.rfind(" on ");
    if (on == std::string::npos) {
        return std::string(text);
    }

    const auto building = trim(text.substr(0, on));
    const auto street = trim(text.substr(on + 4));
    if (knownTerm(building).empty() && knownTerm(street).empty()) {
        return std::string(text);
    }
    return termOrOriginal(street) + "上的" + termOrOriginal(building);
}

std::optional<std::string> translateProfile(std::string_view text) {
    std::string result;
    bool recognized = false;
    while (!text.empty()) {
        const auto comma = text.find(',');
        const auto part = stripArticle(trim(text.substr(0, comma)));
        const auto known = knownTerm(part);
        recognized |= !known.empty();
        if (!result.empty()) {
            result += "、";
        }
        result.append(known.empty() ? part : known);
        if (comma == std::string_view::npos) {
            break;
        }
        text.remove_prefix(comma + 1);
    }

    // 外貌描述由已知特征组成，避免把其他 "Suspect is ..." 台词误当成外貌。
    if (!recognized) {
        return std::nullopt;
    }
    return result;
}

std::string translateItem(std::string_view text) {
    text = stripArticle(text);
    if (const auto known = knownTerm(text); !known.empty()) {
        return std::string(known);
    }

    // 多层修饰语从左到右组合，优先保留完整衣物或车型名称。
    std::string result;
    while (!text.empty()) {
        if (auto word = knownTerm(text); !word.empty()) return result + std::string(word);
        const auto space = text.find(' ');
        if (space == std::string_view::npos) break;
        const auto prefix = lowerAscii(text.substr(0, space));
        constexpr std::string_view MODIFIERS[] = {
            "patterned", "branded", "striped", "plaid", "floral", "camouflage", "light", "dark", "bright",
            "black", "white", "red", "blue", "green", "yellow", "pink", "purple", "brown", "orange",
            "gray", "grey", "silver", "gold", "beige", "navy", "tan", "khaki"};
        if (std::find(std::begin(MODIFIERS), std::end(MODIFIERS), prefix) == std::end(MODIFIERS)) break;
        result += knownTerm(prefix);
        text = trim(text.substr(space + 1));
    }
    return result + std::string(text);
}

std::string translateVehicle(std::string_view text) {
    text = stripArticle(text);
    std::string era;
    if (text.size() > 4 && text[0] >= '0' && text[0] <= '9' && text[1] >= '0' && text[1] <= '9' &&
        text[2] == 's' && text[3] == ' ') {
        era = std::string(text.substr(0, 2)) + "年代款";
        text.remove_prefix(4);
    }

    if (const auto known = knownTerm(text); !known.empty()) {
        return era + std::string(known);
    }
    const auto firstSpace = text.find(' ');
    if (firstSpace != std::string_view::npos) {
        const auto make = text.substr(0, firstSpace);
        for (const std::string_view manufacturer : {"Vapid", "Albany", "Bravado", "Declasse", "Dinka"}) {
            const auto translated = knownTerm(manufacturer);
            if (!translated.empty() && lowerAscii(make) == lowerAscii(manufacturer)) {
                return era + std::string(translated) + " " + termOrOriginal(trim(text.substr(firstSpace + 1)));
            }
        }
    }
    return era + translateItem(text);
}

std::optional<std::string> translateVariable(std::string_view name, std::string_view text) {
    text = trim(text);
    if (name == "lane") {
        text = stripArticle(text);
        // 游戏道路名也可能以 Lane 结尾，只有车道方位才允许独立成句。
        constexpr std::string_view LANES[] = {"left lane", "right lane", "center lane", "middle lane",
            "inside lane", "outside lane", "fast lane", "slow lane", "oncoming lane"};
        const auto lower = lowerAscii(text);
        if (std::find(std::begin(LANES), std::end(LANES), lower) == std::end(LANES)) return std::nullopt;
        return std::string(knownTerm(text));
    }
    if (name == "landmark") {
        if (knownTerm(text).empty()) text = stripArticle(text);
        return translatePlace(text);
    }
    if (name == "height") {
        // 匹配英尺、英寸，拒绝越界值，统一显示为约数。
        const auto sep = text.find('\'');
        if (sep != 1 || text[0] < '1' || text[0] > '8') return std::nullopt;
        if (text.ends_with('"')) text.remove_suffix(1);
        int inches{};
        const auto end = text.data() + text.size();
        const auto number = std::from_chars(text.data() + 2, end, inches);
        if (number.ec != std::errc{} || number.ptr != end || inches < 0 || inches > 11) return std::nullopt;
        const int total = (text[0] - '0') * 12 + inches;
        return std::to_string((total * 254 + 50) / 100) + "厘米";
    }
    if (name == "place") {
        return translatePlace(text);
    }
    if (name == "profile") {
        return translateProfile(text);
    }
    if (name == "vehicle") {
        return translateVehicle(text);
    }
    if (name == "clothes") {
        const auto conjunction = lowerAscii(text).find(" and ");
        if (conjunction != std::string::npos) {
            return translateItem(trim(text.substr(0, conjunction))) + "和" +
                translateItem(trim(text.substr(conjunction + 5)));
        }
        return translateItem(text);
    }
    return termOrOriginal(stripArticle(text));
}

const std::vector<Pattern>& patterns() {
    static const auto compiled = [] {
        std::vector<Pattern> result;
        result.reserve(std::size(TEMPLATES));
        for (const auto& row : TEMPLATES) {
            const auto english = normalizeSentence(row.english);
            std::string expression = "^";
            std::vector<std::string> slots;
            for (std::size_t index = 0; index < english.size(); ++index) {
                const auto c = english[index];
                if (c == '{') {
                    const auto end = english.find('}', index + 1);
                    if (end == std::string::npos) {
                        break;
                    }
                    const auto slot = english.substr(index + 1, end - index - 1);
                    slots.push_back(slot);
                    expression += slot == "unit" ? "([0-9][0-9-]*|[A-Za-z]+[ -][0-9]+)" : "(.+?)";
                    index = end;
                } else if (c == ' ') {
                    expression += "[,.!?;:]?\\s+";
                } else if (std::string_view(",.!?;:").find(c) == std::string_view::npos ||
                           index + 1 == english.size() || english[index + 1] != ' ') {
                    if (std::string_view("\\.^$|?*+()[]{}").find(c) != std::string_view::npos) {
                        expression += '\\';
                    }
                    expression += c;
                }
            }
            expression += '$';
            try {
                result.push_back({std::regex(expression, std::regex::icase | std::regex::optimize),
                    std::move(slots), row.chinese});
            } catch (const std::regex_error&) {
                logLine("[RadioSubtitles] Could not compile a police dispatch translation template.");
            }
        }
        return result;
    }();
    return compiled;
}

std::optional<DispatchText> render(const Pattern& pattern, const std::smatch& match) {
    DispatchText result;
    std::size_t range = 0;
    auto text = pattern.chinese;
    while (!text.empty()) {
        const auto open = text.find('{');
        result.text.append(text.substr(0, open));
        if (open == std::string_view::npos) {
            break;
        }
        const auto close = text.find('}', open + 1);
        if (close == std::string_view::npos) {
            return std::nullopt;
        }
        const auto name = text.substr(open + 1, close - open - 1);
        const auto slot = std::find(pattern.slots.begin(), pattern.slots.end(), name);
        if (slot == pattern.slots.end()) {
            return std::nullopt;
        }
        const auto group = static_cast<std::size_t>(slot - pattern.slots.begin()) + 1;
        // 避免宽泛变量吞掉下一句，带缩写的已知地名仍按整体匹配。
        const auto raw = match[group].str();
        if ((raw.find(". ") != std::string::npos || raw.find("! ") != std::string::npos ||
             raw.find("? ") != std::string::npos) && knownTerm(raw).empty()) return std::nullopt;
        const auto value = translateVariable(name, raw);
        if (!value || value->empty()) {
            return std::nullopt;
        }
        if (range < result.variables.size()) {
            result.variables[range++] = {static_cast<std::uint32_t>(result.text.size()),
                                        static_cast<std::uint32_t>(value->size())};
        }
        result.text += *value;
        text.remove_prefix(close + 1);
    }
    return result;
}

// 案情中也可能包含 on，例如 assault on a corpse。优先尝试最长的已知案情，
// 再按地点介词重用已有报案句型，不把案情后半截当成地名。
std::optional<DispatchText> translateReport(const std::string& sentence) {
    const auto lower = lowerAscii(sentence);
    const std::string_view raw(sentence);
    for (std::string_view prefix : {"getting reports of ", "we have reports of ", "we are receiving reports of ",
             "we are getting reports of ", "receiving reports of ", "reports of ", "we have calls coming in reporting "}) {
        if (!lower.starts_with(prefix)) continue;
        for (std::string_view prep : {" in ", " at ", " on ", " near ", " outside of "}) {
            const auto pos = lower.rfind(prep);
            if (pos == std::string::npos || pos <= prefix.size()) continue;
            const auto crime = knownTerm(stripArticle(raw.substr(prefix.size(), pos - prefix.size())));
            const auto location = raw.substr(pos + prep.size());
            if (crime.empty() || location.empty() || location.find_first_of("!?;") != std::string_view::npos ||
                location.find(". ") != std::string_view::npos) continue;
            auto place = translatePlace(location);
            if (place == location) place = translatePlace(stripArticle(location));
            if (place == stripArticle(location)) continue;
            DispatchText result{"接报称，", {}};
            result.variables[0] = {static_cast<unsigned>(result.text.size()), static_cast<unsigned>(place.size())};
            result.text += place;
            result.text += prep == " near " ? "附近发生" : prep == " outside of " ? "外发生" : "发生";
            result.variables[1] = {static_cast<unsigned>(result.text.size()), static_cast<unsigned>(crime.size())};
            result.text += crime;
            result.text += "。";
            return result;
        }
        break;
    }
    return std::nullopt;
}

std::optional<DispatchText> translateSentence(std::string_view english) {
    auto normalized = normalizeSentence(english);
    // 调度器可在任意独立短句前加上 Repeat，复用原句翻译和变量高亮。
    const auto lower = lowerAscii(normalized);
    const bool repeat = lower.starts_with("repeat: ") || lower.starts_with("repeat, ");
    if (repeat) normalized.erase(0, 8);
    const auto finish = [repeat](DispatchText value) {
        if (repeat) {
            constexpr std::string_view PREFIX = "重复，";
            value.text.insert(0, PREFIX);
            for (auto& range : value.variables)
                if (range.length) range.offset += static_cast<std::uint32_t>(PREFIX.size());
        }
        return value;
    };
    if (auto report = translateReport(normalized)) return finish(std::move(*report));
    std::smatch match;
    for (const auto& pattern : patterns()) {
        if (std::regex_match(normalized, match, pattern.expression)) {
            if (auto translated = render(pattern, match)) {
                return finish(std::move(*translated));
            }
        }
    }
    return std::nullopt;
}

}

// 优先整句，再组合独立短句。未知片段保留原文，变量位置按 UTF-8 字节重算。
DispatchText localizeDispatchText(std::string_view english) {
    if (auto whole = translateSentence(english)) return std::move(*whole);
    DispatchText result;
    std::size_t range = 0;
    bool any = false;
    auto rest = trim(english);
    while (!rest.empty()) {
        auto end = rest.find_first_of(".!?;");
        while (end != std::string_view::npos && end + 1 < rest.size() && rest[end + 1] != ' ')
            end = rest.find_first_of(".!?;", end + 1);
        const auto part = rest.substr(0, end == std::string_view::npos ? rest.size() : end + 1);
        rest = trim(rest.substr(part.size()));
        if (auto translated = translateSentence(part)) {
            any = true;
            for (auto slot : translated->variables) {
                if (!slot.length || range == result.variables.size()) break;
                slot.offset += static_cast<std::uint32_t>(result.text.size());
                result.variables[range++] = slot;
            }
            result.text += translated->text;
        } else {
            result.text.append(part);
            if (!rest.empty()) result.text += ' ';
        }
    }
    return any ? result : DispatchText{std::string(english), {}};
}

}
