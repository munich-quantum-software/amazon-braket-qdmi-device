# Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
# All rights reserved.
#
# Licensed under the Apache License v2.0 with LLVM Exceptions (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# https://llvm.org/LICENSE.txt
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
# WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See the
# License for the specific language governing permissions and limitations under
# the License.
#
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

cmake_minimum_required(VERSION 3.28)
set(package amazon-braket-qdmi-device)
get_filename_component(source "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)
set(work "${source}/build/install-check")
string(
  RANDOM
  LENGTH 8
  ALPHABET 0123456789abcdef suffix)
set(prefix "${work}/prefix-${suffix}")
set(relocated "${work}/relocated-${suffix}")
set(consumer "${work}/consumer")

function(run)
  execute_process(COMMAND ${ARGV} COMMAND_ERROR_IS_FATAL ANY)
endfunction()

if(CMAKE_HOST_APPLE)
  # Use the AWS SDK's bundled s2n with OpenSSL 3.
  list(APPEND configure_args -DCMAKE_DISABLE_FIND_PACKAGE_s2n=ON)
  find_program(HOMEBREW brew)
  if(HOMEBREW AND NOT DEFINED ENV{OPENSSL_ROOT_DIR})
    execute_process(
      COMMAND "${HOMEBREW}" --prefix openssl@3
      OUTPUT_VARIABLE openssl_prefix
      OUTPUT_STRIP_TRAILING_WHITESPACE)
    if(IS_DIRECTORY "${openssl_prefix}")
      list(APPEND configure_args "-DOPENSSL_ROOT_DIR=${openssl_prefix}")
    endif()
  endif()
endif()

run("${CMAKE_COMMAND}"
    -S
    "${source}"
    -B
    "${work}/producer"
    -DCMAKE_BUILD_TYPE=Release
    -DBUILD_AMAZON_BRAKET_TESTS=OFF
    ${configure_args})
run("${CMAKE_COMMAND}" --build "${work}/producer" --config Release)
foreach(component Runtime Development)
  run("${CMAKE_COMMAND}"
      --install
      "${work}/producer"
      --config
      Release
      --prefix
      "${prefix}"
      --component
      "${package}_${component}")
endforeach()
file(RENAME "${prefix}" "${relocated}")

file(
  WRITE "${consumer}/main.c"
  [=[
#include "amazon_braket_qdmi/device.h"

int main(void) {
  return AMAZON_BRAKET_QDMI_device_initialize() != QDMI_SUCCESS ||
         AMAZON_BRAKET_QDMI_device_finalize() != QDMI_SUCCESS;
}
]=])
file(
  CONFIGURE
  OUTPUT
  "${consumer}/CMakeLists.txt"
  CONTENT
  [=[
cmake_minimum_required(VERSION 3.28)
project(installed-consumer LANGUAGES C)
find_package(@package@ REQUIRED CONFIG PATHS "@relocated@" NO_DEFAULT_PATH)
add_executable(consumer main.c)
target_compile_features(consumer PRIVATE c_std_11)
target_link_libraries(consumer PRIVATE amazon-braket-qdmi-device)
if(WIN32)
  add_custom_command(TARGET consumer POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      $<TARGET_FILE:amazon-braket-qdmi-device> $<TARGET_FILE_DIR:consumer>)
endif()
enable_testing()
add_test(NAME installed-consumer COMMAND consumer)
]=]
  @ONLY)
run("${CMAKE_COMMAND}" -S "${consumer}" -B "${work}/consumer-${suffix}" -DCMAKE_BUILD_TYPE=Release)
run("${CMAKE_COMMAND}" --build "${work}/consumer-${suffix}" --config Release)
run("${CMAKE_CTEST_COMMAND}"
    --test-dir
    "${work}/consumer-${suffix}"
    -C
    Release
    --output-on-failure
    --no-tests=error)
