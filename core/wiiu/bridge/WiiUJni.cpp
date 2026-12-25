// SPDX-License-Identifier: GPL-3.0-or-later
#include "WiiUBridge.h"

#include <android/native_window_jni.h>

using namespace emucored;

#define BRIDGE(result, name) extern "C" JNIEXPORT result JNICALL Java_com_sbro_emucored_core_wiiu_WiiUNative_##name

namespace
{
	std::vector<std::string> Strings(JNIEnv* env, jobjectArray array)
	{
		std::vector<std::string> strings;
		const jsize count = array ? env->GetArrayLength(array) : 0;
		for (jsize i = 0; i < count; i++)
		{
			auto item = static_cast<jstring>(env->GetObjectArrayElement(array, i));
			strings.push_back(FromJava(env, item));
			env->DeleteLocalRef(item);
		}
		return strings;
	}
	jobjectArray StringArray(JNIEnv* env, const std::vector<std::string>& strings)
	{
		auto array = env->NewObjectArray(static_cast<jsize>(strings.size()), env->FindClass("java/lang/String"), nullptr);
		for (size_t i = 0; array && i < strings.size(); i++)
		{
			auto item = ToJava(env, strings[i]);
			env->SetObjectArrayElement(array, static_cast<jsize>(i), item);
			env->DeleteLocalRef(item);
		}
		return array;
	}
	ANativeWindow* Window(JNIEnv* env, jobject surface)
	{
		return surface ? ANativeWindow_fromSurface(env, surface) : nullptr;
	}
} // namespace

jint JNI_OnLoad(JavaVM* vm, void*)
{
	JNIEnv* env = nullptr;
	if (vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6) != JNI_OK || !InitJava(vm, env))
		return JNI_ERR;
	return JNI_VERSION_1_6;
}

BRIDGE(void, setFolders)(JNIEnv* env, jclass, jstring user, jstring data, jstring nativeLibraries, jstring internal)
{
	SetFolders({FromJava(env, user), FromJava(env, data), FromJava(env, nativeLibraries), FromJava(env, internal)});
}
// { error, title id, name, region, format, version }; iconOut[0] receives { width, height, pixels... }
BRIDGE(jobjectArray, probe)(JNIEnv* env, jclass, jstring path, jobjectArray iconOut)
{
	const auto probe = ProbeTitle(FromJava(env, path), iconOut != nullptr);
	if (iconOut && !probe.icon.empty())
	{
		const jint size[] = {probe.iconWidth, probe.iconHeight};
		auto pixels = env->NewIntArray(static_cast<jsize>(probe.icon.size() + 2));
		if (!pixels)
			return nullptr;
		env->SetIntArrayRegion(pixels, 0, 2, size);
		env->SetIntArrayRegion(pixels, 2, static_cast<jsize>(probe.icon.size()), probe.icon.data());
		env->SetObjectArrayElement(iconOut, 0, pixels);
	}
	return StringArray(env, {probe.error, probe.titleId ? fmt::format("{:016x}", probe.titleId) : "", probe.name, probe.region,
								probe.format, std::to_string(probe.version)});
}
BRIDGE(jint, option)(JNIEnv* env, jclass, jstring key, jstring value)
{
	return static_cast<jint>(SetOption(FromJava(env, key), FromJava(env, value)));
}
BRIDGE(jobjectArray, describeOptions)(JNIEnv* env, jclass)
{
	return StringArray(env, DescribeOptions());
}
BRIDGE(jstring, start)(JNIEnv* env, jclass, jstring path, jobjectArray extraTitles, jboolean paused)
{
	return ToJava(env, StartGame(FromJava(env, path), Strings(env, extraTitles), paused));
}
BRIDGE(void, pause)(JNIEnv*, jclass, jboolean paused)
{
	SetPaused(paused);
}
BRIDGE(jstring, quickState)(JNIEnv* env, jclass, jstring path, jboolean load)
{
	return ToJava(env, QuickState(FromJava(env, path), load));
}
BRIDGE(jboolean, stop)(JNIEnv*, jclass)
{
	return StopGame();
}
BRIDGE(void, tvSurface)(JNIEnv* env, jclass, jobject surface, jint width, jint height)
{
	SetTvWindow(Window(env, surface), width, height);
}
BRIDGE(void, tvSize)(JNIEnv*, jclass, jint width, jint height)
{
	SetTvSize(width, height);
}
BRIDGE(void, gamePadSurface)(JNIEnv* env, jclass, jobject surface, jint width, jint height)
{
	SetGamePadWindow(Window(env, surface), width, height);
}
BRIDGE(void, gamePadSize)(JNIEnv*, jclass, jint width, jint height)
{
	SetGamePadSize(width, height);
}
BRIDGE(void, pad)(JNIEnv*, jclass, jint player, jint buttons, jfloat lx, jfloat ly, jfloat rx, jfloat ry)
{
	SetPad(player, static_cast<uint32_t>(buttons), lx, ly, rx, ry);
}
BRIDGE(void, touch)(JNIEnv*, jclass, jfloat x, jfloat y, jboolean down)
{
	SetTouch(x, y, down);
}
BRIDGE(void, motion)(JNIEnv*, jclass, jlong timeNs, jfloat gx, jfloat gy, jfloat gz, jfloat ax, jfloat ay, jfloat az)
{
	const float gyro[] = {gx, gy, gz}, accel[] = {ax, ay, az};
	SetMotion(timeNs, gyro, accel);
}
BRIDGE(void, resetInput)(JNIEnv*, jclass)
{
	ResetInput();
}
BRIDGE(jboolean, speed)(JNIEnv*, jclass, jfloat speed)
{
	return SetSpeed(speed);
}
BRIDGE(void, keyboardText)(JNIEnv* env, jclass, jstring text, jboolean done)
{
	const jsize length = text ? env->GetStringLength(text) : 0;
	std::u16string wide(static_cast<size_t>(length), u'\0');
	if (length)
		env->GetStringRegion(text, 0, length, reinterpret_cast<jchar*>(wide.data()));
	KeyboardText(wide);
	if (done)
		KeyboardDone();
}
BRIDGE(void, keyboardCancel)(JNIEnv*, jclass)
{
	KeyboardCancel();
}
// { frames, fps, TV window width, height }, null when no game runs
BRIDGE(jdoubleArray, stats)(JNIEnv* env, jclass)
{
	if (!GameRunning())
		return nullptr;
	const auto stats = ReadStats();
	const jdouble values[] = {static_cast<double>(stats.frames), stats.fps, static_cast<double>(stats.tvWidth), static_cast<double>(stats.tvHeight)};
	auto array = env->NewDoubleArray(std::size(values));
	if (array)
		env->SetDoubleArrayRegion(array, 0, std::size(values), values);
	return array;
}
