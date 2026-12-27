# EmuCoreD R8 rules.
#
# Nine cores serve eleven consoles, alongside the frontend shader bridge.
# Runtime name lookups need explicit keeps, including the native performance snapshot APIs:
# JNI entry points, classes resolved by the Discord partner SDK,
# and kotlinx.serialization serializers used for persisted JSON and
# typed Navigation Compose routes. Everything else is shrunk normally.

# Keep readable crash reports.
-keepattributes SourceFile,LineNumberTable
-renamesourcefileattribute SourceFile

# Signatures/annotations are read at runtime by Room and the Discord SDK.
-keepattributes Signature,*Annotation*,InnerClasses,EnclosingMethod

# --- JNI: Discord ------------------------------------------------------------
# Native entry points are resolved by their mangled names
# (Java_com_sbro_emucored_discord_DiscordNative_*), so class and method names
# must stay stable in release builds.
-keepclasseswithmembers,includedescriptorclasses class com.sbro.emucored.discord.DiscordNative {
    native <methods>;
}

# --- JNI: Nintendo DS core ----------------------------------------------------
# ds_jni.cpp exports Java_com_sbro_emucored_core_ds_EmuCoreDsNative_* symbols.
# Keep this exact class and its native methods even if generic rules or @Keep
# annotations change. onRumble is looked up by name from the emulation thread.
-keep,includedescriptorclasses class com.sbro.emucored.core.ds.EmuCoreDsNative {
    native <methods>;
}
-keep,includedescriptorclasses class com.sbro.emucored.core.ds.EmuCoreDsNative { *; }

# The other cores export JNI names from libraries of their own.
-keepclasseswithmembers,includedescriptorclasses class com.sbro.emucored.core.gba.EcdGbaSessionEngine { native <methods>; }
-keepclasseswithmembers,includedescriptorclasses class com.sbro.emucored.core.gb.EcdGbSessionEngine { native <methods>; }
-keepclasseswithmembers,includedescriptorclasses class com.sbro.emucored.core.nes.EcdNesSessionEngine { native <methods>; }
-keepclasseswithmembers,includedescriptorclasses class com.sbro.emucored.core.snes.EcdSnesSessionEngine { native <methods>; }
-keepclasseswithmembers,includedescriptorclasses class com.sbro.emucored.core.vb.EcdVbSessionEngine { native <methods>; }
-keepclasseswithmembers,includedescriptorclasses class com.sbro.emucored.core.n64.EcdN64Native { native <methods>; }
-keepclasseswithmembers,includedescriptorclasses class com.sbro.emucored.core.gcwii.EcdGcWiiNative { native <methods>; }
# Android audio/microphone callbacks are looked up by name in AndroidServices.cpp.
-keep,includedescriptorclasses class com.sbro.emucored.core.gcwii.EcdGcWiiServices { *; }

# --- JNI: Nintendo 3DS core ---------------------------------------------------
# libemucore_core.so resolves these Kotlin
# classes, fields, constructors and static callbacks by name from C++
# (FindClass/GetMethodID/GetFieldID in core/n3ds/ecd/src/android/app/src/main/jni).
# Keep the whole surface explicitly instead of relying on the default
# "native <methods>" rule or @Keep annotations alone.
-keepclasseswithmembernames,includedescriptorclasses class com.sbro.emucored.core.** {
    native <methods>;
}
-keep,includedescriptorclasses class com.sbro.emucored.core.EmuCoreNative { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.GpuDriverHelper { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.EmuCoreNative$* { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.Cheat { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.CheatEngine { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.GameInfo { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.Log { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.MiiSelector { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.MiiSelector$* { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.SoftwareKeyboard { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.SoftwareKeyboard$* { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.StillImageCameraHelper { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.DiskShaderCacheProgress { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.DiskShaderCacheProgress$* { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.CiaInstallWorker { *; }
-keepclasseswithmembernames,includedescriptorclasses class com.sbro.emucored.core.NetPlayManager { *; }

# --- JNI: Wii U core ----------------------------------------------------------
# libemucored_wiiu.so exports Java_com_sbro_emucored_core_wiiu_WiiUNative_* and
# looks up onEvent, openDocument, listDocuments and documentKind by name
# (core/wiiu/bridge/WiiUEvents.cpp, WiiUFiles.cpp). They are called from native
# threads only, so R8 sees no use of them. The core runs in a process of its own.
-keep,includedescriptorclasses class com.sbro.emucored.core.wiiu.WiiUNative { *; }
-keep,includedescriptorclasses class com.sbro.emucored.core.wiiu.WiiUService { *; }

# --- RetroAchievements ------------------------------------------------------
# achievements_bridge.cpp resolves the HTTP bridge object, its static request
# method and the response fields by name from the native HTTP worker thread.
-keep class com.sbro.emucored.core.AchievementsHttp { *; }
-keep class com.sbro.emucored.core.AchievementsHttpResponse { *; }

# --- Discord Social SDK -----------------------------------------------------
# libdiscord_partner_sdk.so instantiates its Java models and activity classes
# by name.
-keep class com.discord.socialsdk.** { *; }

# --- Persisted enums --------------------------------------------------------
# Enum constant names are written to DataStore/JSON (drawer items, game menu
# tabs/sections, texture download status) and matched by name on the next
# launch, so they must not be renamed by R8.
-keepclassmembers enum com.sbro.emucored.** {
    *;
}

# --- kotlinx.serialization --------------------------------------------------
# Persisted JSON models and typed Navigation routes decode through generated
# serializers/companions that R8 cannot see statically.
-keepclassmembers class com.sbro.emucored.** {
    *** Companion;
}
-keepclasseswithmembers class com.sbro.emucored.** {
    kotlinx.serialization.KSerializer serializer(...);
}
-keep,includedescriptorclasses class com.sbro.emucored.**$$serializer { *; }
-keepclassmembers class **$$serializer {
    public static ** INSTANCE;
}

# --- JNI: Nintendo native GLES UI shell -------------------------------------
-keepclasseswithmembernames,includedescriptorclasses class com.sbro.emucored.nintendoui.** {
    native <methods>;
}
-keep,includedescriptorclasses class com.sbro.emucored.nintendoui.** { *; }

# The release APK strips debug/verbose/info logs while preserving warnings,
# errors, and crash diagnostics.
-assumenosideeffects class android.util.Log {
    public static int v(...);
    public static int d(...);
    public static int i(...);
    public static int println(...);
}
