// The package for Android: the same Kotlin and the same C as the one for the JVM, with the NDK. Nobody has built it yet: it
// needs the NDK, and CMake 3.25 or later, from the SDK or in the PATH.
plugins { id("com.android.library") }

layout.buildDirectory = file("../../build/kotlin-android")
group = "io.github.osmait"
version = file("../../include/blinky.h").readText().let { header ->
    listOf("MAJOR", "MINOR", "PATCH").joinToString(".") { Regex("BLK_VERSION_$it ([0-9]+)").find(header)!!.groupValues[1] }
}

repositories {
    google()
    mavenCentral()
}

android {
    namespace = "io.github.osmait.blinky"
    compileSdk = 36
    defaultConfig {
        minSdk = 24
        consumerProguardFiles("../src/main/resources/META-INF/proguard/blinky.pro")
        externalNativeBuild {
            cmake {
                targets("blinky_jni")
                arguments(
                    "-DBLINKY_LANGUAGES=${providers.gradleProperty("blinky.languages").getOrElse("")}",
                    "-DBLINKY_MODULES=${providers.gradleProperty("blinky.modules").getOrElse("large,lsp,together,vim")}",
                )
            }
        }
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_11
        targetCompatibility = JavaVersion.VERSION_11
    }
    externalNativeBuild {
        cmake {
            path = file("../native/CMakeLists.txt")
            version = "3.25.0+"
            buildStagingDirectory = file("../../build/kotlin-android/native")
        }
    }
    sourceSets.getByName("main") { kotlin.srcDir("../src/main/kotlin") }
}
