cmake_minimum_required(VERSION 3.22)
file(READ "${CMAKE_CURRENT_BINARY_DIR}/krom-source.txt" origin)
file(READ "${origin}/cmake/CheckCompiledAddonDependencies.cmake" script)
# Parent builds prefix all Ninja paths with the binary subdirectory.
string(REPLACE "^CMakeFiles/" "^upstream/CMakeFiles/" script "${script}")
get_filename_component(parent "${CMAKE_CURRENT_BINARY_DIR}" DIRECTORY)
string(REPLACE "COMMAND \"\${ninja}\" -t deps" "COMMAND \"\${ninja}\" -C \"${parent}\" -t deps" script "${script}")
cmake_language(EVAL CODE "${script}")