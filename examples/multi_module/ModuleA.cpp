// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include "ModuleA.hpp"
#include <CyInsightLib/Macros.hpp>
int WorkA(int value) {
    CYI_SCOPE("ModuleA/Work");
    return value + 1;
}
