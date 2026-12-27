// SPDX-License-Identifier: GPL-3.0-or-later
// Most of what a game has set up lies in its own memory, but the system libraries keep some of it in variables of the
// host. SAVED_VALUE(variable), behind its definition, makes such a variable part of every quick save. It is stored
// under its name, so a save survives a new build of the core as long as the variable keeps its size.
// All of them are read and written while no thread of the game runs.
#pragma once

#include "bridge/StateStream.h"

#include <array>
#include <atomic>
#include <set>
#include <string>
#include <tuple>
#include <type_traits>
#include <vector>

extern uint8_t* memory_base;

class SavedValue
{
public:
	using Transfer = void (*)(StateStream& stream, void* variable);

	SavedValue(const char* file, const char* name, void* variable, Transfer transfer)
		: m_name(std::string(file) + ":" + name), m_variable(variable), m_transfer(transfer), m_next(s_first)
	{
		s_first = this;
	}

	static void State(StateStream& stream)
	{
		stream.Section("values");
		uint32_t count = 0;
		for (const SavedValue* value = s_first; value; value = value->m_next)
			count++;
		stream.Value(count);
		if (!stream.Loading())
		{
			for (const SavedValue* value = s_first; value; value = value->m_next)
			{
				StateStream content;
				value->m_transfer(content, value->m_variable);
				if (!content.Ok())
					return stream.Fail(value->m_name + ": " + content.Error());
				std::vector<uint8_t> bytes = content.Take();
				std::string name = value->m_name;
				uint32_t size = static_cast<uint32_t>(bytes.size());
				stream.Text(name);
				stream.Value(size);
				stream.Bytes(bytes.data(), size);
			}
			return;
		}
		for (uint32_t i = 0; i < count && stream.Ok(); i++)
		{
			std::string name;
			uint32_t size = 0;
			stream.Text(name);
			stream.Value(size);
			if (!stream.Ok() || size > stream.Left())
				return stream.Fail("a value of the state is too long");
			std::vector<uint8_t> bytes(size);
			stream.Bytes(bytes.data(), size);
			for (const SavedValue* value = s_first; value; value = value->m_next)
			{
				if (value->m_name != name)
					continue;
				StateStream content(std::move(bytes));
				value->m_transfer(content, value->m_variable);
				if (!content.Ok() || content.Left() != 0)
					stream.Fail(name + " has another size now");
				break;
			}
		}
	}

	template<typename T>
	static void Pass(StateStream& stream, void* variable)
	{
		PassOne(stream, *static_cast<T*>(variable));
	}

private:
	// pointers point into the game's memory
	template<typename T>
	static void PassOne(StateStream& stream, T*& pointer)
	{
		uint32_t address = pointer ? static_cast<uint32_t>(reinterpret_cast<uint8_t*>(pointer) - memory_base) : 0;
		stream.Value(address);
		pointer = address ? reinterpret_cast<T*>(memory_base + address) : nullptr;
	}

	template<typename T>
	static void PassOne(StateStream& stream, std::atomic<T>& value)
	{
		T plain = value.load();
		stream.Value(plain);
		value.store(plain);
	}

	static void PassOne(StateStream& stream, std::string& text) { stream.Text(text); }

	template<typename T>
	static void PassOne(StateStream& stream, std::vector<T>& list)
	{
		uint32_t count = static_cast<uint32_t>(list.size());
		stream.Value(count);
		if (stream.Loading())
		{
			if (!stream.Ok() || count > stream.Left())
				return stream.Fail("a list of the state is too long");
			list.assign(count, T{});
		}
		for (T& entry : list)
			PassOne(stream, entry);
	}

	template<typename T>
	static void PassOne(StateStream& stream, std::set<T>& values)
	{
		std::vector<T> list(values.begin(), values.end());
		PassOne(stream, list);
		values = std::set<T>(list.begin(), list.end());
	}

	template<typename T, size_t N>
	static void PassOne(StateStream& stream, std::array<T, N>& values)
	{
		for (T& value : values)
			PassOne(stream, value);
	}

	template<typename T, size_t N>
	static void PassOne(StateStream& stream, T (&values)[N])
	{
		for (T& value : values)
			PassOne(stream, value);
	}

	// a structure with pointers names its parts: auto Saved() { return std::tie(a, b); }
	template<typename T>
		requires requires(T& value) { value.Saved(); }
	static void PassOne(StateStream& stream, T& value)
	{
		std::apply([&stream](auto&... part) { (PassOne(stream, part), ...); }, value.Saved());
	}

	template<typename T>
		requires(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T> && !std::is_array_v<T> && !requires(T& value) { value.Saved(); })
	static void PassOne(StateStream& stream, T& value)
	{
		stream.Value(value);
	}

	static inline constinit SavedValue* s_first = nullptr;

	std::string m_name;
	void* m_variable;
	Transfer m_transfer;
	SavedValue* m_next;
};

#define SAVED_VALUE_NAME2(line) s_savedValue##line
#define SAVED_VALUE_NAME(line) SAVED_VALUE_NAME2(line)
#define SAVED_VALUE(variable) static const SavedValue SAVED_VALUE_NAME(__LINE__)(__FILE_NAME__, #variable, &(variable), &SavedValue::Pass<decltype(variable)>)
