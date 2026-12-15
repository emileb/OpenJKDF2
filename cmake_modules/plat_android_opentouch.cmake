# Android via the OpenTouch app host (Psi Touch). Gradle's CMake pulls this tree
# in with add_subdirectory() from the app's wrapper module, which hands us SDL3,
# SDL3_mixer, OpenAL, the touch controls and SAFFAL as prebuilt IMPORTED targets. Nothing
# under lib/ is built. This is separate from plat_android_arm64.cmake, the
# standalone APK in packaging/android-project.
#
# The wrapper must set before add_subdirectory():
#   OPENTOUCH_SDL3_LIBRARY / OPENTOUCH_SDL3_INCLUDE_DIR
#   OPENTOUCH_SDL3_MIXER_LIBRARY / OPENTOUCH_SDL3_MIXER_INCLUDE_DIR
#   OPENTOUCH_OPENAL_LIBRARY / OPENTOUCH_OPENAL_INCLUDE_DIR   (the AL/ dir itself)
#   OPENTOUCH_CLIBS_DIR / OPENTOUCH_TOUCH_CONTROLS_DIR
# and define the IMPORTED targets `touchcontrols` and `saffal`.

macro(plat_initialize)
    message(STATUS "Targeting Android (OpenTouch)")

    if(NOT ANDROID_ABI STREQUAL "arm64-v8a" AND NOT ANDROID_ABI STREQUAL "armeabi-v7a")
        message(FATAL_ERROR "OpenJKDF2 on OpenTouch supports arm64-v8a and armeabi-v7a, got ${ANDROID_ABI}")
    endif()

    # lib<BIN_NAME>.so is what the app's GameEngine.loadLibs loads.
    set(BIN_NAME "openjkdf2")

    # The engine is natively 32-bit (decompiled x86); ARCH_64BIT only for arm64.
    if(ANDROID_ABI STREQUAL "arm64-v8a")
        add_definitions(-DARCH_64BIT)
        set(TARGET_ANDROID_ARM64 TRUE)
    endif()
    add_definitions(-DTARGET_ANDROID)
    add_definitions(-DTARGET_OPENTOUCH)
    add_definitions(-DLINUX)

    set(TARGET_USE_SDL2 TRUE)
    set(TARGET_USE_OPENGL TRUE)
    set(TARGET_USE_OPENAL TRUE)
    set(TARGET_USE_LIBSMACKER TRUE)
    set(TARGET_USE_LIBSMUSHER TRUE)
    set(TARGET_POSIX TRUE)
    set(TARGET_NO_BLOBS TRUE)
    set(TARGET_USE_PHYSFS FALSE)
    set(TARGET_USE_CURL FALSE)
    set(TARGET_USE_GAMENETWORKINGSOCKETS FALSE)
    set(TARGET_BUILD_TESTS FALSE)
    set(TARGET_FIND_OPENAL FALSE)
    set(TARGET_CAN_JKGM TRUE) # libpng: libtouchcontrols.so exports it, headers from MobileTouchControls
    set(OPENJKDF2_NO_ASAN TRUE)
    set(TARGET_ANDROID TRUE)

    # Stand in for build_sdl.cmake / build_openal.cmake (skipped by
    # config_platform_deps.cmake on this platform).
    add_library(SDL::SDL SHARED IMPORTED)
    set_target_properties(SDL::SDL PROPERTIES IMPORTED_LOCATION "${OPENTOUCH_SDL3_LIBRARY}")
    # Both the SDL3/ dir (our bare `#include <SDL.h>`) and its parent (`<SDL3/SDL.h>`).
    set(SDL_INCLUDE_DIRS "${OPENTOUCH_SDL3_INCLUDE_DIR}/SDL3" "${OPENTOUCH_SDL3_INCLUDE_DIR}")
    # Music: the app's libSDL3_mixer.so; the engine writes `#include <SDL_mixer.h>`.
    add_library(SDL::Mixer SHARED IMPORTED)
    set_target_properties(SDL::Mixer PROPERTIES IMPORTED_LOCATION "${OPENTOUCH_SDL3_MIXER_LIBRARY}")
    set(SDL_MIXER_INCLUDE_DIRS "${OPENTOUCH_SDL3_MIXER_INCLUDE_DIR}/SDL3_mixer" "${OPENTOUCH_SDL3_MIXER_INCLUDE_DIR}")

    add_library(OpenAL::OpenAL SHARED IMPORTED)
    set_target_properties(OpenAL::OpenAL PROPERTIES IMPORTED_LOCATION "${OPENTOUCH_OPENAL_LIBRARY}")
    set(OPENAL_FOUND TRUE)
    set(OPENAL_COMPILING_FROM_SRC FALSE)
    set(OPENAL_INCLUDE_DIR "${OPENTOUCH_OPENAL_INCLUDE_DIR}")
    set(OPENAL_LIBRARY OpenAL::OpenAL)

    set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -std=c11 -fshort-wchar -Werror=implicit-function-declaration -Wno-unused-variable -Wno-parentheses")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fshort-wchar")
    add_link_options(-fshort-wchar)

    if(ANDROID_ABI STREQUAL "armeabi-v7a")
        # Decompiled code reads file data through cast pointers; keep LDRD/LDM off possibly misaligned addresses.
        set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -mllvm -arm-assume-misaligned-load-store")
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -mllvm -arm-assume-misaligned-load-store")
    endif()
endmacro()

macro(plat_specific_deps)
    set(SDL2_COMMON_LIBS SDL::SDL SDL::Mixer OpenAL::OpenAL)
endmacro()

macro(plat_link_and_package)
    target_link_libraries(sith_engine PRIVATE ${SDL2_COMMON_LIBS} GLESv3 EGL log android z dl)
    target_link_libraries(sith_engine PRIVATE nlohmann_json::nlohmann_json)
    # jkgm texture packs: png_* resolve from libtouchcontrols.so (linked below), the same libpng 1.6.22.
    target_include_directories(sith_engine PRIVATE ${OPENTOUCH_TOUCH_CONTROLS_DIR}/libpng)

    # OpenTouch glue: the JNI bridge and touch layer from Clibs_OpenTouch plus this
    # engine's own Portable* implementation and touch layout under mobile/.
    # mobile/ goes ahead of the Clibs dir so the shared touch_interface_base.cpp and
    # JNI glue resolve this engine's touch_interface.h (see the Psi Touch CLAUDE.md).
    target_sources(${BIN_NAME} PRIVATE
        ${PROJECT_SOURCE_DIR}/mobile/game_interface.cpp
        ${PROJECT_SOURCE_DIR}/mobile/touch_interface_openjkdf2.cpp
        ${OPENTOUCH_CLIBS_DIR}/psi/android_jni.cpp
        ${OPENTOUCH_CLIBS_DIR}/touch_interface_base.cpp
        ${OPENTOUCH_CLIBS_DIR}/LogWritter.c
        ${OPENTOUCH_CLIBS_DIR}/fts.c
        ${OPENTOUCH_CLIBS_DIR}/rand.c
    )
    # ENGINE_NAME names the touch-control layout XML files.
    target_compile_definitions(${BIN_NAME} PRIVATE ENGINE_NAME="openjkdf2" USE_SDL3)
    target_include_directories(${BIN_NAME} PRIVATE
        ${PROJECT_SOURCE_DIR}/mobile
        ${OPENTOUCH_CLIBS_DIR}
        ${OPENTOUCH_TOUCH_CONTROLS_DIR}
    )
    target_link_libraries(${BIN_NAME} PRIVATE touchcontrols saffal log GLESv3 EGL)
endmacro()
