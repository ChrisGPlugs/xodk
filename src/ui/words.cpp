// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The widgets' own words through the title's translator (ui.hpp, "Words"), and translators read from INI files.

#include <xodk/ui/ui.hpp>

#include <array>
#include <functional>
#include <map>
#include <utility>

namespace xodk::ui {

namespace {

// The title's translator (SetTranslator); empty: English.
Translator translator;

// How many words are kept, and how many words past them are answered from reused buffers.
constexpr size_t KEPT_WORDS = 512;
constexpr size_t PASSING_WORDS = 64;

// The words asked for so far and what they were translated to, until the translator changes.
std::map<std::string, std::string, std::less<>> translated;

// Words asked for once KEPT_WORDS are kept (text that changes, such as numbers), each answered in the next of these.
std::array<std::string, PASSING_WORDS> passing;
size_t nextPassing = 0;

}  // namespace

void SetTranslator(Translator newTranslator)
{
    translator = std::move(newTranslator);
    translated.clear();
}

const std::string &Translate(std::string_view english)
{
    auto found = translated.find(english);
    if (found != translated.end())
        return found->second;
    if (translated.size() >= KEPT_WORDS) {
        std::string &word = passing[nextPassing];
        nextPassing = (nextPassing + 1) % PASSING_WORDS;
        if (translator)
            word = translator(english);
        else
            word.assign(english);
        return word;
    }
    std::string word = translator ? translator(english) : std::string(english);
    return translated.emplace(std::string(english), std::move(word)).first->second;
}

Translator MakeIniTranslator(const runtime::files::ini::Document &document, std::string_view section)
{
    // The words copied out, so the document may go; looked up as the document compares keys (case and spaces aside).
    runtime::files::ini::Document words = runtime::files::ini::Document::ParseText(document.WriteText());
    std::string kept(section);
    return [words, kept](std::string_view english) {
        return words.GetStringValue(kept, english, english);
    };
}

}  // namespace xodk::ui
