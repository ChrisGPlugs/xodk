// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The widgets' own words through the title's translator (ui.hpp, "Words"), and translators read from INI files.

#include <xodk/ui/ui.hpp>

#include <utility>

namespace xodk::ui {

namespace {

// The title's translator (SetTranslator); empty: English.
Translator translator;

}  // namespace

void SetTranslator(Translator newTranslator)
{
    translator = std::move(newTranslator);
}

std::string Translate(std::string_view english)
{
    if (!translator)
        return std::string(english);
    return translator(english);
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
