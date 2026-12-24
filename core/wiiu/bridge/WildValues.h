// SPDX-License-Identifier: GPL-3.0-or-later
// The console's multiplication gives 0 for 0 * infinity and 0 * NaN, a phone's gives NaN. Copying the console's rule for
// every product costs a third of the speed on a Mali-G57 (Hyrule Warriors 21 -> 28 frames per second without it). It only
// matters where a factor can be infinite or NaN ("wild"), and most cannot. This finds the ones that can.
#pragma once

struct LatteDecompilerShaderContext;

// Marks the operands of a pixel shader's instructions (wildOperands), and those whose result
// has to be limited (limitResult), and returns true.
// Returns false and leaves everything marked as wild for programs it does not follow.
// Taken as given: the game's constants and the values from the vertex shader are finite, and finite numbers do not grow
// beyond the largest float.
bool EmuCoreD_FindWildValues(LatteDecompilerShaderContext* context);

// What a pixel shader can read from a texture of this format: part of what makes a shader variant.
// 0: numbers from 0 to 1, 1: also negative ones, 2: also infinity and NaN, 3: whole numbers
unsigned EmuCoreD_TextureValueKind(const unsigned* textureRegisters);
