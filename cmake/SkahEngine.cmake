# Sk@H Music Engine (Scattah Studio 0.5, ui/SkahGen): acestep.cpp's ace-lm and ace-synth, built with the app and put
# in its bundle (Contents/Helpers/ace on a Mac; an "ace" folder next to the program elsewhere). acestep.cpp is MIT
# (C++17 / GGML), pinned to one commit; its ggml is linked in statically, so the two programs need nothing else.
# The models (~3.3 GB) are not part of the build: the app downloads them once, after the person agrees.
#
# -DSCATTAH_SKAH_ENGINE=OFF builds the app without it (Sk@H then says the engine isn't in this build).

include(ExternalProject)

set(SKAH_ACE_REPO "https://github.com/ServeurpersoCom/acestep.cpp.git")
set(SKAH_ACE_COMMIT "dea01b490beb0a58dfd6d4b8d37bfb8392236176") # 14 December 2026 (ggml 9b044a1)

set(skah_ace_args
    -DCMAKE_BUILD_TYPE=Release
    -DBUILD_SHARED_LIBS=OFF
    -DGGML_NATIVE=OFF               # (CI builds for another CPU than its own)
    -DGGML_BUILD_TESTS=OFF
    -DGGML_BUILD_EXAMPLES=OFF)
if(APPLE)
    list(APPEND skah_ace_args
        -DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}
        -DGGML_BLAS=ON -DGGML_BLAS_VENDOR=Apple    # (Accelerate)
        -DGGML_OPENMP=OFF)                         # (GGML's own threads: no libomp to bundle)
    if(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
        # Intel Macs: CPU only (GGML's Metal backend is for Apple silicon); Haswell and newer (2013 on) vector units
        list(APPEND skah_ace_args -DCMAKE_OSX_ARCHITECTURES=x86_64 -DGGML_METAL=OFF
             -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON)
    elseif(CMAKE_OSX_ARCHITECTURES)
        list(APPEND skah_ace_args "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}")
    endif()
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
    list(APPEND skah_ace_args -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON)
endif()
if(CMAKE_C_COMPILER_LAUNCHER)
    list(APPEND skah_ace_args -DCMAKE_C_COMPILER_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER} -DCMAKE_CXX_COMPILER_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER})
endif()

set(skah_ace_bin "${CMAKE_BINARY_DIR}/skah-ace/build")
ExternalProject_Add(skah_ace
    GIT_REPOSITORY ${SKAH_ACE_REPO}
    GIT_TAG ${SKAH_ACE_COMMIT}
    GIT_SUBMODULES_RECURSE ON
    GIT_PROGRESS OFF
    UPDATE_DISCONNECTED ON
    PREFIX "${CMAKE_BINARY_DIR}/skah-ace"
    BINARY_DIR "${skah_ace_bin}"
    CMAKE_ARGS ${skah_ace_args}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release --target ace-lm ace-synth
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${skah_ace_bin}/ace-lm" "${skah_ace_bin}/ace-synth"
    LOG_CONFIGURE ON LOG_BUILD ON LOG_OUTPUT_ON_FAILURE ON)

add_dependencies(LYNX skah_ace)
if(APPLE)
    set(skah_ace_dest "$<TARGET_BUNDLE_CONTENT_DIR:LYNX>/Helpers/ace")
else()
    set(skah_ace_dest "$<TARGET_FILE_DIR:LYNX>/ace")
endif()
if(WIN32)
    set(skah_exe ".exe")
    set(skah_ace_built "${skah_ace_bin}/Release")
else()
    set(skah_exe "")
    set(skah_ace_built "${skah_ace_bin}")
endif()
add_custom_command(TARGET LYNX POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${skah_ace_dest}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${skah_ace_built}/ace-lm${skah_exe}" "${skah_ace_built}/ace-synth${skah_exe}" "${skah_ace_dest}/"
    COMMENT "Sk@H Music Engine: ace-lm and ace-synth into the app")
