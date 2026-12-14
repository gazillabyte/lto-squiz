// Copyright (c) 2026 GazillaByte. SPDX-License-Identifier: MIT
/**
 * @file tests/no_export.cpp
 * @brief Validate no export with isolated fixtures.
 * @details Builds a deliberate DLL without the required detector export so discovery can prove it safely skips unsupported modules. Failures are surfaced to CTest through a nonzero process status; runtime diagnostics and generated outputs are not public source data.
 *
 * Implementation keeps platform/transport side effects within this layer and propagates operation failures to its caller.
 */
extern "C" __declspec(dllexport) int unrelated_function() { return 0; }
