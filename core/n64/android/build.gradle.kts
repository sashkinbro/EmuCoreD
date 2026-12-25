plugins { alias(libs.plugins.android.library) }

/** The core's optimization profile, recorded in games; -PecdPgo=generate builds the library that records it. */
val profile = if (providers.gradleProperty("ecdPgo").orNull == "generate") "generate"
    else file("../pgo/n64.profdata").takeIf(File::exists)?.absolutePath.orEmpty().replace('\\', '/')

android {
    namespace = "com.sbro.emucored.core.n64"
    compileSdk { version = release(37) }
    ndkVersion = "29.0.14206865"
    defaultConfig {
        minSdk = 26
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild {
            cmake {
                arguments += "-DANDROID_STL=c++_static"
                targets += "emucored_n64"
            }
        }
    }
    externalNativeBuild { cmake { path = file("../CMakeLists.txt"); version = "3.30.5" } }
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
                        "-DCMAKE_C_FLAGS_RELWITHDEBINFO=-O3 -g -DNDEBUG -flto=thin",
                        "-DCMAKE_CXX_FLAGS_RELWITHDEBINFO=-O3 -g -DNDEBUG -flto=thin",
                        "-DCMAKE_SHARED_LINKER_FLAGS_RELWITHDEBINFO=-flto=thin"
                    )
                }
            }
        }
    }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
}
