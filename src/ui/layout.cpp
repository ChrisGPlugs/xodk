// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Laying a screen out from its area (ui.hpp, "Layout"): rows down a rectangle, columns across it, centring, and text
// fitted to a width, the one way the widgets fit their labels.

#include <xodk/ui/ui.hpp>

#include <algorithm>
#include <numeric>

namespace xodk::ui {

// --- Rows and columns

Stack::Stack(const Rect &area, float gap)
    : area(area), top(area.y), gap(gap)
{
}

Rect Stack::Row(float height)
{
    Rect row{area.x, top, area.w, height};
    top += height + gap;
    return row;
}

void Stack::Space(float height)
{
    top += height;
}

Rect Stack::Rest() const
{
    return Rect{area.x, top, area.w, std::max(0.0f, area.y + area.h - top)};
}

std::vector<Rect> SplitColumns(const Rect &area, int count, float gap)
{
    std::vector<float> weights(static_cast<size_t>(std::max(count, 0)), 1.0f);
    return SplitColumns(area, weights, gap);
}

std::vector<Rect> SplitColumns(const Rect &area, std::span<const float> weights, float gap)
{
    std::vector<Rect> columns;
    if (weights.empty())
        return columns;
    float total = std::accumulate(weights.begin(), weights.end(), 0.0f);
    float room = std::max(0.0f, area.w - gap * static_cast<float>(weights.size() - 1));
    float x = area.x;
    for (float weight : weights) {
        float width = total > 0 ? room * weight / total : 0;
        columns.push_back(Rect{x, area.y, width, area.h});
        x += width + gap;
    }
    return columns;
}

float CentreIn(const Rect &row, float height)
{
    return row.y + (row.h - height) / 2;
}

Rect Inset(const Rect &rect, float by)
{
    return Rect{rect.x + by, rect.y + by, std::max(0.0f, rect.w - 2 * by), std::max(0.0f, rect.h - 2 * by)};
}

// --- Transitions

void StartTransition(Transition &transition, float to, float seconds, Ease ease)
{
    transition.from = GetTransitionValue(transition);
    transition.to = to;
    transition.start = GetTime();
    transition.seconds = seconds;
    transition.ease = ease;
}

float GetTransitionValue(const Transition &transition)
{
    if (transition.start < 0 || transition.seconds <= 0)
        return transition.to;
    float t = std::clamp((GetTime() - transition.start) / transition.seconds, 0.0f, 1.0f);
    if (transition.ease == Ease::SMOOTH)
        t = SmoothStep(t);
    else if (transition.ease == Ease::OUT)
        t = 1 - (1 - t) * (1 - t);
    return transition.from + (transition.to - transition.from) * t;
}

bool IsTransitionDone(const Transition &transition)
{
    return transition.start < 0 || GetTime() - transition.start >= transition.seconds;
}

// --- Fitted text

FittedText FitText(const std::string &text, float width, float largest, float smallest, int maxLines)
{
    smallest = std::min(smallest, largest);
    for (float scale = largest; scale > smallest; scale -= 1) {
        if (MeasureText(text, scale) <= width + 0.01f)
            return FittedText{scale, {text}};
    }
    FittedText fitted{smallest, WrapToWidth(text, width, smallest)};
    size_t most = static_cast<size_t>(std::max(maxLines, 1));
    if (fitted.lines.size() > most) {
        // The last line kept takes the rest of the text, shortened.
        std::string rest;
        for (size_t line = most - 1; line < fitted.lines.size(); line++)
            rest += (rest.empty() ? "" : " ") + fitted.lines[line];
        fitted.lines.resize(most);
        fitted.lines.back() = ShortenToWidth(rest, width, smallest);
    }
    if (fitted.lines.empty())
        fitted.lines.push_back({});
    return fitted;
}

float MeasureFittedHeight(const FittedText &text, float lineGap)
{
    if (text.lines.empty())
        return 0;
    float line = GetTextHeight(text.scale);
    return static_cast<float>(text.lines.size()) * line + static_cast<float>(text.lines.size() - 1) * lineGap;
}

float DrawFittedText(float x, float y, const FittedText &text, Colour colour, float lineGap)
{
    float lineY = y;
    for (const std::string &line : text.lines) {
        DrawText(x, lineY, line, colour, text.scale);
        lineY += GetTextHeight(text.scale) + lineGap;
    }
    return MeasureFittedHeight(text, lineGap);
}

float DrawFittedTextCentred(float centreX, float y, const FittedText &text, Colour colour, float lineGap)
{
    float lineY = y;
    for (const std::string &line : text.lines) {
        DrawCentredText(centreX, lineY, line, colour, text.scale);
        lineY += GetTextHeight(text.scale) + lineGap;
    }
    return MeasureFittedHeight(text, lineGap);
}

}  // namespace xodk::ui
