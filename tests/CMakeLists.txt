cmake_minimum_required(VERSION 3.24)
project(NoPenaltyTests LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(REPO_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/..")

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
# The host-testable sources. Pure src/ files belong here; *Glue.cpp and NoPenalty*.cpp do not.
set(SOURCES
    "${REPO_ROOT}/src/nopenalty/Watch.cpp"
    "${REPO_ROOT}/src/nopenalty/ExitGuard.cpp"
    "${REPO_ROOT}/src/nopenalty/PendingExit.cpp"
    "${REPO_ROOT}/src/nopenalty/SafehouseArrival.cpp"
    "${REPO_ROOT}/src/nopenalty/Territory.cpp"
    "${REPO_ROOT}/src/nopenalty/Tools.cpp"
    "${REPO_ROOT}/src/nopenalty/ItemLog.cpp"
    "${REPO_ROOT}/src/nopenalty/PauseRestart.cpp"
    "${REPO_ROOT}/src/nopenalty/QuickStart.cpp"
    "${REPO_ROOT}/src/nopenalty/SafehouseExit.cpp"
    "${REPO_ROOT}/src/nopenalty/DialogText.cpp"
    "${REPO_ROOT}/src/nopenalty/Inflate.cpp"
    "${REPO_ROOT}/src/nopenalty/HardcoreToggle.cpp"
    "${REPO_ROOT}/src/nopenalty/PrestigeRestart.cpp"
    "${REPO_ROOT}/src/nopenalty/DeathRestart.cpp"
    "${REPO_ROOT}/src/nopenalty/Update.cpp"
    "${REPO_ROOT}/src/nopenalty/BugReport.cpp"
    "${REPO_ROOT}/src/common/Guid.cpp"
    "${REPO_ROOT}/src/common/PatchPackage.cpp"
    "${REPO_ROOT}/src/common/Scene.cpp"
    "${REPO_ROOT}/src/common/Text.cpp"
)

add_executable(np_tests ${SOURCES} ${TEST_SOURCES})
# The ExitGuard race tests and a ScreenNotice test use std::thread.
find_package(Threads REQUIRED)
target_link_libraries(np_tests PRIVATE Threads::Threads)

# Sanitizer build (scripts/test.sh passes NP_SANITIZE through; CI runs address,undefined and thread).
set(NP_SANITIZE "" CACHE STRING "Sanitizers for np_tests: empty, address,undefined or thread")
set_property(CACHE NP_SANITIZE PROPERTY STRINGS "" "address,undefined" "thread")
if (NP_SANITIZE)
    if (NOT NP_SANITIZE MATCHES "^(address,undefined|thread)$")
        message(FATAL_ERROR "NP_SANITIZE must be empty, address,undefined or thread (got '${NP_SANITIZE}')")
    endif ()
    target_compile_options(np_tests PRIVATE -fsanitize=${NP_SANITIZE} -fno-omit-frame-pointer)
    target_link_options(np_tests PRIVATE -fsanitize=${NP_SANITIZE} -fno-omit-frame-pointer)
endif ()
target_include_directories(np_tests PRIVATE
    "${REPO_ROOT}/src/nopenalty"
    "${REPO_ROOT}/src/common"
)
target_include_directories(np_tests SYSTEM PRIVATE "${REPO_ROOT}/third_party/devpkg/include")
target_compile_options(np_tests PRIVATE -Wall -Wextra -Werror)
