// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 EmuCore Team
#pragma once

// The recompiler builds and drops tens of thousands of small containers for every function. With Android's allocator that
// was a third of its time, so while a thread translates, operator new takes small blocks from lists of its own.
class PPCRecompilerMemory
{
  public:
	// operator new of this thread uses the lists as long as this lives. Blocks may outlive it and any thread may free them
	class Scope
	{
	  public:
		Scope();
		~Scope();
		Scope(const Scope&) = delete;

	  private:
		void* m_previous;
	};
};
