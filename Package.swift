// swift-tools-version: 6.0
// The package for Swift. It is in the root because SwiftPM installs from the address of a repository
// only what has its manifest there. The rest of it is in `swift/`. ADR 0023.
import Foundation
import PackageDescription

// These add numbers with a point, where the last bit decides. `swift/CBlinky/exact.c` has them.
let exact = ["features/diff_table.c", "features/diff_join.c", "language/tints.c",
    "language/tint_forms.c", "language/tint_write.c"]

// The crates for Rust have links to `src/` and `modules/`, and a test of theirs leaves more of them in
// `build/`. SwiftPM goes after them. If the disk gives it that folder first, it finds the sources
// there and not in their place, and builds a library that is empty. Who installs the package has no
// `build/`, and to leave out what is not there is a warning.
let hasBuild = FileManager.default.fileExists(atPath: Context.packageDirectory + "/build")
let links = hasBuild ? ["rust", "build"] : ["rust"]

// A module of `modules/` as it is in C, for who needs it. It brings nothing if nobody asks for it.
func module(_ name: String, _ folder: String) -> Target {
    .target(name: name, dependencies: ["CBlinky"], path: ".", exclude: links,
        sources: ["modules/\(folder)"], publicHeadersPath: "swift/\(name)/include",
        cSettings: [.headerSearchPath("include"), .headerSearchPath("src"),
            .headerSearchPath("modules")])
}

let package = Package(
    name: "blinky",
    platforms: [.macOS(.v12), .iOS(.v15)],
    products: [
        .library(name: "Blinky", targets: ["Blinky"]),
        .library(name: "CBlinky", targets: ["CBlinky"]),
        .library(name: "CBlinkyLarge", targets: ["CBlinkyLarge"]),
        .library(name: "CBlinkyLsp", targets: ["CBlinkyLsp"]),
        .library(name: "CBlinkyTogether", targets: ["CBlinkyTogether"]),
        .library(name: "CBlinkyVim", targets: ["CBlinkyVim"]),
    ],
    targets: [
        .target(name: "CBlinky", path: ".", exclude: links + exact.map { "src/" + $0 },
            sources: ["src", "grammars", "bridge", "swift/CBlinky/exact.c"],
            publicHeadersPath: "swift/CBlinky/include",
            cSettings: [.headerSearchPath("include"), .headerSearchPath("src"),
                .headerSearchPath("grammars")]),
        .target(name: "Blinky", dependencies: ["CBlinky"], path: "swift/Blinky"),
        module("CBlinkyLarge", "large"),
        module("CBlinkyLsp", "lsp"),
        module("CBlinkyTogether", "together"),
        module("CBlinkyVim", "vim"),
        .executableTarget(name: "blinky-example", dependencies: ["Blinky"], path: "examples/swift"),
        .testTarget(name: "BlinkyTests",
            dependencies: ["Blinky", "CBlinky", "CBlinkyLarge", "CBlinkyLsp", "CBlinkyTogether",
                "CBlinkyVim"],
            path: "tests/swift", exclude: ["samples"]),
    ],
    cLanguageStandard: .c11)
