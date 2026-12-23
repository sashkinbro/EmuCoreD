// SPDX-License-Identifier: GPL-3.0-or-later
plugins { alias(libs.plugins.android.library) }

/** The folder that coreWiiU/prepare_dependencies.ps1 filled with the core's libraries. */
val wiiuWorkDir = providers.gradleProperty("emucored.wiiu.workDir")
    .orElse(rootDir.absolutePath.substringBefore(':', "").let { if (it.isEmpty()) "/ecwiiu-build" else "$it:/ecwiiu-build" })

android {
    namespace = "com.sbro.emucored.core.wiiu.nativecore"
    compileSdk { version = release(37) }
    ndkVersion = "29.0.14206865"
    defaultConfig {
        minSdk = 26
        consumerProguardFiles("consumer-rules.pro")
        ndk { abiFilters += "arm64-v8a" }
        externalNativeBuild { cmake {
            fun path(name: String) = file("../coreWiiU/$name").absolutePath.replace('\\', '/')
            arguments += listOf("-DANDROID_STL=c++_static", "-DCMAKE_BUILD_TYPE=Release",
                "-DCMAKE_TOOLCHAIN_FILE=${path("bridge/Toolchain.cmake")}",
                "-DEMUCORED_WIIU_WORK_DIR=${wiiuWorkDir.get().replace('\\', '/')}",
                // the port's own optimization profile, collected from games on three devices
                "-DFRACTAL_PGO=${path("fractal/src/android/pgo/fractal.profdata")}",
                "-DENABLE_VCPKG=OFF", "-DENABLE_LIBUSB=OFF", "-DBUNDLE_SPEEX=ON",
                "-DCMAKE_PROJECT_Cemu_INCLUDE=${path("bridge/InjectRuntime.cmake")}")
            arguments += listOf("-DCMAKE_JOB_POOLS=compile=3;link=1", "-DCMAKE_JOB_POOL_COMPILE=compile", "-DCMAKE_JOB_POOL_LINK=link")
            targets += "emucored_wiiu"
        } }
    }
    buildTypes {
        debug { externalNativeBuild { cmake { arguments += "-DEMUCORED_DIAGNOSTICS=ON" } } }
        // The core's own build turns link-time optimization on for Release.
        release { externalNativeBuild { cmake { arguments += "-DEMUCORED_DIAGNOSTICS=OFF" } } }
    }
    buildFeatures { aidl = true }
    externalNativeBuild { cmake { path = file("../coreWiiU/fractal/CMakeLists.txt"); version = "3.30.5" } }
    compileOptions { sourceCompatibility = JavaVersion.VERSION_17; targetCompatibility = JavaVersion.VERSION_17 }
    testOptions { unitTests.isReturnDefaultValues = true }
}
dependencies { testImplementation(libs.junit) }

/** Only what the core reads at run time: its game profiles and the open fonts that replace the console's. */
abstract class CollectWiiUData : DefaultTask() {
    @get:InputDirectory @get:PathSensitive(PathSensitivity.RELATIVE) abstract val profiles: DirectoryProperty
    @get:InputDirectory @get:PathSensitive(PathSensitivity.RELATIVE) abstract val fonts: DirectoryProperty
    @get:InputFile @get:PathSensitive(PathSensitivity.NAME_ONLY) abstract val fontLicense: RegularFileProperty
    @get:OutputDirectory abstract val output: DirectoryProperty
    @get:Inject abstract val files: FileSystemOperations
    @TaskAction fun collect() {
        files.sync {
            into(output)
            from(profiles) { into("wiiu/gameProfiles") }
            from(fonts) { into("wiiu/resources/sharedFonts") }
            from(fontLicense) { into("wiiu/resources/sharedFonts") }
        }
    }
}
val collectWiiUData = tasks.register<CollectWiiUData>("collectWiiUData") {
    profiles.set(layout.projectDirectory.dir("../coreWiiU/fractal/bin/gameProfiles"))
    fonts.set(layout.projectDirectory.dir("../coreWiiU/fractal/bin/resources/sharedFonts"))
    fontLicense.set(layout.projectDirectory.file("../coreWiiU/bridge/licenses/OFL-Fonts.txt"))
    output.set(layout.buildDirectory.dir("generated/wiiuData"))
}
androidComponents {
    onVariants(selector().all()) { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(collectWiiUData, CollectWiiUData::output)
    }
}
