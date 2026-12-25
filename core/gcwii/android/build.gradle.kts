// SPDX-License-Identifier: GPL-3.0-or-later
plugins { alias(libs.plugins.android.library) }
/** The core's optimization profile, recorded in games; -PecdPgo=generate builds the library that records it. */
val profile = if (providers.gradleProperty("ecdPgo").orNull == "generate") "generate"
    else file("../pgo/gcwii.profdata").takeIf(File::exists)?.absolutePath.orEmpty().replace('\\', '/')

android {
    namespace = "com.sbro.emucored.core.gcwii.nativecore"
    compileSdk { version = release(37) }
    ndkVersion = "29.0.14206865"
    useLibrary("android.test.runner")
    useLibrary("android.test.base")
    defaultConfig {
        minSdk = 26
        testInstrumentationRunner = "android.test.InstrumentationTestRunner"
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild { cmake {
            arguments += listOf("-DANDROID_STL=c++_static", "-DCMAKE_BUILD_TYPE=Release",
                "-DCMAKE_PROJECT_ecd-emu_INCLUDE=${file("../bridge/InjectRuntime.cmake").absolutePath.replace('\\', '/')}")
            arguments += listOf("-DCMAKE_JOB_POOLS=compile=4;link=1", "-DCMAKE_JOB_POOL_COMPILE=compile", "-DCMAKE_JOB_POOL_LINK=link")
            targets += "emucored_gcwii"
        } }
    }
    buildTypes {
        debug { externalNativeBuild { cmake { arguments += "-DEMUCORED_DIAGNOSTICS=ON" } } }
        release { externalNativeBuild { cmake {
            arguments += "-DEMUCORED_DIAGNOSTICS=OFF"
            if (profile.isNotEmpty()) arguments += "-DECD_PGO=$profile"
            arguments += listOf(
                "-DCMAKE_C_FLAGS_RELEASE=-O3 -DNDEBUG -flto=thin",
                "-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG -flto=thin",
                "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE=-flto=thin"
            )
        } } }
    }
    externalNativeBuild { cmake { path = file("../ecd/CMakeLists.txt"); version = "3.30.5" } }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
}
androidComponents {
    onVariants(selector().all()) { variant ->
        variant.sources.assets?.addStaticSourceDirectory("../ecd/Data")
    }
}
