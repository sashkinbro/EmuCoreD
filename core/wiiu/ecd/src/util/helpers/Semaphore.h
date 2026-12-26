#pragma once

#include <atomic>
#include <chrono>

#include <mutex>
#include <condition_variable>

class Semaphore
{
public:
	void notify() 
	{
		std::lock_guard lock(m_mutex);
		++m_count;
		m_condition.notify_one();
	}

	void wait() 
	{
		std::unique_lock lock(m_mutex);
		while (m_count == 0)
		{
			m_condition.wait(lock);
		}

		--m_count;
	}

	bool try_wait() 
	{
		std::lock_guard lock(m_mutex);
		if (m_count == 0)
			return false;

		--m_count;
		return true;
	}

	void reset()
	{
		std::lock_guard lock(m_mutex);
		m_count = 0;
	}

private:
	std::mutex m_mutex;
	std::condition_variable m_condition;
	uint64 m_count = 0;
};

// Counting costs one atomic instruction. The mutex is only for threads that wait: they announce themselves in m_waiters
// before they look at the count, so that whoever changes it afterwards wakes them.
class CounterSemaphore
{
public:
	void reset()
	{
		m_count.store(0);
		wakeIfNeeded();
	}

	void increment()
	{
		if (m_count.fetch_add(1) == 0)
			wakeIfNeeded();
	}

	void decrement()
	{
		const sint64 previous = m_count.fetch_sub(1);
		ecd_assert_debug(previous > 0);
		if (previous == 1)
			wakeIfNeeded();
	}

	// decrement only if non-zero
	// otherwise wait
	void decrementWithWait()
	{
		while (!decrementIfNonZero())
			waitUntilNonZero();
	}

	// decrement only if non-zero
	// otherwise wait
	// may wake up spuriously
	bool decrementWithWaitAndTimeout(uint32 ms)
	{
		if (decrementIfNonZero())
			return true;
		waitUntilNonZeroFor(std::chrono::milliseconds(ms));
		return decrementIfNonZero();
	}

	void waitUntilZero()
	{
		if (!isZero())
			wait([this](std::unique_lock<std::mutex>& lock) { m_condition.wait(lock, [this] { return isZero(); }); });
	}

	void waitUntilNonZero()
	{
		if (isZero())
			wait([this](std::unique_lock<std::mutex>& lock) { m_condition.wait(lock, [this] { return !isZero(); }); });
	}

	// returns false if the count was still zero when the timeout ran out or wakeWaiters() ended the wait
	template<typename TDuration>
	bool waitUntilNonZeroFor(TDuration timeout)
	{
		wait([&](std::unique_lock<std::mutex>& lock) {
			m_condition.wait_for(lock, timeout, [this] { return !isZero() || m_wake; });
			m_wake = false;
		});
		return !isZero();
	}

	// ends a waitUntilNonZeroFor early without changing the count (the waiter has something else to do)
	void wakeWaiters()
	{
		std::lock_guard lock(m_mutex);
		m_wake = true;
		m_condition.notify_all();
	}

	bool isZero() const
	{
		return m_count.load() == 0;
	}

private:
	template<typename TWait>
	void wait(TWait&& waitWithLock)
	{
		m_waiters.fetch_add(1);
		{
			std::unique_lock lock(m_mutex);
			waitWithLock(lock);
		}
		m_waiters.fetch_sub(1);
	}

	void wakeIfNeeded()
	{
		if (m_waiters.load() == 0)
			return;
		std::lock_guard lock(m_mutex);
		m_condition.notify_all();
	}

	bool decrementIfNonZero()
	{
		sint64 count = m_count.load();
		while (count != 0)
		{
			if (m_count.compare_exchange_weak(count, count - 1))
			{
				if (count == 1)
					wakeIfNeeded();
				return true;
			}
		}
		return false;
	}

	std::mutex m_mutex;
	std::condition_variable m_condition;
	std::atomic<sint64> m_count = 0;
	std::atomic<uint32> m_waiters = 0;
	bool m_wake = false;
};

template<typename T>
class StateSemaphore
{
public:
	StateSemaphore(T initialState) : m_state(initialState) {};

	T getValue()
	{
		std::unique_lock lock(m_mutex);
		return m_state;
	}

	bool hasState(T state)
	{
		std::unique_lock lock(m_mutex);
		return m_state == state;
	}

	void setValue(T newState)
	{
		std::unique_lock lock(m_mutex);
		m_state = newState;
		m_condition.notify_all();
	}

	void setValue(T newState, T expectedValue)
	{
		std::unique_lock lock(m_mutex);
		while (m_state != expectedValue)
			m_condition.wait(lock);
		m_state = newState;
		m_condition.notify_all();
	}

	void waitUntilValue(T state)
	{
		std::unique_lock lock(m_mutex);
		while (m_state != state)
			m_condition.wait(lock);
	}

private:
	std::mutex m_mutex;
	std::condition_variable m_condition;
	T m_state;
};