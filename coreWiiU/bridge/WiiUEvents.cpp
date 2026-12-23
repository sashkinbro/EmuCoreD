// SPDX-License-Identifier: GPL-3.0-or-later
#include "WiiUBridge.h"

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

namespace emucored
{
	namespace
	{
		JavaVM* s_vm = nullptr;
		jclass s_nativeClass = nullptr;
		jmethodID s_onEvent = nullptr;

		// One attached thread that runs tasks in order. The core's guest threads are fibers with small stacks that move
		// between host threads, so Java is never entered from them.
		class JavaThread
		{
		  public:
			explicit JavaThread(const char* name)
			{
				std::thread([this, name] { Run(name); }).detach();
			}
			void Post(std::function<void(JNIEnv*)> task)
			{
				{
					std::scoped_lock lock(m_mutex);
					m_tasks.emplace_back(std::move(task));
				}
				m_wake.notify_one();
			}
			bool Call(const std::function<void(JNIEnv*)>& task, int timeoutMs = -1)
			{
				struct State
				{
					std::mutex mutex;
					std::condition_variable done;
					bool finished = false;
				};
				auto state = std::make_shared<State>();
				Post([state, task](JNIEnv* env) {
					task(env);
					std::scoped_lock lock(state->mutex);
					state->finished = true;
					state->done.notify_all();
				});
				std::unique_lock lock(state->mutex);
				if (timeoutMs < 0)
				{
					state->done.wait(lock, [&] { return state->finished; });
					return true;
				}
				return state->done.wait_for(lock, std::chrono::milliseconds(timeoutMs), [&] { return state->finished; });
			}

		  private:
			void Run(const char* name)
			{
				JNIEnv* env = nullptr;
				JavaVMAttachArgs args{JNI_VERSION_1_6, name, nullptr};
				if (s_vm->AttachCurrentThreadAsDaemon(&env, &args) != JNI_OK)
					abort();
				while (true)
				{
					std::function<void(JNIEnv*)> task;
					{
						std::unique_lock lock(m_mutex);
						m_wake.wait(lock, [this] { return !m_tasks.empty(); });
						task = std::move(m_tasks.front());
						m_tasks.pop_front();
					}
					env->PushLocalFrame(32);
					task(env);
					if (env->ExceptionCheck())
						env->ExceptionClear();
					env->PopLocalFrame(nullptr);
				}
			}
			std::mutex m_mutex;
			std::condition_variable m_wake;
			std::deque<std::function<void(JNIEnv*)>> m_tasks;
		};

		JavaThread& EventThread()
		{
			static auto* thread = new JavaThread("WiiU-Events");
			return *thread;
		}
		JavaThread& FileThread()
		{
			static auto* thread = new JavaThread("WiiU-Files");
			return *thread;
		}
	} // namespace

	bool InitJava(JavaVM* vm, JNIEnv* env)
	{
		s_vm = vm;
		jclass local = env->FindClass("com/sbro/emucored/core/wiiu/WiiUNative");
		if (!local)
			return false;
		s_nativeClass = static_cast<jclass>(env->NewGlobalRef(local));
		env->DeleteLocalRef(local);
		s_onEvent = env->GetStaticMethodID(s_nativeClass, "onEvent", "(IIILjava/lang/String;)V");
		return s_onEvent != nullptr;
	}

	void PostEvent(Event type, int a, int b, std::string text)
	{
		EventThread().Post([=, text = std::move(text)](JNIEnv* env) {
			env->CallStaticVoidMethod(s_nativeClass, s_onEvent, static_cast<jint>(type), a, b, ToJava(env, text));
		});
	}

	bool FlushEvents(int timeoutMs)
	{
		return EventThread().Call([](JNIEnv*) {}, timeoutMs);
	}

	void CallJava(const std::function<void(JNIEnv*, jclass)>& call)
	{
		FileThread().Call([&call](JNIEnv* env) { call(env, s_nativeClass); });
	}

	std::string FromJava(JNIEnv* env, jstring text)
	{
		if (!text)
			return {};
		// not GetStringUTFChars: that one writes characters outside the BMP in Java's own way
		const jsize length = env->GetStringLength(text);
		std::u16string wide(static_cast<size_t>(length), u'\0');
		env->GetStringRegion(text, 0, length, reinterpret_cast<jchar*>(wide.data()));
		std::string out;
		out.reserve(wide.size());
		for (size_t i = 0; i < wide.size(); i++)
		{
			char32_t c = wide[i];
			if (c >= 0xD800 && c < 0xDC00 && i + 1 < wide.size() && wide[i + 1] >= 0xDC00 && wide[i + 1] < 0xE000)
				c = 0x10000 + ((c - 0xD800) << 10) + (wide[++i] - 0xDC00);
			else if (c >= 0xD800 && c < 0xE000)
				c = 0xFFFD;
			if (c < 0x80)
				out += static_cast<char>(c);
			else if (c < 0x800)
			{
				out += static_cast<char>(0xC0 | c >> 6);
				out += static_cast<char>(0x80 | (c & 63));
			}
			else if (c < 0x10000)
			{
				out += static_cast<char>(0xE0 | c >> 12);
				out += static_cast<char>(0x80 | (c >> 6 & 63));
				out += static_cast<char>(0x80 | (c & 63));
			}
			else
			{
				out += static_cast<char>(0xF0 | c >> 18);
				out += static_cast<char>(0x80 | (c >> 12 & 63));
				out += static_cast<char>(0x80 | (c >> 6 & 63));
				out += static_cast<char>(0x80 | (c & 63));
			}
		}
		return out;
	}

	jstring ToJava(JNIEnv* env, std::string_view text)
	{
		// titles come from game files: anything that is not valid UTF-8 becomes a replacement character
		std::u16string wide;
		wide.reserve(text.size());
		for (size_t i = 0; i < text.size();)
		{
			const auto lead = static_cast<unsigned char>(text[i]);
			const int extra = lead < 0x80 ? 0 : lead >= 0xC2 && lead < 0xE0 ? 1 : lead >= 0xE0 && lead < 0xF0 ? 2 : lead >= 0xF0 && lead < 0xF5 ? 3 : -1;
			char32_t c = extra <= 0 ? lead : lead & (0x3F >> extra);
			bool valid = extra >= 0 && i + extra < text.size();
			for (int k = 1; valid && k <= extra; k++)
			{
				const auto next = static_cast<unsigned char>(text[i + k]);
				valid = (next & 0xC0) == 0x80;
				c = c << 6 | (next & 0x3F);
			}
			if (!valid || (extra == 2 && (c < 0x800 || (c >= 0xD800 && c < 0xE000))) || (extra == 3 && (c < 0x10000 || c > 0x10FFFF)))
			{
				wide += u'\uFFFD';
				i++;
				continue;
			}
			i += extra + 1;
			if (c >= 0x10000)
			{
				wide += static_cast<char16_t>(0xD800 + ((c - 0x10000) >> 10));
				wide += static_cast<char16_t>(0xDC00 + ((c - 0x10000) & 0x3FF));
			}
			else
				wide += static_cast<char16_t>(c);
		}
		return env->NewString(reinterpret_cast<const jchar*>(wide.data()), static_cast<jsize>(wide.size()));
	}
} // namespace emucored
