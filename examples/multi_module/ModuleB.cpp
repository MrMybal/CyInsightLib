// Copyright (c) 2026 Cyberalien. SPDX-License-Identifier: MIT
#include "ModuleB.hpp"
#include "ModuleA.hpp"
#include <CyInsightLib/Macros.hpp>
int WorkB(int value) {
    CYI_SCOPE("ModuleB/Work");
    return WorkA(value) * 2;
}
