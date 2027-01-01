// The package for the JVM: the Kotlin of `src/main`, and the library that CMake makes from `native/`. ADR 0026 says why.
//
// - blinky.languages, blinky.modules: only those, with commas.
// - blinky.natives: a folder with libraries that are made already, as `linux-x86_64/libblinky_jni.so`.
import java.io.ByteArrayOutputStream
import org.jetbrains.kotlin.gradle.dsl.JvmTarget
import org.jetbrains.kotlin.gradle.dsl.KotlinVersion

plugins {
    kotlin("jvm") version "2.4.0"
    `java-library`
}

// The checks of the repository read all that is in `kotlin/`, and nothing in `build/`.
layout.buildDirectory = file("../build/kotlin")
group = "io.github.osmait"
version = file("../include/blinky.h").readText().let { header ->
    listOf("MAJOR", "MINOR", "PATCH").joinToString(".") { Regex("BLK_VERSION_$it ([0-9]+)").find(header)!!.groupValues[1] }
}

repositories { mavenCentral() }

dependencies { testImplementation(kotlin("test-junit")) }

kotlin {
    explicitApi()
    compilerOptions {
        jvmTarget = JvmTarget.JVM_11
        // An app with an older compiler can read it.
        languageVersion = KotlinVersion.KOTLIN_2_2
        apiVersion = KotlinVersion.KOTLIN_2_2
        freeCompilerArgs.add("-Xjdk-release=11")
    }
}

java {
    targetCompatibility = JavaVersion.VERSION_11
    sourceCompatibility = JavaVersion.VERSION_11
}

// What CMake says is only for when it fails.
fun Exec.quietly() {
    val said = ByteArrayOutputStream()
    standardOutput = said
    errorOutput = said
    isIgnoreExitValue = true
    doLast {
        if (executionResult.get().exitValue != 0) throw GradleException("The library in C was not built:\n$said")
    }
}

val natives = providers.gradleProperty("blinky.natives")
val made = layout.buildDirectory.dir("native")

val nativeConfigure = tasks.register<Exec>("nativeConfigure") {
    val languages = providers.gradleProperty("blinky.languages").getOrElse("")
    val modules = providers.gradleProperty("blinky.modules").getOrElse("large,lsp,together,vim")
    val folder = made.get().asFile
    inputs.property("languages", languages)
    inputs.property("modules", modules)
    inputs.file("native/CMakeLists.txt")
    outputs.file(folder.resolve("CMakeCache.txt"))
    commandLine(
        "cmake", "-S", file("native"), "-B", folder, "-DCMAKE_BUILD_TYPE=Release",
        "-DBLINKY_JAVA_HOME=${System.getProperty("java.home")}", "-DBLINKY_LANGUAGES=$languages", "-DBLINKY_MODULES=$modules",
    )
    quietly()
}

// CMake knows what changed.
val nativeBuild = tasks.register<Exec>("nativeBuild") {
    dependsOn(nativeConfigure)
    val jobs = gradle.startParameter.maxWorkerCount
    commandLine("cmake", "--build", made.get().asFile, "--config", "Release", "--target", "blinky_jni", "--parallel", jobs)
    quietly()
}

// The same names as in `Library.kt`.
fun systemHere(): String {
    val name = System.getProperty("os.name").lowercase()
    val system = if (name.startsWith("mac")) "macos" else if (name.startsWith("windows")) "windows" else "linux"
    val processor = System.getProperty("os.arch").lowercase()
    return system + "-" + (mapOf("amd64" to "x86_64", "arm64" to "aarch64")[processor] ?: processor)
}

tasks.processResources {
    val folder = "io/github/osmait/blinky/native"
    if (natives.isPresent) {
        from(natives) { into(folder) }
    } else {
        dependsOn(nativeBuild)
        from(made) {
            include("libblinky_jni.*", "blinky_jni.dll", "Release/blinky_jni.dll")
            eachFile { path = "$folder/${systemHere()}/$name" }
            includeEmptyDirs = false
        }
    }
}

tasks.test {
    useJUnit()
    jvmArgs("-Xcheck:jni")
}
