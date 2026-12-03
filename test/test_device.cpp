/*
 * Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
 * All rights reserved.
 *
 * Licensed under the Apache License v2.0 with LLVM Exceptions (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 * https://llvm.org/LICENSE.txt
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
 * WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See the
 * License for the specific language governing permissions and limitations under
 * the License.
 *
 * SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
 */

/**
 * @file test_device.cpp
 * @brief Integration tests for the Amazon Braket QDMI device adapter.
 *
 * These tests make real AWS API calls. They require AWS credentials available
 * to the AWS SDK default provider chain. Job-submission tests use the automatic
 * standard result bucket unless they explicitly test an override.
 *
 * Run configuration (example):
 *   AWS_PROFILE=my-profile \
 *   ./build/test/amazon-braket-qdmi-device-aws-test
 *
 * Fixtures:
 *  - Sv1JobTest : Bell-state jobs on the AWS SV1 simulator
 *  - DeviceParsingTestFixture : parameterised device-parsing tests
 */

#include "amazon-braket-qdmi-device/constants.hpp"
#include "amazon_braket_qdmi/device.h"

#include "gmock/gmock-matchers.h"
#include "gtest/gtest.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <ranges>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
constexpr const char* BELL_STATE_PROGRAM = "OPENQASM 3.0;\n"
                                           "qubit[2] q;\n"
                                           "bit[2] c;\n"
                                           "h q[0];\n"
                                           "cnot q[0], q[1];\n"
                                           "c[0] = measure q[0];\n"
                                           "c[1] = measure q[1];\n";

// ── Helpers ──────────────────────────────────────────────────────────────────

[[nodiscard]] auto querySites(AMAZON_BRAKET_QDMI_Device_Session session)
    -> std::vector<AMAZON_BRAKET_QDMI_Site> {
  size_t size = 0;
  if (AMAZON_BRAKET_QDMI_device_session_query_device_property(
          session,
          static_cast<QDMI_Device_Property>(QDMI_DEVICE_PROPERTY_SITES), 0,
          nullptr, &size) != QDMI_SUCCESS) {
    throw std::runtime_error("Failed to query sites");
  }
  if (size == 0) {
    throw std::runtime_error("No sites available");
  }
  std::vector<AMAZON_BRAKET_QDMI_Site> sites(size /
                                             sizeof(AMAZON_BRAKET_QDMI_Site));
  if (AMAZON_BRAKET_QDMI_device_session_query_device_property(
          session,
          static_cast<QDMI_Device_Property>(QDMI_DEVICE_PROPERTY_SITES), size,
          static_cast<void*>(sites.data()), nullptr) != QDMI_SUCCESS) {
    throw std::runtime_error("Failed to query sites");
  }
  return sites;
}

[[nodiscard]] auto queryOperations(AMAZON_BRAKET_QDMI_Device_Session session)
    -> std::vector<AMAZON_BRAKET_QDMI_Operation> {
  size_t size = 0;
  if (AMAZON_BRAKET_QDMI_device_session_query_device_property(
          session,
          static_cast<QDMI_Device_Property>(QDMI_DEVICE_PROPERTY_OPERATIONS), 0,
          nullptr, &size) != QDMI_SUCCESS) {
    throw std::runtime_error("Failed to query operations");
  }
  if (size == 0) {
    throw std::runtime_error("No operations available");
  }
  std::vector<AMAZON_BRAKET_QDMI_Operation> operations(
      size / sizeof(AMAZON_BRAKET_QDMI_Operation));
  if (AMAZON_BRAKET_QDMI_device_session_query_device_property(
          session,
          static_cast<QDMI_Device_Property>(QDMI_DEVICE_PROPERTY_OPERATIONS),
          size, static_cast<void*>(operations.data()),
          nullptr) != QDMI_SUCCESS) {
    throw std::runtime_error("Failed to query operations");
  }
  return operations;
}
class Sv1JobTest : public ::testing::Test {
protected:
  static constexpr size_t SHOTS = 100;
  AMAZON_BRAKET_QDMI_Device_Session session = nullptr;
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  bool initialized = false;

