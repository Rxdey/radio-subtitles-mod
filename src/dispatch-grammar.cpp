#include "dispatch-grammar.h"

#include <algorithm>
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

namespace radio_subtitles {
namespace {

using View = std::string_view;
struct Entry { View key, value; };

constexpr Entry VALUES[] = {
#include "../data/dispatch-slot-values.inc"
};

constexpr Entry RULES[] = {
#include "../data/dispatch-events-zh-hans.inc"
#include "../data/pursuit-events-zh-hans.inc"
};

// 保留呼号、英尺符号和专名内部的标点，只忽略句末及词间标点。
std::string canonical(View text) {
    std::string result;
    result.reserve(text.size());
    while (!text.empty()) {
        const auto end = text.find_first_of(" \t\n\r");
        auto word = text.substr(0, end);
        while (!word.empty() && View(",.!?:;").find(word.back()) != View::npos) word.remove_suffix(1);
        if (!word.empty()) {
            if (!result.empty()) result += ' ';
            for (auto c : word) result += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
        }
        if (end == View::npos) break;
        text.remove_prefix(end + 1);
    }
    return result;
}

struct Dictionary {
    std::unordered_map<std::string, View> terms;
    std::size_t longest = 0;
};

struct Part {
    View text;
    const Dictionary* values;
};

struct Rule {
    std::vector<Part> parts;
    View chinese;
};

struct Grammar {
    std::unordered_map<View, Dictionary> slots;
    std::unordered_map<View, std::vector<Rule>> byKeyword;

    Grammar() {
        for (auto [name, list] : VALUES) {
            auto& dict = slots[name];
            while (!list.empty()) {
                const auto end = list.find('|');
                auto value = list.substr(0, end);
                auto key = canonical(value);
                dict.longest = std::max(dict.longest, key.size());
                dict.terms.try_emplace(std::move(key), value);
                if (end == View::npos) break;
                list.remove_prefix(end + 1);
            }
        }
        for (auto [pattern, chinese] : RULES) {
            Rule rule{{}, chinese};
            View keyword;
            while (!pattern.empty()) {
                const bool slot = pattern.front() == '{';
                const auto end = pattern.find(slot ? '}' : ' ');
                if (slot && end == View::npos) break;
                const auto token = slot ? pattern.substr(1, end - 1) : pattern.substr(0, end);
                rule.parts.push_back({token, slot ? &slots.at(token) : nullptr});
                if (!slot && token.size() > keyword.size()) keyword = token;
                if (end == View::npos) break;
                pattern.remove_prefix(end + 1);
                if (pattern.starts_with(' ')) pattern.remove_prefix(1);
            }
            // 按最长固定单词索引，只有完全由变量组成的少数规则需要每次尝试。
            byKeyword[keyword].push_back(std::move(rule));
        }
    }
};

using Captures = std::array<Entry, 6>;

// 仅接受对应变量表内的完整值。相邻变量有公共前缀时回溯到上一个词边界。
bool match(const Rule& rule, std::size_t index, View rest, Captures& fields, std::size_t count) {
    if (index == rule.parts.size()) return rest.empty();
    if (rest.empty()) return false;
    const auto& part = rule.parts[index];
    if (!part.values) {
        if (!rest.starts_with(part.text)) return false;
        rest.remove_prefix(part.text.size());
        if (!rest.empty() && rest.front() != ' ') return false;
        if (!rest.empty()) rest.remove_prefix(1);
        return match(rule, index + 1, rest, fields, count);
    }
    if (count >= fields.size()) return false;
    auto end = std::min(rest.size(), part.values->longest);
    while (end > 0 && end != View::npos) {
        if (end == rest.size() || rest[end] == ' ') {
            auto hit = part.values->terms.find(std::string(rest.substr(0, end)));
            if (hit != part.values->terms.end()) {
                fields[count] = {part.text, hit->second};
                if (match(rule, index + 1, rest.substr(end + (end < rest.size())), fields, count + 1))
                    return true;
            }
        }
        end = rest.rfind(' ', end - 1);
    }
    return false;
}

DispatchText render(View text, const Captures& fields, DispatchSlotTranslator translate) {
    DispatchText result;
    std::size_t ranges = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '{' || i + 2 >= text.size() || text[i + 2] != '}' ||
            text[i + 1] < '0' || text[i + 1] > '5') {
            result.text += text[i];
            continue;
        }
        const auto [name, value] = fields[text[i + 1] - '0'];
        const auto word = translate(name, value);
        if (ranges < result.variables.size())
            result.variables[ranges++] = {static_cast<unsigned>(result.text.size()), static_cast<unsigned>(word.size())};
        result.text += word;
        i += 2;
    }
    return result;
}

}

std::optional<DispatchText> matchDispatchGrammar(std::string_view input, DispatchSlotTranslator translate) {
    static const Grammar grammar;
    const auto sentence = canonical(input);
    View rest(sentence);
    for (;;) {
        const auto end = rest.find(' ');
        const auto it = grammar.byKeyword.find(rest.substr(0, end));
        if (it != grammar.byKeyword.end()) {
            for (const auto& rule : it->second) {
                Captures fields{};
                if (match(rule, 0, sentence, fields, 0)) return render(rule.chinese, fields, translate);
            }
        }
        if (rest.empty()) break;
        rest = end == View::npos ? View{} : rest.substr(end + 1);
    }
    return std::nullopt;
}

}
