// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The profiler's measure of a draw call (<xodk/profile/profile.hpp>, Settings::draws), made around each of the GL's
// draw paths: arrays, buffer objects and display lists (geometry/arrays.cpp), and immediate batches, which the GL's own
// passes draw with too (geometry/immediate.cpp).

#pragma once

#include "engines/opengl/state/state.h"
#include "engines/opengl/statistics/draw_picture.h"
#include "engines/opengl/statistics/frame_capture.h"
#include <algorithm>
#include <cstdint>
#include <xodk/profile/profile.hpp>

namespace xodk::graphics::gl {

// Measures a draw call for the profiler while it records draws (profile::RecordsDraws): one record when the outermost
// call ends (a draw split in parts calls itself), and none for a call that drew nothing.
class DrawMeasureScope {
public:
    DrawMeasureScope(Context &context, uint32_t elements) : context(context)
    {
        if (!profile::RecordsDraws() || context.drawMeasure.on)
            return;
        owner = true;
        context.drawMeasure = DrawMeasure{};
        context.drawMeasure.on = true;
        context.drawMeasure.start = __builtin_ia32_rdtsc();
        context.drawMeasure.drawsAtStart = context.drawCount;
        context.drawMeasure.elements = elements;
        BeginCapturedDraw(context);
    }

    ~DrawMeasureScope()
    {
        if (!owner)
            return;
        DrawMeasure &measure = context.drawMeasure;
        measure.on = false;
        if (context.drawCount == measure.drawsAtStart) {
            EndCapturedDraw(context, profile::NO_EVENT);
            return;
        }
        auto cycles = [](uint64_t value) {
            return static_cast<uint32_t>(std::min<uint64_t>(value, 0xFFFFFFFFu));
        };
        uint32_t drawEvent = profile::RecordDraw(profile::DrawRecord{cycles(__builtin_ia32_rdtsc() - measure.start), measure.elements, cycles(measure.state),
                                                cycles(measure.program), cycles(measure.stages), cycles(measure.combiners),
                                                cycles(measure.arrays), measure.stagedBytes, measure.groups,
                                                profile::detail::drawCallSite});
        EndCapturedDraw(context, drawEvent);
        TakeDrawPicture(context, drawEvent);
    }

    DrawMeasureScope(const DrawMeasureScope &) = delete;
    DrawMeasureScope &operator=(const DrawMeasureScope &) = delete;

private:
    Context &context;
    bool owner = false;
};

}  // namespace xodk::graphics::gl