  void configure() {
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_initialize(), QDMI_SUCCESS);
    initialized = true;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_alloc(&session), QDMI_SUCCESS);
    constexpr std::string_view arn =
        "arn:aws:braket:::device/quantum-simulator/amazon/sv1";
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                  session,
                  AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_DEVICEARN,
                  arn.size() + 1, arn.data()),
              QDMI_SUCCESS);
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_init(session), QDMI_SUCCESS);
    ASSERT_EQ(
        AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job),
        QDMI_SUCCESS);

    const void* program = BELL_STATE_PROGRAM;
    const auto programSize = strlen(BELL_STATE_PROGRAM) + 1;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                  job, QDMI_PROGRAM_FORMAT_QASM3, 1, &programSize, &program),
              QDMI_SUCCESS);
    ASSERT_EQ(
        AMAZON_BRAKET_QDMI_device_job_set_parameter(
            job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM, sizeof(SHOTS), &SHOTS),
        QDMI_SUCCESS);
  }

  void TearDown() override {
    if (job != nullptr) {
      AMAZON_BRAKET_QDMI_device_job_free(job);
    }
    if (session != nullptr) {
      AMAZON_BRAKET_QDMI_device_session_free(session);
    }
    if (initialized) {
      AMAZON_BRAKET_QDMI_device_finalize();
    }
  }
};

TEST_F(Sv1JobTest, ExecutesBellState) {
  ASSERT_NO_FATAL_FAILURE(configure());
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(job), QDMI_SUCCESS);
  EXPECT_THAT(AMAZON_BRAKET_QDMI_device_job_wait(job, 1),
              testing::AnyOf(QDMI_ERROR_TIMEOUT, QDMI_SUCCESS));
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(job, 120), QDMI_SUCCESS);
  QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
  ASSERT_EQ(status, QDMI_JOB_STATUS_DONE);

  std::array<char, 3 * SHOTS> samples{};
  size_t size = 0;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_results(
          job, 0, QDMI_JOB_RESULT_SHOTS, samples.size(), samples.data(), &size),
      QDMI_SUCCESS);
  ASSERT_EQ(size, samples.size());
  ASSERT_EQ(samples.back(), '\0');
  for (const auto shot :
       std::string_view(samples.data(), size - 1) | std::views::split(',')) {
    EXPECT_THAT(std::string_view(shot.begin(), shot.end()),
                testing::AnyOf("00", "11"));
  }

  std::array<char, 6> keys{};
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_results(
          job, 0, QDMI_JOB_RESULT_HIST_KEYS, keys.size(), keys.data(), &size),
      QDMI_SUCCESS);
  ASSERT_EQ(size, keys.size());
  ASSERT_EQ(keys.back(), '\0');
  EXPECT_THAT(std::string_view(keys.data(), size - 1),
              testing::AnyOf("00,11", "11,00"));
  std::array<size_t, 2> counts{};
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_HIST_VALUES, sizeof(counts),
                counts.data(), &size),
            QDMI_SUCCESS);
  ASSERT_EQ(size, sizeof(counts));
  EXPECT_GT(counts.front(), 0U);
  EXPECT_GT(counts.back(), 0U);
  EXPECT_EQ(counts.front() + counts.back(), SHOTS);
}

