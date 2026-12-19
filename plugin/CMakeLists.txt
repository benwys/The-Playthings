set(DFHACK_ROOT "" CACHE PATH "Directory with sdk/, headers/ and classic/ (tools/build-release.sh)")
set(dfhack_SOURCE_DIR "${DFHACK_ROOT}/sdk")
set(library "${dfhack_SOURCE_DIR}/library")
find_package(Git REQUIRED)
find_package(fmt 12 CONFIG REQUIRED)
set(DFHACK_VERSION "53.17-r1")
configure_file("${library}/git-describe.cmake.in" git-describe.cmake @ONLY)
include("${CMAKE_CURRENT_BINARY_DIR}/git-describe.cmake")
if(NOT DFHACK_GIT_COMMIT STREQUAL "3bc63a220af608e1cf20b123dc45bc0a22e296ab"
   OR NOT DFHACK_GIT_XML_MATCH OR NOT EXISTS "${DFHACK_ROOT}/headers/df/world.h")
    message(FATAL_ERROR "Prepare the SDK, XML and generated headers with tools/prepare.sh")
endif()

add_library(fpp MODULE fpp.cpp ../adapter/df53/map.cpp "${library}/DFHackVersion.cpp")
set_target_properties(fpp PROPERTIES PREFIX "" SUFFIX ".plug.so"
    CXX_VISIBILITY_PRESET hidden INSTALL_RPATH "$ORIGIN/..")
target_include_directories(fpp SYSTEM PRIVATE "${DFHACK_ROOT}/headers" "${library}/include" "${library}/include/df"
    "${dfhack_SOURCE_DIR}/depends/lua/include")
target_compile_definitions(fpp PRIVATE LINUX_BUILD USE_FMTLIB)
set_source_files_properties("${library}/DFHackVersion.cpp" PROPERTIES COMPILE_DEFINITIONS
    "DFHACK_VERSION=\"53.17-r1\";DF_VERSION=\"53.17\";DFHACK_RELEASE=\"r1\";DFHACK_ABI_VERSION=2;DFHACK_RUN_URL=\"\"")
target_link_libraries(fpp PRIVATE fpp_core "${DFHACK_ROOT}/classic/hack/libdfhack.so" fmt::fmt
    ${CMAKE_DL_LIBS})
target_link_options(fpp PRIVATE -Wl,-z,defs)
install(TARGETS fpp LIBRARY DESTINATION hack/plugins)
