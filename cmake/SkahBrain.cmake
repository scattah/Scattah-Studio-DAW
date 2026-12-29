# Sk@H's AI brain (Scattah Studio 0.6, ui/SkahMind): llama.cpp's llama-server, built with the app and put in its
# bundle (Contents/Helpers/llm on a Mac; an "llm" folder next to the program elsewhere). llama.cpp is MIT (C++17 /
# GGML), pinned to one release; its ggml is linked in statically, so the server needs nothing else. It serves only
# 127.0.0.1 with a key made for each run. The model (Qwen3.5, Apache-2.0, ~2.7 GB) is not part of the build: the app
# downloads it once, after the person agrees.
#
# -DSCATTAH_SKAH_BRAIN=OFF builds the app without it (Sk@H then uses its quick built-in rules, or Claude with a key).

include(ExternalProject)

set(SKAH_LLAMA_REPO "https://github.com/ggml-org/llama.cpp.git")
set(SKAH_LLAMA_COMMIT "e7cf044795a45a80a7882f2399a462ab7135e521") # release b13793, 29 December 2026

set(skah_llama_args
    -DCMAKE_BUILD_TYPE=Release
    -DBUILD_SHARED_LIBS=OFF
    -DGGML_NATIVE=OFF               # (CI builds for another CPU than its own)
    -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_EXAMPLES=OFF -DLLAMA_BUILD_APP=OFF
    -DLLAMA_BUILD_TOOLS=ON -DLLAMA_BUILD_SERVER=ON
    -DLLAMA_BUILD_UI=OFF -DLLAMA_USE_PREBUILT_UI=OFF   # (no web chat page: the app is the only client)
    -DLLAMA_OPENSSL=OFF -DLLAMA_CONNECT=OFF)            # (no downloads from the server: the app fetches the model)
if(APPLE)
    list(APPEND skah_llama_args
        -DCMAKE_OSX_DEPLOYMENT_TARGET=${CMAKE_OSX_DEPLOYMENT_TARGET}
        -DGGML_BLAS=ON -DGGML_BLAS_VENDOR=Apple    # (Accelerate)
        -DGGML_OPENMP=OFF)                         # (GGML's own threads: no libomp to bundle)
    if(CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
        # Intel Macs: CPU only; Haswell and newer (2013 on) vector units
        list(APPEND skah_llama_args -DCMAKE_OSX_ARCHITECTURES=x86_64 -DGGML_METAL=OFF
             -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON)
    elseif(CMAKE_OSX_ARCHITECTURES)
        list(APPEND skah_llama_args "-DCMAKE_OSX_ARCHITECTURES=${CMAKE_OSX_ARCHITECTURES}")
    endif()
elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|amd64")
    list(APPEND skah_llama_args -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_OPENMP=OFF)
endif()
if(CMAKE_C_COMPILER_LAUNCHER)
    list(APPEND skah_llama_args -DCMAKE_C_COMPILER_LAUNCHER=${CMAKE_C_COMPILER_LAUNCHER} -DCMAKE_CXX_COMPILER_LAUNCHER=${CMAKE_CXX_COMPILER_LAUNCHER})
endif()

set(skah_llama_bin "${CMAKE_BINARY_DIR}/skah-llama/build")
ExternalProject_Add(skah_llama
    GIT_REPOSITORY ${SKAH_LLAMA_REPO}
    GIT_TAG ${SKAH_LLAMA_COMMIT}
    GIT_SHALLOW OFF
    GIT_PROGRESS OFF
    UPDATE_DISCONNECTED ON
    PREFIX "${CMAKE_BINARY_DIR}/skah-llama"
    BINARY_DIR "${skah_llama_bin}"
    CMAKE_ARGS ${skah_llama_args}
    BUILD_COMMAND ${CMAKE_COMMAND} --build <BINARY_DIR> --config Release --target llama-server
    INSTALL_COMMAND ""
    BUILD_BYPRODUCTS "${skah_llama_bin}/bin/llama-server"
    LOG_CONFIGURE ON LOG_BUILD ON LOG_OUTPUT_ON_FAILURE ON)

add_dependencies(LYNX skah_llama)
if(APPLE)
    set(skah_llama_dest "$<TARGET_BUNDLE_CONTENT_DIR:LYNX>/Helpers/llm")
else()
    set(skah_llama_dest "$<TARGET_FILE_DIR:LYNX>/llm")
endif()
if(WIN32)
    set(skah_llama_built "${skah_llama_bin}/bin/Release/llama-server.exe")
else()
    set(skah_llama_built "${skah_llama_bin}/bin/llama-server")
endif()
add_custom_command(TARGET LYNX POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${skah_llama_dest}"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${skah_llama_built}" "${skah_llama_dest}/"
    COMMENT "Sk@H's AI brain: llama-server into the app")