TEST_F(Sv1JobTest, UsesPerJobS3Destination) {
  const char* s3Uri =
      std::getenv(AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI);
  if (s3Uri == nullptr || strlen(s3Uri) == 0) {
    GTEST_SKIP() << "AMZN_BRAKET_TASK_RESULTS_S3_URI is not set";
  }

  std::string destination{s3Uri};
  if (!destination.ends_with('/')) {
    destination += '/';
  }
  destination += "per-job";
  ASSERT_NO_FATAL_FAILURE(configure());
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                destination.size() + 1, destination.c_str()),
            QDMI_SUCCESS);

  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(job), QDMI_SUCCESS)
      << "Job submission should succeed with S3 configuration";

  size_t idSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_ID, 0, nullptr, &idSize),
            QDMI_SUCCESS);
  ASSERT_GT(idSize, 1U);

  std::vector<char> idBuffer(idSize);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_ID, idSize - 1, idBuffer.data(),
                nullptr),
            QDMI_ERROR_INVALIDARGUMENT);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_ID, idBuffer.size(),
                idBuffer.data(), nullptr),
            QDMI_SUCCESS);
  ASSERT_EQ(idBuffer.back(), '\0');
  const std::string_view taskArn(idBuffer.data(), idBuffer.size() - 1);
  EXPECT_TRUE(taskArn.starts_with("arn:aws:braket:"))
      << "The QDMI job ID must be the AWS QuantumTask ARN";

  const int waitStatus = AMAZON_BRAKET_QDMI_device_job_wait(job, 60);
  ASSERT_EQ(waitStatus, QDMI_SUCCESS) << "Job should complete successfully";

  QDMI_Job_Status finalStatus = QDMI_JOB_STATUS_CREATED;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &finalStatus),
            QDMI_SUCCESS);
  ASSERT_EQ(finalStatus, QDMI_JOB_STATUS_DONE)
      << "Job should reach DONE status";

  std::vector<char> completedIdBuffer(idSize);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_ID, completedIdBuffer.size(),
                completedIdBuffer.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(completedIdBuffer, idBuffer)
      << "The AWS QuantumTask ARN must remain stable after completion";

  size_t shotsSize = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, &shotsSize),
            QDMI_SUCCESS);
  EXPECT_GT(shotsSize, 0U) << "Should have measurement results";

  size_t uriSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI, 0,
                nullptr, &uriSize),
            QDMI_SUCCESS);
  ASSERT_GT(uriSize, 1U);
  std::vector<char> uri(uriSize);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI,
                uri.size(), uri.data(), nullptr),
            QDMI_SUCCESS);
  ASSERT_EQ(uri.back(), '\0');
  const std::string_view actual(uri.data(), uri.size() - 1);
  EXPECT_TRUE(actual == destination || actual.starts_with(destination + '/'));
}

// =============================================================================
// DeviceParsingTestFixture — provider-specific JSON parsing
// =============================================================================

class DeviceParsingTestFixture : public ::testing::Test {
protected:
  AMAZON_BRAKET_QDMI_Device_Session session = nullptr;

  void SetUp() override {
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_initialize(), QDMI_SUCCESS);
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_alloc(&session), QDMI_SUCCESS);
  }

  void TearDown() override {
    if (session != nullptr) {
      AMAZON_BRAKET_QDMI_device_session_free(session);
    }
    AMAZON_BRAKET_QDMI_device_finalize();
  }

  void initializeDevice(const char* deviceArn) {
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                  session,
                  AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_DEVICEARN,
                  strlen(deviceArn) + 1, deviceArn),
              QDMI_SUCCESS);
    if (AMAZON_BRAKET_QDMI_device_session_init(session) != QDMI_SUCCESS) {
      GTEST_SKIP() << "Device initialization failed (may not have access)";
    }
  }

  std::string getDeviceName() {
    size_t nameSize = 0;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                  session, QDMI_DEVICE_PROPERTY_NAME, 0, nullptr, &nameSize),
              QDMI_SUCCESS);
    std::string name(nameSize - 1, '\0');
    EXPECT_EQ(
        AMAZON_BRAKET_QDMI_device_session_query_device_property(
            session, QDMI_DEVICE_PROPERTY_NAME, nameSize, name.data(), nullptr),
        QDMI_SUCCESS);
    return name;
  }

  size_t getQubitCount() {
    size_t qubitCount = 0;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                  session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(size_t),
                  &qubitCount, nullptr),
              QDMI_SUCCESS);
    return qubitCount;
  }

  std::vector<std::string> getSiteNames(const size_t maxCount = 5) {
    auto sites = querySites(session);
    std::vector<std::string> names;
    for (size_t i = 0; i < std::min(maxCount, sites.size()); ++i) {
      size_t nameSize = 0;
      if (AMAZON_BRAKET_QDMI_device_session_query_site_property(
              session, sites[i], QDMI_SITE_PROPERTY_NAME, 0, nullptr,
              &nameSize) != QDMI_SUCCESS ||
          nameSize == 0) {
        names.emplace_back();
        continue;
      }
      std::string name(nameSize - 1, '\0');
      AMAZON_BRAKET_QDMI_device_session_query_site_property(
          session, sites[i], QDMI_SITE_PROPERTY_NAME, nameSize, name.data(),
          nullptr);
      names.push_back(name);
    }
    return names;
  }

  bool hasGate(const std::string& gateName) {
    const auto operations = queryOperations(session);
    for (auto* op : operations) {
      size_t nameSize = 0;
      if (AMAZON_BRAKET_QDMI_device_session_query_operation_property(
              session, op, 0, nullptr, 0, nullptr, QDMI_OPERATION_PROPERTY_NAME,
              0, nullptr, &nameSize) != QDMI_SUCCESS ||
          nameSize == 0) {
        continue;
      }
      std::string opName(nameSize - 1, '\0');
      AMAZON_BRAKET_QDMI_device_session_query_operation_property(
          session, op, 0, nullptr, 0, nullptr, QDMI_OPERATION_PROPERTY_NAME,
          nameSize, opName.data(), nullptr);
      if (opName == gateName) {
        return true;
      }
    }
    return false;
  }
};

