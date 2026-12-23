// SPDX-License-Identifier: GPL-3.0-or-later
// Games picked through Android's file chooser: the core asks for descriptors, Java opens the documents.
#include "WiiUBridge.h"

#include "Common/android/FilesystemAndroid.h"

namespace emucored
{
	namespace
	{
		class Documents : public FilesystemAndroid::FilesystemCallbacks
		{
		  public:
			int OpenContentUri(const std::filesystem::path& uri) override
			{
				int fd = -1;
				CallJava([&](JNIEnv* env, jclass native) {
					static const jmethodID open = env->GetStaticMethodID(native, "openDocument", "(Ljava/lang/String;)I");
					fd = env->CallStaticIntMethod(native, open, ToJava(env, uri.native()));
					if (env->ExceptionCheck())
						fd = -1;
				});
				return fd;
			}
			std::vector<std::filesystem::path> ListFiles(const std::filesystem::path& uri) override
			{
				std::vector<std::filesystem::path> files;
				CallJava([&](JNIEnv* env, jclass native) {
					static const jmethodID list = env->GetStaticMethodID(native, "listDocuments", "(Ljava/lang/String;)[Ljava/lang/String;");
					auto names = static_cast<jobjectArray>(env->CallStaticObjectMethod(native, list, ToJava(env, uri.native())));
					if (env->ExceptionCheck() || !names)
						return;
					const jsize count = env->GetArrayLength(names);
					files.reserve(static_cast<size_t>(count));
					for (jsize i = 0; i < count; i++)
					{
						auto name = static_cast<jstring>(env->GetObjectArrayElement(names, i));
						files.emplace_back(FromJava(env, name));
						env->DeleteLocalRef(name);
					}
				});
				return files;
			}
			bool IsDirectory(const std::filesystem::path& uri) override
			{
				return Kind(uri) == 2;
			}
			bool IsFile(const std::filesystem::path& uri) override
			{
				return Kind(uri) == 1;
			}
			bool Exists(const std::filesystem::path& uri) override
			{
				return Kind(uri) != 0;
			}

		  private:
			// 0: nothing there, 1: file, 2: folder
			static int Kind(const std::filesystem::path& uri)
			{
				int kind = 0;
				CallJava([&](JNIEnv* env, jclass native) {
					static const jmethodID query = env->GetStaticMethodID(native, "documentKind", "(Ljava/lang/String;)I");
					kind = env->CallStaticIntMethod(native, query, ToJava(env, uri.native()));
					if (env->ExceptionCheck())
						kind = 0;
				});
				return kind;
			}
		};
	} // namespace

	void InstallFileCallbacks()
	{
		FilesystemAndroid::SetFilesystemCallbacks(std::make_shared<Documents>());
	}
} // namespace emucored
