cmake_minimum_required(VERSION 3.7)
project(Filters)

include(filters.cmake)

add_definitions(-fpic)

SET(LIBJPEGXS_SRC
        ${CMAKE_CURRENT_SOURCE_DIR}/dec_jxs.c
        ${CMAKE_CURRENT_SOURCE_DIR}/jxs_decode.c
        ${CMAKE_CURRENT_SOURCE_DIR}/jxs_stubs.c
)

# libSvtJpegxs.a is Intel's SVT-JPEG-XS built with svt-jpeg-xs.patch
# (third_parties/build_thirdparties.sh): portable C paths, plus a synchronous
# decoder that runs the pipeline's stages on the caller's thread.
SET(LIBJPEGXS_LIBS
        ${CMAKE_CURRENT_SOURCE_DIR}/lib/libSvtJpegxs.a
)

SET(LIBJPEGXS_INC
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/include/svt-jpegxs
)

add_filter(libjpegxs
        "${LIBJPEGXS_SRC}"
        "${LIBJPEGXS_LIBS}"
        []
        ""
        "${LIBJPEGXS_INC}"
        ""
        "1")