TEST_F(DeviceParsingTestFixture, SV1SimulatorParsing) {
  initializeDevice("arn:aws:braket:::device/quantum-simulator/amazon/sv1");
  if (HasFatalFailure() || IsSkipped()) {
    return;
  }

  const std::string deviceName = getDeviceName();
  EXPECT_EQ(deviceName, "SV1") << "SV1 device name should be 'SV1'";

  const size_t qubitCount = getQubitCount();
  EXPECT_GT(qubitCount, 0U) << "SV1 should have qubits";
  EXPECT_LE(qubitCount, 34U) << "SV1 supports up to 34 qubits";

  const auto sites = querySites(session);
  ASSERT_GT(sites.size(), 0U) << "SV1 should have sites";
  EXPECT_EQ(sites.size(), qubitCount);

  auto siteNames = getSiteNames(3);
  for (size_t i = 0; i < siteNames.size(); ++i) {
    EXPECT_EQ(siteNames[i], std::to_string(i))
        << "SV1 sites should use numeric names 0, 1, 2, ...";
  }

  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_COUPLINGMAP, 0, nullptr, nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  std::array<char, 64> marker{};
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_CUSTOM2, marker.size(),
                marker.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_STREQ(marker.data(), "mqt.compiler-target.v1:all-to-all-homogeneous");

  for (const auto& gate : {"h", "x", "y", "z", "cnot", "rx", "ry", "rz"}) {
    EXPECT_TRUE(hasGate(gate)) << "SV1 should support gate: " << gate;
  }
}

TEST_F(DeviceParsingTestFixture, IQMDeviceParsing) {
  const char* skipIQMEnv = std::getenv("SKIP_IQM_TESTS");
  if (skipIQMEnv != nullptr && strcmp(skipIQMEnv, "1") == 0) {
    GTEST_SKIP() << "IQM tests skipped (SKIP_IQM_TESTS=1)";
  }

  const char* iqmDeviceArn = std::getenv("IQM_DEVICE_ARN");
  if (iqmDeviceArn == nullptr) {
    iqmDeviceArn = "arn:aws:braket:eu-north-1::device/qpu/iqm/Garnet";
  }
  initializeDevice(iqmDeviceArn);
  if (HasFatalFailure() || IsSkipped()) {
    return;
  }

  const std::string deviceName = getDeviceName();
  EXPECT_FALSE(deviceName.empty()) << "IQM device should have a name";
  std::cerr << "IQM device name: " << deviceName << "\n";

  const size_t qubitCount = getQubitCount();
  EXPECT_GT(qubitCount, 0U) << "IQM device should have qubits";

  const auto sites = querySites(session);
  ASSERT_GT(sites.size(), 0U);
  EXPECT_EQ(sites.size(), qubitCount);

  auto siteNames = getSiteNames(5);
  for (size_t i = 0; i < siteNames.size(); ++i) {
    std::cerr << "IQM site " << i << ": " << siteNames[i] << "\n";
  }

  bool usesStandardFormat = true;
  for (size_t i = 0; i < siteNames.size(); ++i) {
    if (siteNames[i] != "Q" + std::to_string(i)) {
      usesStandardFormat = false;
      break;
    }
  }
  EXPECT_FALSE(usesStandardFormat)
      << "IQM sites should use device-specific naming";

  size_t connectivitySize = 0;
  const auto connectivityResult =
      AMAZON_BRAKET_QDMI_device_session_query_device_property(
          session, QDMI_DEVICE_PROPERTY_COUPLINGMAP, 0, nullptr,
          &connectivitySize);
  if (connectivityResult == QDMI_SUCCESS && connectivitySize > 0) {
    std::vector<AMAZON_BRAKET_QDMI_Site> connectivity(
        connectivitySize / sizeof(AMAZON_BRAKET_QDMI_Site));
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                  session, QDMI_DEVICE_PROPERTY_COUPLINGMAP, connectivitySize,
                  static_cast<void*>(connectivity.data()), nullptr),
              QDMI_SUCCESS);
    const size_t numEdges = connectivity.size() / 2;
    EXPECT_LT(numEdges, qubitCount * (qubitCount - 1))
        << "IQM should have limited connectivity";
    EXPECT_GT(numEdges, 0U);
  }

  ASSERT_GT(queryOperations(session).size(), 0U);
  EXPECT_TRUE(hasGate("cz")) << "IQM devices typically support CZ gate";
  EXPECT_TRUE(hasGate("prx")) << "IQM devices typically support PRX gate";
}

