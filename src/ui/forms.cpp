// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// Forms (ui.hpp): settings described once as fields, drawn as rows of a list and answered by the D-pad and A, with the
// values kept by the title.

#include <xodk/ui/ui.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <string>

namespace xodk::ui {

namespace {

using input::gamepad::Button;

// How far in from a row's left its label starts, and the text box's largest width.
constexpr float LABEL_INDENT = 28;
constexpr float TEXT_BOX_WIDTH = 260;
constexpr float TEXT_BOX_HEIGHT = 22;

// A slider's value as shown, written into a buffer kept between frames.
const std::string &DescribeSliderValue(const Field &field)
{
    static std::string described;
    std::array<char, 16> digits{};
    auto written = std::to_chars(digits.data(), digits.data() + digits.size(), *field.value * field.shownStep);
    described.assign(digits.data(), written.ptr);
    described.append(field.suffix);
    return described;
}

bool IsSelectable(const Field &field)
{
    return field.usable;
}

void DrawFieldControl(const Field &field, const Rect &row, const Rect &control, bool selected)
{
    const Theme &theme = GetTheme();
    switch (field.kind) {
    case FieldKind::SWITCH:
        if (field.on != nullptr)
            DrawSwitch(control.x, CentreIn(row, GetSwitchHeight()), *field.on, selected, field.usable);
        break;
    case FieldKind::CHOICE: {
        if (field.value == nullptr || field.choices.empty())
            break;
        int last = static_cast<int>(field.choices.size()) - 1;
        int chosen = std::clamp(*field.value, 0, last);
        DrawSelector(control.x, CentreIn(row, GetSelectorHeight()), field.choices[static_cast<size_t>(chosen)], chosen > 0, chosen < last,
                     field.usable ? std::nullopt : std::optional(theme.metal));
        break;
    }
    case FieldKind::SLIDER: {
        if (field.value == nullptr)
            break;
        const float weights[] = {3, 1};
        Rect parts[2];
        SplitColumns(control, weights, 16, parts);
        constexpr float TRACK_HEIGHT = 12;
        float range = static_cast<float>(std::max(field.maximum - field.minimum, 1));
        float fraction = static_cast<float>(*field.value - field.minimum) / range;
        DrawSlider(Rect{parts[0].x, CentreIn(row, TRACK_HEIGHT), parts[0].w, TRACK_HEIGHT}, fraction, selected, field.usable);
        DrawText(parts[1].x, CentreIn(row, GetTextHeight()), DescribeSliderValue(field), field.usable ? theme.text : theme.dimText);
        break;
    }
    case FieldKind::TEXT:
        if (field.text != nullptr)
            DrawTextBox(Rect{control.x, CentreIn(row, TEXT_BOX_HEIGHT), std::min(TEXT_BOX_WIDTH, control.w), TEXT_BOX_HEIGHT}, *field.text, false);
        break;
    case FieldKind::BUTTON:
        break;
    }
}

}  // namespace

void DrawForm(const Rect &area, std::span<const Field> fields, FormState &state, float rowHeight, bool selection)
{
    const Theme &theme = GetTheme();
    int count = static_cast<int>(fields.size());
    int selected = selection ? state.selected : -1;
    // A button draws its own highlight (lit), so the bar is left out on its row.
    bool bar = selected < 0 || selected >= count || fields[static_cast<size_t>(selected)].kind != FieldKind::BUTTON;
    ListView view = BeginList(area, count, rowHeight, selected, state.list, bar);
    for (int index = 0; index < count; index++) {
        if (!IsRowVisible(view, index))
            continue;
        const Field &field = fields[static_cast<size_t>(index)];
        Rect row = ListRow(view, index);
        bool isSelected = index == selected;
        const float weights[] = {1, 2};
        Rect columns[2];
        SplitColumns(row, weights, 0, columns);
        const Rect &control = columns[1];
        if (field.kind == FieldKind::BUTTON) {
            DrawBoxButton(Rect{control.x, row.y + 4, control.w, row.h - 8}, field.label, isSelected);
            continue;
        }
        Colour labelColour = !field.usable ? FadeColour(theme.dimText, 0.6f) : isSelected ? theme.accentPale : theme.text;
        DrawText(row.x + LABEL_INDENT, CentreIn(row, GetTextHeight()), field.label, labelColour);
        DrawFieldControl(field, row, control, isSelected);
    }
    EndList(view);
}

FormPress PressForm(std::span<const Field> fields, FormState &state, Button button)
{
    int count = static_cast<int>(fields.size());
    if (count == 0)
        return {};
    std::vector<bool> selectable;
    for (const Field &field : fields)
        selectable.push_back(IsSelectable(field));
    state.selected = StepSelection(selectable, std::clamp(state.selected, 0, count - 1), 0);
    if (state.selected < 0)
        return {};
    Direction direction = GetDirection(button);
    if (direction == Direction::UP || direction == Direction::DOWN) {
        int step = direction == Direction::UP ? -1 : 1;
        int next = StepSelection(selectable, state.selected, step);
        if (next == state.selected)
            return FormPress{step < 0 ? FormResult::PAST_START : FormResult::PAST_END, state.selected};
        state.selected = next;
        return FormPress{FormResult::NONE, state.selected};
    }
    const Field &field = fields[static_cast<size_t>(state.selected)];
    FormPress press{FormResult::NONE, state.selected};
    int step = direction == Direction::LEFT ? -1 : direction == Direction::RIGHT ? 1 : 0;
    bool a = button == Button::A;
    switch (field.kind) {
    case FieldKind::SWITCH:
        if (field.on != nullptr && (step != 0 || a)) {
            bool before = *field.on;
            *field.on = step < 0 ? false : step > 0 ? true : !*field.on;
            press.result = *field.on != before ? FormResult::CHANGED : FormResult::NONE;
        }
        break;
    case FieldKind::CHOICE:
        if (field.value != nullptr && !field.choices.empty() && (step != 0 || a)) {
            int choices = static_cast<int>(field.choices.size());
            int before = *field.value;
            *field.value = a ? (*field.value + 1) % choices : std::clamp(*field.value + step, 0, choices - 1);
            press.result = *field.value != before ? FormResult::CHANGED : FormResult::NONE;
        }
        break;
    case FieldKind::SLIDER:
        if (field.value != nullptr && step != 0) {
            int before = *field.value;
            *field.value = std::clamp(*field.value + step, field.minimum, field.maximum);
            press.result = *field.value != before ? FormResult::CHANGED : FormResult::NONE;
        }
        break;
    case FieldKind::TEXT:
    case FieldKind::BUTTON:
        if (a)
            press.result = FormResult::ACTIVATED;
        break;
    }
    return press;
}

}  // namespace xodk::ui
