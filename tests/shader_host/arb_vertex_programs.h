// SPDX-License-Identifier: MIT
// SPDX-FileCopyrightText: 2026 XODK contributors

// The ARB_vertex_program front end's tests (arb_vertex_programs.cpp), which main.cpp runs after its own.

#pragma once

struct TestCounts {
    int passes;
    int failures;
};

// Runs every ARB_vertex_program check, printing a PASS or FAIL line each, and counts them.
TestCounts TestArbVertexPrograms();
