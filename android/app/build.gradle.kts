// The app wraps the same C code as the PC version (../../CMakeLists.txt). The native build
// reuses the libraries the PC build already downloaded (../../build/_deps), the translated game
// code (../../generated) and the Musashi opcode tables (../../build/musashi_gen), so build the PC
// version first.
//
// Two versions of the app:
//   native  (assembleNativeDebug)  the translated game code is built in. It contains game code
//                                  derived from the ROM: for your own devices only.
//   byorom  (assembleByoromDebug)  "bring your own ROM": none of the game is in it; it runs the
//                                  player's own ROM on the 68000 interpreter. Can be given to
//                                  others; they choose their own ROM file on first launch.
plugins {
    id("com.android.application")
}

val repo = rootDir.parentFile
val deps = File(repo, "build/_deps")

android {
    namespace = "org.paperboyrecomp.game"
    compileSdk = 36
    ndkVersion = "30.0.16248370"

    defaultConfig {
        applicationId = "org.paperboyrecomp.game"
        minSdk = 24
        targetSdk = 36
        versionCode = 1
        versionName = "0.1"
        ndk {
            abiFilters += listOf("arm64-v8a")
        }
        externalNativeBuild {
            cmake {
                arguments += listOf(
                    "-DANDROID_STL=c++_shared",
                    "-DFETCHCONTENT_FULLY_DISCONNECTED=ON",
                    "-DFETCHCONTENT_SOURCE_DIR_SDL2=" + File(deps, "sdl2-src").path.replace('\\', '/'),
                    "-DFETCHCONTENT_SOURCE_DIR_MUSASHI=" + File(deps, "musashi-src").path.replace('\\', '/'),
                    "-DFETCHCONTENT_SOURCE_DIR_Z80CORE=" + File(deps, "z80core-src").path.replace('\\', '/'),
                    "-DFETCHCONTENT_SOURCE_DIR_YMFM=" + File(deps, "ymfm-src").path.replace('\\', '/'),
                )
            }
        }
    }

    externalNativeBuild {
        cmake {
            path = File(repo, "CMakeLists.txt")
            version = "3.31.6"
        }
    }

    sourceSets {
        getByName("main") {
            // SDL's own Java side (zlib licence), straight from the SDL source the PC build fetched
            java.directories.add(File(deps, "sdl2-src/android-project/app/src/main/java").path)
        }
    }

    flavorDimensions += "rom"
    productFlavors {
        create("native") {
            dimension = "rom"
            manifestPlaceholders["appLabel"] = "Paperboy"
        }
        create("byorom") {
            dimension = "rom"
            applicationIdSuffix = ".byorom"
            versionNameSuffix = "-byorom"
            manifestPlaceholders["appLabel"] = "Paperboy (BYO ROM)"
            externalNativeBuild {
                cmake {
                    arguments += "-DPB_NO_GAME_CODE=ON"
                }
            }
        }
    }

    buildTypes {
        getByName("release") {
            isMinifyEnabled = false
        }
    }
}
