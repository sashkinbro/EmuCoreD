// SPDX-License-Identifier: GPL-3.0-or-later
// The bytes of a quick save. One and the same function of a module describes its state for both directions: it hands
// over its values in a fixed order, and the stream either copies them out or fills them in.
#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <type_traits>
#include <vector>

class StateStream
{
public:
	struct Storage
	{
		virtual ~Storage() = default;
		virtual bool Write(const void* data, size_t size) = 0;
		virtual bool Read(void* data, size_t size) = 0;
	};

	StateStream() = default; // collects a state
	StateStream(Storage& storage, bool loading) : m_storage(&storage), m_loading(loading) {} // one that does not fit into memory
	explicit StateStream(std::vector<uint8_t> state) : m_bytes(std::move(state)), m_loading(true) {} // gives one back

	bool Loading() const { return m_loading; }
	// false once the state turned out to be too short or a module refused it; from then on nothing is filled in
	bool Ok() const { return m_ok; }
	void Fail(std::string why)
	{
		if (m_ok)
			m_error = std::move(why);
		m_ok = false;
	}
	const std::string& Error() const { return m_error; }
	std::vector<uint8_t> Take() { return std::move(m_bytes); }
	size_t Left() const { return m_storage ? 1u << 30 : m_bytes.size() - m_position; } // while loading, at most

	void Bytes(void* data, size_t size)
	{
		if (!m_ok || size == 0)
			return;
		if (m_storage)
		{
			if (!(m_loading ? m_storage->Read(data, size) : m_storage->Write(data, size)))
				Fail(m_loading ? "the state can't be read" : "the state can't be written");
			return;
		}
		if (!m_loading)
		{
			const uint8_t* from = static_cast<const uint8_t*>(data);
			m_bytes.insert(m_bytes.end(), from, from + size);
			return;
		}
		if (size > m_bytes.size() - m_position)
			return Fail("the state ends too early");
		std::memcpy(data, m_bytes.data() + m_position, size);
		m_position += size;
	}

	void Skip(size_t size) // while loading
	{
		if (!m_ok)
			return;
		if (m_storage)
		{
			for (std::vector<uint8_t> unused(size < 65536 ? size : 65536); size != 0 && m_ok;)
			{
				const size_t part = size < unused.size() ? size : unused.size();
				Bytes(unused.data(), part);
				size -= part;
			}
			return;
		}
		if (size > m_bytes.size() - m_position)
			return Fail("the state ends too early");
		m_position += size;
	}

	template<typename T>
	void Value(T& value)
	{
		static_assert(std::is_trivially_copyable_v<T> && !std::is_pointer_v<T>);
		Bytes(&value, sizeof(T));
	}

	void Text(std::string& text)
	{
		uint32_t size = static_cast<uint32_t>(text.size());
		Value(size);
		if (m_loading)
		{
			if (!m_ok || size > Left() || size > 1u << 24)
				return Fail("a text of the state is too long");
			text.resize(size);
		}
		Bytes(text.data(), size);
	}

	// Marks where a module begins, so that a state which got out of step is refused and never half applied unseen.
	void Section(const char* name)
	{
		std::string found = name;
		Text(found);
		if (m_ok && found != name)
			Fail(std::string("expected ") + name);
	}

private:
	std::vector<uint8_t> m_bytes;
	Storage* m_storage = nullptr;
	size_t m_position = 0;
	bool m_loading = false;
	bool m_ok = true;
	std::string m_error;
};
