cmake_minimum_required(VERSION 3.16)
project(cacardp VERSION 1.0.0 LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(PkgConfig REQUIRED)

pkg_check_modules(FREERDP REQUIRED freerdp3 freerdp-client3)
pkg_check_modules(WINPR REQUIRED winpr3)
pkg_check_modules(CACA REQUIRED caca)

# OCR support (optional)
find_package(PkgConfig REQUIRED)
pkg_check_modules(TESSERACT tesseract)
pkg_check_modules(LEPTONICA lept)

if(TESSERACT_FOUND AND LEPTONICA_FOUND)
    message(STATUS "Tesseract OCR found - enabling OCR support")
    add_definitions(-DHAVE_TESSERACT)
else()
    message(STATUS "Tesseract OCR not found - OCR support disabled")
endif()

add_executable(cacardp
    src/main.cpp
    src/rdp_client.cpp
    src/ascii_renderer.cpp
    src/zoom_manager.cpp
    src/ocr_text_extractor.cpp
)

target_include_directories(cacardp PRIVATE
    include
    ${FREERDP_INCLUDE_DIRS}
    ${WINPR_INCLUDE_DIRS}
    ${CACA_INCLUDE_DIRS}
)

if(TESSERACT_FOUND AND LEPTONICA_FOUND)
    target_include_directories(cacardp PRIVATE
        ${TESSERACT_INCLUDE_DIRS}
        ${LEPTONICA_INCLUDE_DIRS}
    )
endif()

target_link_libraries(cacardp
    ${FREERDP_LIBRARIES}
    ${WINPR_LIBRARIES}
    ${CACA_LIBRARIES}
)

if(TESSERACT_FOUND AND LEPTONICA_FOUND)
    target_link_libraries(cacardp
        ${TESSERACT_LIBRARIES}
        ${LEPTONICA_LIBRARIES}
    )
endif()

target_compile_options(cacardp PRIVATE
    ${FREERDP_CFLAGS_OTHER}
    ${WINPR_CFLAGS_OTHER}
    ${CACA_CFLAGS_OTHER}
)

if(TESSERACT_FOUND AND LEPTONICA_FOUND)
    target_compile_options(cacardp PRIVATE
        ${TESSERACT_CFLAGS_OTHER}
        ${LEPTONICA_CFLAGS_OTHER}
    )
endif()