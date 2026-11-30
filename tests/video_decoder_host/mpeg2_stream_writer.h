// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// MPEG-2 video streams of random but valid syntax (ISO/IEC 13818-2, main profile, 4:2:0) for the decoder's host test:
// what the encoders on the build machine cannot make (field pictures, 16 x 8 and dual-prime prediction in them,
// concealment vectors, a quant matrix extension, sizes beyond 4095 and 2800 lines), mixed at random macroblock by
// macroblock. The pictures are noise, not a scene: what matters is that ffmpeg and XODK's decoder decode the same
// syntax to the same pixels (Makefile).

#pragma once

namespace tests::mpeg2_writer {

// Writes the streams into folder as elementary streams (.m2v); false when one cannot be written.
[[nodiscard]] bool WriteTestStreams(const char *folder);

}  // namespace tests::mpeg2_writer
