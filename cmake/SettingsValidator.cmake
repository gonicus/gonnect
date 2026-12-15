set(OUTPUT_FILE "${PROJECT_BINARY_DIR}/src/ConfigSections.cpp")

if(NOT EXISTS ${OUTPUT_FILE})
    message(STATUS "Creating settings validator from documentation")    
    set(SAMPLE_CONFIG "${PROJECT_SOURCE_DIR}/docs/modules/ROOT/examples/sample.conf")
    set(sections "")
    set(section "")

    file(STRINGS "${SAMPLE_CONFIG}" input_lines)

    foreach(line IN LISTS input_lines)
        if(line MATCHES "^#?[ \t]*\\[")
            string(REGEX REPLACE "^.*\\[([^]]+)\\].*$" "\\1" section "${line}")
        elseif(NOT "${section}" STREQUAL "" AND line MATCHES "^#?[ \t]*[^=#]+=")
            string(REGEX REPLACE "^#?[ \t]*([^=]+)=.*$" "\\1" key "${line}")
            set(sections "${sections}\n        \"${section}/${key}\",")
        else()
        message(${section} ${line})
        endif()
    endforeach()

    set(SECTIONS "${sections}")

    configure_file(${PROJECT_SOURCE_DIR}/src/ConfigSections.cpp.in ${PROJECT_BINARY_DIR}/src/ConfigSections.cpp @ONLY)
endif()
