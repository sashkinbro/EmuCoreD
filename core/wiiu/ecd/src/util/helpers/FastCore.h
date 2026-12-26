// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

// Chips such as Snapdragon 8 Elite Gen 5 have two CPUs that are much faster than the rest. The scheduler puts a guest core on
// one of them and leaves the render thread on the slower ones, where the governor keeps the clock low because that thread
// sleeps between the game's commands. A game that waits for the render thread in every frame then runs at the speed of a
// slow CPU: Watch Dogs made 30 frames a second there and 50 with the render thread on the other fast CPU.
//
// The fast CPU costs more power, so the render thread goes there only while the game is late, and stays only if that helps.
namespace FastCore
{
	// render thread, once at the start. normalMask: the CPUs the thread may use otherwise (0 = all)
	void Start(unsigned long long normalMask, bool allowed);
	// render thread, once per frame. swapInterval: the vsyncs per frame the game asks for
	void FramePresented(unsigned int swapInterval);
}
