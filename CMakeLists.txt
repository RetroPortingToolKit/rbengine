cmake_minimum_required(VERSION 3.16)
project(retcomm_rbengine VERSION 0.1.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(RBE_BUILD_TESTS "Build unit tests" ON)

# No dependencies. The admission scheduler, hash-confirm, input history and
# the RB_POST tip filter moved to recomp-net, because every decision they make
# is about peers; what is left here works with netplay compiled out, so an
# engine's offline rewind can link this library instead of cherry-picking
# rbe_snap_ring.c as a bare source file.

set(RBE_SOURCES
  src/snap/rbe_snap_ring.c
  src/util/rbe_mono_ms.c
)

add_library(retcomm_rbengine STATIC ${RBE_SOURCES})
add_library(retcomm_rbengine::retcomm_rbengine ALIAS retcomm_rbengine)

target_include_directories(retcomm_rbengine
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

target_compile_definitions(retcomm_rbengine PRIVATE
  $<$<PLATFORM_ID:Windows>:_CRT_SECURE_NO_WARNINGS>
)
if(UNIX)
  target_compile_definitions(retcomm_rbengine PRIVATE
    _POSIX_C_SOURCE=200809L
    _DEFAULT_SOURCE
  )
endif()

if(MSVC)
  target_compile_options(retcomm_rbengine PRIVATE /W4)
else()
  target_compile_options(retcomm_rbengine PRIVATE -Wall -Wextra -Wpedantic)
endif()

# ---- exec_fiber: snapshottable game fiber (optional, separate target) -------
# Linked only by engines that run their game on a coroutine. Exists where
# minicoro has an assembly context switch; elsewhere the target is absent and
# an engine keeps its direct-call model (see exec_fiber.h).
set(_rbe_fiber_arch_ok OFF)
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|aarch64|arm64|ARM64|armv7.*|arm)$"
   AND (WIN32 OR UNIX))
  set(_rbe_fiber_arch_ok ON)
endif()
if(WIN32 AND CMAKE_SIZEOF_VOID_P EQUAL 4)
  set(_rbe_fiber_arch_ok OFF)   # minicoro's Win32 asm path is x64 only
endif()
option(RBE_BUILD_EXEC_FIBER "Build retcomm_rbengine_fiber (snapshottable fiber)" ${_rbe_fiber_arch_ok})

if(RBE_BUILD_EXEC_FIBER)
  add_library(retcomm_rbengine_fiber STATIC src/fiber/rbe_exec_fiber.c)
  add_library(retcomm_rbengine::fiber ALIAS retcomm_rbengine_fiber)
  target_include_directories(retcomm_rbengine_fiber
    PUBLIC
      $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
      $<INSTALL_INTERFACE:include>
    PRIVATE
      ${CMAKE_CURRENT_SOURCE_DIR}/third_party/minicoro
  )
  target_compile_definitions(retcomm_rbengine_fiber PUBLIC RBE_HAVE_EXEC_FIBER=1)
  if(UNIX)
    target_compile_definitions(retcomm_rbengine_fiber PRIVATE _DEFAULT_SOURCE)
  endif()
  # The context switch replaces the stack pointer without a shadow-stack
  # switch: the consuming executable must not opt in to user shadow stacks.
  if(MSVC)
    target_link_options(retcomm_rbengine_fiber INTERFACE "/CETCOMPAT:NO")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND
         CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$" AND
         CMAKE_C_COMPILER_ID MATCHES "GNU|Clang")
    # An object without the SHSTK property keeps the whole ELF unmarked.
    target_compile_options(retcomm_rbengine_fiber PUBLIC
      "$<$<COMPILE_LANGUAGE:C,CXX>:-fcf-protection=none>")
  endif()
  # Page-by-page stack probes, so a frame bigger than the guard region faults
  # inside it instead of jumping over it into the coroutine header. MSVC's
  # __chkstk already probes. PUBLIC: the code that runs ON the fiber is the
  # consumer's.
  if(CMAKE_C_COMPILER_ID MATCHES "GNU|Clang" AND NOT MSVC)
    include(CheckCCompilerFlag)
    include(CMakePushCheckState)
    cmake_push_check_state()
    if(CMAKE_C_COMPILER_ID MATCHES "Clang")
      string(APPEND CMAKE_REQUIRED_FLAGS " -Werror=unused-command-line-argument")
    endif()
    check_c_compiler_flag(-fstack-clash-protection RBE_HAVE_STACK_CLASH)
    cmake_pop_check_state()
    if(RBE_HAVE_STACK_CLASH)
      target_compile_options(retcomm_rbengine_fiber PUBLIC
        "$<$<COMPILE_LANGUAGE:C,CXX>:-fstack-clash-protection>")
      target_compile_definitions(retcomm_rbengine_fiber PUBLIC RBE_STACK_CLASH_PROTECTION=1)
    endif()
  endif()
  if(MSVC)
    target_compile_options(retcomm_rbengine_fiber PRIVATE /W3)
  else()
    target_compile_options(retcomm_rbengine_fiber PRIVATE -Wall -Wextra)
  endif()
  install(TARGETS retcomm_rbengine_fiber ARCHIVE DESTINATION lib LIBRARY DESTINATION lib)
endif()

if(RBE_BUILD_TESTS)
  enable_testing()

  add_executable(snap_ring_test tests/snap_ring_test.c)
  target_link_libraries(snap_ring_test PRIVATE retcomm_rbengine)
  add_test(NAME snap_ring_test COMMAND snap_ring_test)

  add_executable(capture_ring_test tests/capture_ring_test.c)
  target_link_libraries(capture_ring_test PRIVATE retcomm_rbengine)
  if(MSVC)
    target_compile_options(capture_ring_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(capture_ring_test PRIVATE -UNDEBUG)
  endif()
  add_test(NAME capture_ring_test COMMAND capture_ring_test)

  add_executable(object_ring_test tests/object_ring_test.c)
  target_link_libraries(object_ring_test PRIVATE retcomm_rbengine)
  if(MSVC)
    target_compile_options(object_ring_test PRIVATE /UNDEBUG)
  else()
    target_compile_options(object_ring_test PRIVATE -UNDEBUG)
  endif()
  add_test(NAME object_ring_test COMMAND object_ring_test)

  if(RBE_BUILD_EXEC_FIBER)
    add_executable(exec_fiber_test tests/exec_fiber_test.c)
    target_link_libraries(exec_fiber_test PRIVATE retcomm_rbengine_fiber)
    add_test(NAME exec_fiber_test COMMAND exec_fiber_test)
  endif()

endif()

install(TARGETS retcomm_rbengine ARCHIVE DESTINATION lib LIBRARY DESTINATION lib)
install(DIRECTORY include/retcomm_rbengine DESTINATION include)
