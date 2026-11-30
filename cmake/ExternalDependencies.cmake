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

# Declare all external dependencies and make sure that they are available.

include(FetchContent)
include(CMakeDependentOption)
include(GNUInstallDirs)
set(FETCH_PACKAGES "")

if(BUILD_AMAZON_BRAKET_TESTS)
  set(GTEST_VERSION
      1.18.0
      CACHE STRING "Minimum installed GoogleTest version")
  # renovate: datasource=github-tags depName=google/googletest
  set(GTEST_REV
      "063de7e9578f82b369302001269680b4b1553359" # tag=v1.18.0
      CACHE STRING "GoogleTest source revision")
  FetchContent_Declare(
    googletest URL https://github.com/google/googletest/archive/${GTEST_REV}.tar.gz
                   EXCLUDE_FROM_ALL FIND_PACKAGE_ARGS ${GTEST_VERSION} NAMES GTest)
  list(APPEND FETCH_PACKAGES googletest)
endif()

# cmake-format: off
set(QDMI_MINIMUM_VERSION 1.4.0 CACHE STRING "Minimum QDMI version")
# Use QDMI develop for the exported CMake target version.
set(QDMI_REV "d336c4ca6e972201f49b834da7d57dcb550f59f7"
        CACHE STRING "QDMI identifier (tag, branch or commit hash)")
set(QDMI_REPO_OWNER "Munich-Quantum-Software-Stack"
        CACHE STRING "QDMI repository owner (change when using a fork)")
cmake_dependent_option(INSTALL_QDMI "Install QDMI library" ON "INSTALL" OFF)
# cmake-format: on
FetchContent_Declare(
  qdmi
  GIT_REPOSITORY https://github.com/${QDMI_REPO_OWNER}/qdmi.git
  GIT_TAG ${QDMI_REV})
list(APPEND FETCH_PACKAGES qdmi)

set(BUILD_TESTING_PREV ${BUILD_TESTING})
set(BUILD_SHARED_LIBS_PREV ${BUILD_SHARED_LIBS})
if(NOT USE_INSTALLED_AMAZON_BRAKET_QDMI_DEVICE)
  # renovate: datasource=github-releases depName=aws/aws-sdk-cpp
  set(AWSSDK_VERSION
      1.11.936
      CACHE STRING "AWS SDK version")
  set(BUILD_TESTING
      OFF
      CACHE BOOL "Disable building unit and integration tests for AWS SDK" FORCE)
  set(ENABLE_TESTING
      OFF
      CACHE BOOL "Disable AWS SDK test targets" FORCE)
  set(BUILD_SHARED_LIBS
      OFF
      CACHE BOOL "Disable building shared libraries for AWS SDK" FORCE)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    # Ubuntu 26.04's static libcrypto needs dependencies that s2n does not propagate.
    set(S2N_USE_CRYPTO_SHARED_LIBS
        ON
        CACHE BOOL "Link s2n against shared libcrypto on Linux" FORCE)
  endif()
  set(BUILD_ONLY
      "s3;sts;braket"
      CACHE STRING "" FORCE)
  set("AUTORUN_UNIT_TESTS"
      OFF
      CACHE BOOL "Disable autorunning unit tests for AWS SDK" FORCE)
  set(AWS_SDK_WARNINGS_ARE_ERRORS
      OFF
      CACHE BOOL "Disable warnings as errors" FORCE)
  set("CPP_STANDARD"
      20
      CACHE STRING "C++ standard to use for AWS SDK" FORCE)
  # FetchContent would call find_package(awssdk), which misses AWSSDKConfig.cmake on case-sensitive
  # file systems and hides the components from it, so look for an installed SDK by its own name. A
  # static SDK links ZLIB::ZLIB without finding it.
  find_package(ZLIB QUIET)
  find_package(AWSSDK ${AWSSDK_VERSION} QUIET COMPONENTS braket s3 sts core)
  if(NOT AWSSDK_FOUND)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND DEFINED ENV{CIBUILDWHEEL})
      # Use the same OpenSSL for curl and the AWS SDK in Linux wheels.
      find_package(OpenSSL 3 REQUIRED MODULE)
      set(USE_OPENSSL
          ON
          CACHE BOOL "Use OpenSSL for AWS CRT")
      set(AWS_USE_CRYPTO_SHARED_LIBS
          ON
          CACHE BOOL "Link AWS CRT against shared libcrypto")
      set(BUILD_CURL_EXE OFF)
      set(CURL_USE_OPENSSL ON)
      set(USE_NGHTTP2 ON)
      FetchContent_Declare(
        curl
        URL https://curl.se/download/curl-8.23.0.tar.xz
        URL_HASH SHA256=8dadd7d2536a314f982ad05a651b713f426bf7d02cc2c76cffb9796f2218e6c5
        EXCLUDE_FROM_ALL OVERRIDE_FIND_PACKAGE)
      FetchContent_MakeAvailable(curl)
      # The AWS SDK checks these features before the curl target has been built.
      set(CURL_HAS_H2 ON)
      set(CURL_HAS_TLS_PROXY ON)
      install(
        FILES "${curl_SOURCE_DIR}/COPYING"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/${PROJECT_NAME}"
        RENAME curl.txt
        COMPONENT ${PROJECT_NAME}_Runtime)
    endif()
    FetchContent_Declare(
      awssdk
      GIT_REPOSITORY https://github.com/aws/aws-sdk-cpp.git
      GIT_TAG ${AWSSDK_VERSION}
      GIT_SHALLOW TRUE)
    list(APPEND FETCH_PACKAGES awssdk)
  endif()
endif()

# Make all declared dependencies available.
FetchContent_MakeAvailable(${FETCH_PACKAGES})

# Restore the original value of BUILD_TESTING and BUILD_SHARED_LIBS to avoid affecting other
# dependencies or the main project.
set(BUILD_TESTING ${BUILD_TESTING_PREV})
set(BUILD_SHARED_LIBS ${BUILD_SHARED_LIBS_PREV})
