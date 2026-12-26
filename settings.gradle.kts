pluginManagement {
    repositories {
        google {
            content {
                includeGroupByRegex("com\\.android.*")
                includeGroupByRegex("com\\.google.*")
                includeGroupByRegex("androidx.*")
            }
        }
        mavenCentral()
        gradlePluginPortal()
    }
}
plugins {
    id("org.gradle.toolchains.foojay-resolver-convention") version "1.0.0"
}
dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    repositories {
        google()
        mavenCentral()
    }
}

rootProject.name = "EmuCoreD"
include(":app")
// Every core lies in core/<console>: ecd (the engine), bridge (our side of it), android (its module).
for (console in listOf("n3ds", "nds", "gcwii", "gba", "gb", "nes", "snes", "n64", "wiiu", "vb")) {
    include(":core-$console")
    project(":core-$console").projectDir = file("core/$console/android")
}
include(":native-ui:android")
