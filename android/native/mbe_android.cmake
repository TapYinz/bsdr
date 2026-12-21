# Use a private archive even with a shared developer prefix. Never edit the SDK.
get_target_property(mbe_input mbe_neo::mbe_static IMPORTED_LOCATION_RELEASE)
set(mbe_android "${CMAKE_CURRENT_BINARY_DIR}/libmbe-bsdr.a")
configure_file("${mbe_input}" "${mbe_android}" COPYONLY)
find_program(BSDR_AR NAMES llvm-ar ar REQUIRED)
execute_process(COMMAND "${BSDR_AR}" t "${mbe_android}" OUTPUT_VARIABLE members
                COMMAND_ERROR_IS_FATAL ANY)
string(REPLACE "\n" ";" members "${members}")
list(FILTER members INCLUDE REGEX "^tetra_")
if(members)
    execute_process(COMMAND "${BSDR_AR}" d "${mbe_android}" ${members}
                    COMMAND_ERROR_IS_FATAL ANY)
endif()
get_target_property(mbe_target mbe_neo::mbe_static ALIASED_TARGET)
if(NOT mbe_target)
    set(mbe_target mbe_neo::mbe_static)
endif()
set_property(TARGET ${mbe_target} PROPERTY IMPORTED_LOCATION_RELEASE "${mbe_android}")
