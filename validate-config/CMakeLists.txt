find_package(Qt6 REQUIRED COMPONENTS Core)
find_package(nlohmann_json_schema_validator REQUIRED)

qt_add_executable(gonnect-validate-config
    main.cpp
    ${PROJECT_SOURCE_DIR}/src/ConfdReader.h
    ${PROJECT_SOURCE_DIR}/src/ConfdReader.cpp
    ${PROJECT_SOURCE_DIR}/src/ConfigValidator.h
    ${PROJECT_SOURCE_DIR}/src/ConfigValidator.cpp
)

qt_add_resources(gonnect-validate-config "config-schema"
    PREFIX "/"
    BASE "${PROJECT_SOURCE_DIR}/specs"
    FILES "${PROJECT_SOURCE_DIR}/specs/config-schema.json"
)

target_include_directories(gonnect-validate-config
    PRIVATE
        ${PROJECT_SOURCE_DIR}/src
)

target_link_libraries(gonnect-validate-config
    PRIVATE
        Qt6::Core
        nlohmann_json_schema_validator::validator
)

include(GNUInstallDirs)

install(TARGETS gonnect-validate-config
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)
