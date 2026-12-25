// Android wrapper for the Nintendo DS core in ...
plugins {
    alias(libs.plugins.android.library)
}

/** The core's optimization profile, recorded in games; -PecdPgo=generate builds the library that records it. */
val profile = if (providers.gradleProperty("ecdPgo").orNull == "generate") "generate"
    else file("../pgo/nds.profdata").takeIf(File::exists)?.absolutePath.orEmpty().replace('\\', '/')

android {
    namespace = "com.sbro.emucored.core.ds"
    compileSdk {
        version = release(37)
    }
    ndkVersion = "29.0.14206865"

    defaultConfig {
        minSdk = 26
        ndk {
            abiFilters += "arm64-v8a"
        }
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DANDROID_STL=c++_static",
                    "-DANDROID_ARM_NEON=true",
                    "-DCMAKE_BUILD_TYPE=Release"
                )
                targets += "emucored_ds"
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = file("../CMakeLists.txt")
            version = "3.30.5"
        }
    }

    buildTypes {
        debug {
            externalNativeBuild {
                cmake {
                    arguments += "-DEMUCORED_DIAGNOSTICS=ON"
                    arguments += listOf(
                        "-DCMAKE_C_FLAGS_DEBUG=-O3 -g",
                        "-DCMAKE_CXX_FLAGS_DEBUG=-O3 -g"
                    )
                }
            }
        }
        release {
            externalNativeBuild {
                cmake {
                    arguments += "-DEMUCORED_DIAGNOSTICS=OFF"
                    if (profile.isNotEmpty()) arguments += "-DECD_PGO=$profile"
                    arguments += listOf(
                        "-DCMAKE_C_FLAGS_RELEASE=-O3 -DNDEBUG -flto=thin",
                        "-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG -flto=thin",
                        "-DCMAKE_SHARED_LINKER_FLAGS_RELEASE=-flto=thin",
                        "-DCMAKE_C_FLAGS_RELWITHDEBINFO=-O3 -g -DNDEBUG -flto=thin",
                        "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O3 -g -DNDEBUG -flto=thin",
                        "-DCMAKE_SHARED_LINKER_FLAGS_RELWITHDEBINFO=-flto=thin"
                    )
                }
            }
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
}
