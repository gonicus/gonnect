set(SAMPLE_CONFIG "${PROJECT_SOURCE_DIR}/docs/modules/ROOT/examples/sample.conf")
set(OUTPUT_FILE "${PROJECT_BINARY_DIR}/src/ConfigSections.cpp")

# CMake neu konfigurieren, wenn sich sample.conf ändert
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${SAMPLE_CONFIG}"
)

message(STATUS "Creating settings validator from documentation")
set(SAMPLE_CONFIG "${PROJECT_SOURCE_DIR}/docs/modules/ROOT/examples/sample.conf")
set(sections "")

file(STRINGS "${SAMPLE_CONFIG}" input_lines)

foreach(line IN LISTS input_lines)
    if(line MATCHES "^#\\[")
        string(REGEX REPLACE "^.*\\[([^]]+)\\].*$" "\\1" section "${line}")
    elseif(line MATCHES "^#[a-zA-Z0-9_-]+=")
        string(REGEX REPLACE "^#([^=]+)=.*$" "\\1" key "${line}")
        set(sections "${sections}\n        \"${section}/${key}\",")
    endif()
endforeach()

set(SECTIONS "${sections}")

configure_file(${PROJECT_SOURCE_DIR}/src/ConfigSections.cpp.in ${PROJECT_BINARY_DIR}/src/ConfigSections.cpp @ONLY)
