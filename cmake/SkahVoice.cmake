# Sk@H's ears (Scattah Studio 0.6, ui/SkahVoice): whisper.cpp's whisper-cli, built with the app and put in its bundle
# (Contents/Helpers/voice on a Mac; a "voice" folder next to the program elsewhere). whisper.cpp is MIT (C++17 / GGML),
# pinned to one release; its ggml is linked in statically. The model (Whisper base.en, MIT, 148 MB) is not part of the
# build: the app downloads it once, after the person agrees. Sk@H speaks with the Mac's own voice (/usr/bin/say).
#
# -DSCATTAH_SKAH_VOICE=OFF builds the app without it (Sk@H then can't hear; it still speaks).

include(ExternalProject)

set(SKAH_WHISPER_REPO "https://github.com/ggml-org/whisper.cpp.git")
set(SKAH_WHISPER_COMMIT "96ec4d9823e9d0211944172da35f9f29134af990") # release v1.9.6, 23 November 2026

set(skah_whisper_args
    -DCMAKE_BUILD_TYPE=Release
    -DBUILD_SHARED_LIBS=OFF
    -DGGML_NATIVE=OFF               # (CI builds for another CPU than its own)
    -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_EXAMPLES=ON -DWHISPER_BUILD_SERVER=OFF
    -DWHISPER_SDL2=OFF -DWHISPER_CURL=OFF)
if(APPLE)
    list(APPEND skah_whisper_args
        -DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}
        -DGGML_BLAS=ON -DGGML_BLAS_VENDOR=Apple    # (Accelerate)
        -DGGML_OPENMP=OFF)                         # (GGML's own threads: no libomp to bundle)
    if(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
        # Intel Macs: CPU only; Haswell and newer (2013 on) vector units
        list(APPEND skah_whisper_args -DCMAKE_OSX_ARCHITECTURES=x86_64 -DGGML_METAL=OFF
             -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON)
    elseif(CMAKE_OSX_ARCHITECTURES)
        list(APPEND skah_whisper_args "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}")
    endif()
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
    list(APPEND skah_whisper_args -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_OPENMP=OFF)
endif()
if(CMAKE_C_COMPILER_LAUNCHER)
    list(APPEND skah_whisper_args -DCMAKE_C_COMPILER_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER} -DCMAKE_CXX_COMPILER_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER})
endif()

set(skah_whisper_bin "${CMAKE_BINARY_DIR}/skah-whisper/build")
ExternalProject_Add(skah_whisper
    GIT_REPOSITORY ${SKAH_WHISPER_REPO}
    GIT_TAG ${SKAH_WHISPER_COMMIT}
    GIT_SHALLOW OFF
    GIT_PROGRESS OFF
    UPDATE_DISCONNECTED ON
    PREFIX "${CMAKE_BINARY_DIR}/skah-whisper"
    BINARY_DIR "${skah_whisper_bin}"
    CMAKE_ARGS ${skah_whisper_args}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release --target whisper-cli
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${skah_whisper_bin}/bin/whisper-cli"
    LOG_CONFIGURE ON LOG_BUILD ON LOG_OUTPUT_ON_FAILURE ON)

add_dependencies(LYNX skah_whisper)
if(APPLE)
    set(skah_whisper_dest "$<TARGET_BUNDLE_CONTENT_DIR:LYNX>/Helpers/voice")
else()
    set(skah_whisper_dest "$<TARGET_FILE_DIR:LYNX>/voice")
endif()
if(WIN32)
    set(skah_whisper_built "${skah_whisper_bin}/bin/Release/whisper-cli.exe")
else()
    set(skah_whisper_built "${skah_whisper_bin}/bin/whisper-cli")
endif()
add_custom_command(TARGET LYNX POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${skah_whisper_dest}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${skah_whisper_built}" "${skah_whisper_dest}/"
    COMMENT "Sk@H's ears: whisper-cli into the app")
