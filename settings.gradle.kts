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
include(":core-android")
include(":core-ds")
include(":core-dolphin")
include(":core-gba")
include(":core-gb")
include(":core-nes")
include(":core-snes")
include(":core-n64")
include(":core-wiiu")
include(":native-ui:android")