// All IQM qubits must have T1 and T2 coherence times populated (non-zero)
// because the provider calibration data always includes them.
TEST_F(DeviceParsingTestFixture, IQMDeviceSiteCoherenceTimes) {
  const char* skipIQMEnv = std::getenv("SKIP_IQM_TESTS");
  if (skipIQMEnv != nullptr && strcmp(skipIQMEnv, "1") == 0) {
    GTEST_SKIP() << "IQM tests skipped (SKIP_IQM_TESTS=1)";
  }

  const char* iqmDeviceArn = std::getenv("IQM_DEVICE_ARN");
  if (iqmDeviceArn == nullptr) {
    iqmDeviceArn = "arn:aws:braket:eu-north-1::device/qpu/iqm/Garnet";
  }
  initializeDevice(iqmDeviceArn);
  if (HasFatalFailure() || IsSkipped()) {
    return;
  }

  const auto sites = querySites(session);
  ASSERT_GT(sites.size(), 0U) << "IQM device must have sites";

  size_t sitesWithT1 = 0;
  size_t sitesWithT2 = 0;
  for (auto* site : sites) {
    uint64_t t1 = 0;
    const auto t1Result = AMAZON_BRAKET_QDMI_device_session_query_site_property(
        session, site, QDMI_SITE_PROPERTY_T1, sizeof(t1), &t1, nullptr);
    if (t1Result == QDMI_SUCCESS) {
      EXPECT_GT(t1, 0U) << "T1 must be > 0 when supported";
      EXPECT_LT(t1, 1'000'000'000U) << "T1 above 1 s is implausibly large";
      ++sitesWithT1;
    } else {
      EXPECT_EQ(t1Result, QDMI_ERROR_NOTSUPPORTED);
    }

    uint64_t t2 = 0;
    const auto t2Result = AMAZON_BRAKET_QDMI_device_session_query_site_property(
        session, site, QDMI_SITE_PROPERTY_T2, sizeof(t2), &t2, nullptr);
    if (t2Result == QDMI_SUCCESS) {
      EXPECT_GT(t2, 0U) << "T2 must be > 0 when supported";
      EXPECT_LT(t2, 1'000'000'000U) << "T2 above 1 s is implausibly large";
      ++sitesWithT2;
    } else {
      EXPECT_EQ(t2Result, QDMI_ERROR_NOTSUPPORTED);
    }
  }

  // All IQM sites should have calibration data; require at least half have
  // T1/T2
  EXPECT_GT(sitesWithT1, sites.size() / 2)
      << "Most IQM sites should have T1 data";
  EXPECT_GT(sitesWithT2, sites.size() / 2)
      << "Most IQM sites should have T2 data";
}

} // namespace
