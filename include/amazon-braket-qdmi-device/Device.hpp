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

/* ============================================================================
 * ============================================================================
 * Internal Implementation Header - C++ Classes
 * ============================================================================
 *
 * This header defines the internal C++ implementation structures that back
 * the C API defined in device.h. These should not be used directly by
 * client code - use the C API functions instead.
 *
 * ARCHITECTURE:
 *
 * Typical Usage Pattern:
 * A quantum software stack (compiler, orchestrator) initializes this library
 * once, then creates multiple sessions to address many AWS QPUs concurrently
 * (e.g., IQM Garnet, AWS SV1 simulator). Each session can have its own AWS
 * credentials resolved by the AWS SDK default credential provider chain.
 *
 * Device (Singleton - ONE per Amazon Braket QMDI Device)
 *   ├─ Initializes AWS SDK once via QDMI device_initialize()
 *   ├─ Tracks all active sessions across all users and devices
 *   ├─ Caches full architecture for simulators (static sites/operations)
 *   ├─ Generates unique job IDs across all sessions
 *   └─ Thread-safe coordination (sessionsMutex_, rngMutex_, deviceCacheMutex_)
 *
 * Device_Session (MANY - one per user+device combination)
 *   ├─ Connects to specific AWS Braket device (IQM Garnet, AWS SV1, etc.)
 *   ├─ Has Braket, S3, and STS clients that share one refreshable provider
 *   ├─ Caches architecture for the session to keep site/operation handles valid
 *   ├─ Refreshes device status and queue length only when explicitly queried
 *   ├─ Creates and manages jobs for that user+device
 *   └─ Thread-safe job management (jobsMutex_)
 *
 * Device_Job (MANY - one per quantum circuit submission)
 *   ├─ Represents a quantum task/circuit execution
 *   ├─ Handles async execution on AWS infrastructure
 *   ├─ Stores results (measurement outcomes from S3)
 *   ├─ Maps to Amazon Braket QuantumTask
 *   └─ Thread-safe result fetching (jobMutex_)
 *
 * Site
 *   └─ Represents a physical qubit with coherence times
 *
 * Operation
 *   └─ Represents a quantum gate with parameters and fidelity
 */

#pragma once

#include "amazon-braket-qdmi-device/DeviceParser.hpp"
#include "amazon-braket-qdmi-device/Wait.hpp"
#include "amazon_braket_qdmi/device.h"

#include "aws/braket/BraketClient.h"
#include "aws/braket/BraketServiceClientModel.h"
#include "aws/braket/model/DeviceType.h"
#include "aws/braket/model/GetQuantumTaskResult.h"
#include "aws/core/auth/AWSCredentialsProvider.h"
#include "aws/core/client/AWSError.h"
#include "aws/core/client/ClientConfiguration.h"
#include "aws/core/client/CoreErrors.h"
#include "aws/core/http/HttpResponse.h"
#include "aws/core/utils/json/JsonSerializer.h"
#include "aws/core/utils/threading/Executor.h"
#include "aws/s3/S3Client.h"
#include "aws/s3/model/GetObjectResult.h"
#include "aws/sts/STSClient.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <future>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <shared_mutex>
#include <stop_token>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _MSC_VER
#include <new>
#endif

// Forward declarations
struct AMAZON_BRAKET_QDMI_Device_Job_impl_d;
struct AMAZON_BRAKET_QDMI_Device_Job_TestAccess;
struct AMAZON_BRAKET_QDMI_Device_Session_TestAccess;

namespace amazon::braket::qdmi {

namespace detail {
/// Read configuration before SDK initialization, preserving absent vs. empty.
inline auto getEnvironment(const char* name) -> std::optional<std::string> {
#ifdef _MSC_VER
  char* value = nullptr;
  size_t size = 0;
  const auto result = _dupenv_s(&value, &size, name);
  const std::unique_ptr<char, decltype(&std::free)> storage(value, std::free);
  if (result != 0) {
    throw std::bad_alloc{};
  }
#else
  const auto* value = std::getenv(name);
#endif
  if (value == nullptr) {
    return std::nullopt;
  }
  return std::string{value};
}

/// Classify temporary Braket capacity limits for the SDK's retry strategy.
class BraketClient : public Aws::Braket::BraketClient {
public:
  using Aws::Braket::BraketClient::BraketClient;

protected:
  auto
  BuildAWSError(const std::shared_ptr<Aws::Http::HttpResponse>& response) const
      -> Aws::Client::AWSError<Aws::Client::CoreErrors> override;
};

/// Use a higher retry budget unless the user configured an attempt limit.
/// The SDK resolves the retry mode and owns backoff, jitter, and retry quotas.
inline auto configureRetries(Aws::Client::ClientConfiguration& configuration)
    -> void {
  Aws::Client::InitRetryStrategyOptions options;
  options.maxAttempts = 10;
  options.profileName = configuration.profileName;
  configuration.retryStrategy = Aws::Client::InitRetryStrategy(options);
}

inline auto configureCaBundle(Aws::Client::ClientConfiguration& configuration)
    -> void {
  for (const auto* variable : {"AWS_CA_BUNDLE", "SSL_CERT_FILE"}) {
    if (const auto value = getEnvironment(variable);
        value.has_value() && !value->empty()) {
      configuration.caFile = *value;
      return;
    }
  }

#ifdef __linux__
  constexpr std::array bundles{
      "/etc/ssl/certs/ca-certificates.crt",
      "/etc/pki/tls/certs/ca-bundle.crt",
      "/etc/ssl/ca-bundle.pem",
      "/etc/ssl/cert.pem",
  };
  for (const auto* bundle : bundles) {
    if (const std::ifstream file{bundle}; file.good()) {
      configuration.caFile = bundle;
      return;
    }
  }
#endif
}
} // namespace detail

/**
 * @brief Device architecture data.
 *
 * For simulators: all fields are populated and shared via the global cache
 * across sessions to the same ARN (site/operation data is static).
 *
 * For QPUs: sites, operations, and connectivity are fetched once per session
 * because QDMI handles must remain valid for that session. Open a new session
 * to obtain a new calibration snapshot.
 */
struct DeviceArchitecture {
  std::optional<ProgramSetLimits> programSetLimits;
  /// Inclusive per-program shot range advertised by the device.
  std::optional<std::pair<size_t, size_t>> shotsRange;
  bool supportPhysicalQubits = false;
  bool supportVerbatim = false;
  bool requiresAllQubitsMeasurement = false;
  std::string name;     // Specific device name (e.g., "Garnet")
  std::string provider; // Provider name (e.g., "IQM")
  Aws::Braket::Model::DeviceType deviceType =
      Aws::Braket::Model::DeviceType::NOT_SET;

  // Sites
  std::vector<std::unique_ptr<AMAZON_BRAKET_QDMI_Site_impl_d>> sites;
  std::vector<AMAZON_BRAKET_QDMI_Site_impl_d*> sitesPtr;
  std::unordered_map<std::string, AMAZON_BRAKET_QDMI_Site_impl_d*> sitesMap;

  // Supported operations
  std::vector<std::unique_ptr<AMAZON_BRAKET_QDMI_Operation_impl_d>> operations;
  std::vector<AMAZON_BRAKET_QDMI_Operation_impl_d*> allOperationsPtr;
  std::vector<AMAZON_BRAKET_QDMI_Operation_impl_d*> operationsPtr;
  std::vector<AMAZON_BRAKET_QDMI_Operation_impl_d*> supportedOperationsPtr;
  std::unordered_map<std::string, AMAZON_BRAKET_QDMI_Operation_impl_d*>
      operationsMap;

  /// An absent map represents full connectivity.
  std::optional<std::vector<AMAZON_BRAKET_QDMI_Site_impl_d*>> couplingMap;
};

/**
 * @brief Main device singleton managing Amazon Braket device access.
 *
 * Design Rationale:
 * This singleton enables a quantum software stack to initialize AWS SDK once
 * (expensive), then concurrently address multiple AWS QPUs through separate
 * sessions (e.g., simultaneously submit to IQM Garnet, and AWS SV1).
 *
 * Multi-Credential Support:
 * When multiple users (with different AWS credentials) connect to the same
 * device ARN, the immutable device architecture is fetched once and cached.
 * Only mutable (status, operation, site) properties and credentials differ per
 * session.
 *
 * The singleton coordinates:
 * - AWS SDK initialization/shutdown lifecycle
 * - Session registry (one session per user+device combination)
 * - Device architecture cache (one entry per unique device ARN)
 * - Unique job ID generation across all devices
 * - Thread-safe access to shared resources
 */
class Device final {
  std::unordered_map<AMAZON_BRAKET_QDMI_Device_Session,
                     std::unique_ptr<AMAZON_BRAKET_QDMI_Device_Session_impl_d>>
      sessions_;
  mutable std::mutex sessionsMutex_;

  // Cache of device architecture keyed by device ARN
  std::unordered_map<std::string, std::shared_ptr<DeviceArchitecture>>
      deviceCache_;
  mutable std::mutex deviceCacheMutex_;

  std::mt19937_64 rng_{std::random_device{}()};
  mutable std::mutex rngMutex_;
  std::uniform_int_distribution<> dis_{0, std::numeric_limits<int>::max()};

  Device();

public:
  Device(Device&&) = delete;
  Device& operator=(Device&&) = delete;
  Device(const Device&) = delete;
  Device& operator=(const Device&) = delete;

  [[nodiscard]] static Device& get() {
    static Device instance;
    return instance;
  }

  ~Device() = default;

  auto sessionAlloc(AMAZON_BRAKET_QDMI_Device_Session* session) -> QDMI_STATUS;
  auto sessionFree(AMAZON_BRAKET_QDMI_Device_Session session) -> void;
  auto clear() -> void;
  static auto queryProperty(QDMI_Device_Property prop, size_t size, void* value,
                            size_t* sizeRet) -> QDMI_STATUS;
  auto generateUniqueID() -> int;

  // Device architecture cache access
  auto getCachedArchitecture(const std::string& deviceArn) const
      -> std::shared_ptr<DeviceArchitecture>;
  auto setCachedArchitecture(const std::string& deviceArn,
                             std::shared_ptr<DeviceArchitecture> architecture)
      -> void;
};

} // namespace amazon::braket::qdmi

/**
 * @brief Device session implementation - one instance per user+device
 * combination.
 *
 * Each session represents a connection to a specific AWS Braket device with
 * the credentials selected by the AWS SDK environment. Multiple sessions can
 * exist concurrently to address different QPUs.
 */
struct AMAZON_BRAKET_QDMI_Device_Session_impl_d {
private:
  bool initialized_ = false;

  int32_t requestTimeoutMs_ = 0;
  std::string region_;
  std::string deviceArn_;
  std::string reservationArn_; // Optional - session default reserved window

  // Simulators: shared_ptr to the singleton-cached DeviceArchitecture object
  //             (no second copy; same object as in Device::deviceCache_).
  // QPUs:        holds one full session-owned architecture.
  mutable std::shared_ptr<amazon::braket::qdmi::DeviceArchitecture>
      cachedArchitecture_;
  // Serializes initial architecture publication and later status refreshes.
  // A session publishes its site and operation handles only once.
  mutable std::mutex architectureFetchMutex_;
  mutable std::mutex cachedArchitectureMutex_;
  mutable std::optional<size_t> queueLength_;

  // Mutable device status (re-fetched per query, can change over time)
  mutable std::atomic<QDMI_Device_Status> braketDeviceStatus_{
      QDMI_DEVICE_STATUS_OFFLINE};

  std::unordered_map<AMAZON_BRAKET_QDMI_Device_Job,
                     std::unique_ptr<AMAZON_BRAKET_QDMI_Device_Job_impl_d>>
      jobs_;
  mutable std::mutex jobsMutex_;

  std::atomic_size_t prefetchEpoch_{0};
  std::timed_mutex fastWait_;
  std::jthread pollTimer_;
  auto pollPendingJobs(const std::stop_token& stop) -> void;

  // Keep one provider per session so refreshable credentials are shared by
  // every AWS client used for that session.
  std::shared_ptr<Aws::Auth::AWSCredentialsProvider> credentialsProvider_;
  std::unique_ptr<Aws::Braket::BraketClient> client_;
  std::unique_ptr<Aws::S3::S3Client> s3Client_;
  std::unique_ptr<Aws::STS::STSClient> stsClient_;
  std::unique_ptr<Aws::Utils::Threading::Executor> submissionExecutor_;
  std::unique_ptr<Aws::Utils::Threading::Executor> resultExecutor_;

  std::once_flag resultExecutorInit_;
  struct S3Destination {
    std::string bucket;
    std::string prefix;
  };
  std::optional<S3Destination> defaultS3Destination_;
  mutable std::mutex defaultS3DestinationMutex_;

public:
  ~AMAZON_BRAKET_QDMI_Device_Session_impl_d();
  auto init() -> QDMI_STATUS;
  auto setParameter(QDMI_Device_Session_Parameter param, size_t size,
                    const void* value) -> QDMI_STATUS;
  auto createDeviceJob(AMAZON_BRAKET_QDMI_Device_Job* job) -> QDMI_STATUS;
  auto openDeviceJob(const char* jobId, AMAZON_BRAKET_QDMI_Device_Job* job)
      -> QDMI_STATUS;
  auto freeDeviceJob(AMAZON_BRAKET_QDMI_Device_Job job) -> void;
  auto queryDeviceProperty(QDMI_Device_Property prop, size_t size, void* value,
                           size_t* sizeRet) const -> QDMI_STATUS;
  auto querySiteProperty(AMAZON_BRAKET_QDMI_Site_impl_d* site,
                         QDMI_Site_Property prop, size_t size, void* value,
                         size_t* sizeRet) const -> QDMI_STATUS;
  auto queryOperationProperty(
      AMAZON_BRAKET_QDMI_Operation_impl_d* operation, size_t numSites,
      const AMAZON_BRAKET_QDMI_Site_impl_d* const* sites, size_t numParams,
      const double* params, QDMI_Operation_Property prop, size_t size,
      void* value, size_t* sizeRet) const -> QDMI_STATUS;

  auto resolveS3Destination(const std::string& jobS3Uri,
                            S3Destination& destination) -> QDMI_STATUS;

private:
  /// Cache session metadata; refresh device status and queue length on request.
  auto fetchDeviceArchitecture(bool refreshStatus) const -> QDMI_STATUS;

  [[nodiscard]] auto getClient() const -> Aws::Braket::BraketClient* {
    return client_.get();
  }
  [[nodiscard]] auto getDeviceArn() const -> const std::string& {
    return deviceArn_;
  }
  [[nodiscard]] auto getRegion() const -> const std::string& { return region_; }
  [[nodiscard]] auto getReservationArn() const -> const std::string& {
    return reservationArn_;
  }
  [[nodiscard]] auto getS3Client() const -> Aws::S3::S3Client* {
    return s3Client_.get();
  }

  // Allow Job to access session internals
  friend struct AMAZON_BRAKET_QDMI_Device_Job_impl_d;
  friend struct AMAZON_BRAKET_QDMI_Device_Session_TestAccess;
};

/**
 * @brief Device job implementation.
 */
struct AMAZON_BRAKET_QDMI_Device_Job_impl_d {
private:
  AMAZON_BRAKET_QDMI_Device_Session_impl_d* session_;
  int id_ = 0;

  /// Quantum task execution status (lifecycle tracking)
  /// CREATED → SUBMITTED → QUEUED → RUNNING → DONE/CANCELED/FAILED
  /// - CREATED: Local job object is still configurable
  /// - SUBMITTED: Accepted locally; AWS submission may still be in flight
  /// - QUEUED: Task is waiting in the AWS device queue
  /// - RUNNING: Currently executing on quantum hardware
  /// - DONE: Execution completed successfully, results available
  /// - CANCELED: User canceled before completion
  /// - FAILED: Execution failed due to error
  mutable std::atomic<QDMI_Job_Status> status_{QDMI_JOB_STATUS_CREATED};
  bool submitting_ = false; ///< Submission is being prepared, queued, or sent
  bool submissionStarted_ = false; ///< Worker has committed to calling AWS

  QDMI_Program_Format format_ = QDMI_PROGRAM_FORMAT_QASM3;
  bool programSet_ = false;
  size_t shots_ = 100;
  std::string taskArn_;
  bool retrieved_ = false;

  /// Optional per-job S3 override. Automatic destination resolution applies
  /// when this is empty.
  std::string jobS3Uri_;
  // Access while holding jobMutex_.
  [[nodiscard]] auto effectiveReservationArn() const -> const std::string&;
  std::string reservationArn_; // Optional - dedicate task to a reserved window

  std::shared_future<void> jobHandle_;
  /// Active workers share the lock. Destruction takes it exclusively.
  std::shared_ptr<std::shared_mutex> prefetchMutex_;
  std::stop_source stopPrefetch_;
  mutable std::atomic<bool> pollAgain_{false};
  std::atomic<QDMI_STATUS> submissionError_{QDMI_SUCCESS};
  struct Program {
    std::string source;
    std::mutex mutex;
    Aws::Utils::Json::JsonView reference; ///< Points into resultManifest_
    std::string adaptedSource;
    std::optional<amazon::braket::qdmi::Measurements> measurements;
    std::optional<amazon::braket::qdmi::Histogram> histogram;
  };
  mutable std::vector<Program> programs_;
  mutable std::vector<QDMI_Job_Status> programStatuses_;
  mutable std::optional<Aws::Utils::Json::JsonValue> resultManifest_;
  mutable std::string outputS3Bucket_;
  mutable std::string outputS3Directory_;
  mutable std::mutex jobMutex_;
  mutable std::timed_mutex statusMutex_;
  mutable Aws::Braket::Model::GetQuantumTaskOutcomeCallable pendingPoll_;
  mutable std::mutex resultsMutex_;
  mutable bool prefetchStarted_ = false;

  // Protected by jobMutex_. An empty ETag marks a pending download.
  mutable bool listFailed_ = false;
  mutable std::string earlyBucket_;
  mutable std::unordered_map<std::string, Aws::S3::Model::GetObjectResult>
      earlyResults_;

  template <class Work> auto enqueue(Work work) const noexcept -> void;
  auto scanResults(bool final) const noexcept -> void;
  auto startPrefetch(
      std::optional<size_t> programIndex = std::nullopt) const noexcept -> void;
  auto awaitSubmission() const -> QDMI_STATUS;
  /// Requires resultsMutex_.
  auto fetchResultManifest() const -> QDMI_STATUS;
  /// Requires the program mutex.
  auto fetchMeasurements(size_t programIndex) const -> QDMI_STATUS;
  auto readResultJson(const std::string& relativePath,
                      Aws::Utils::Json::JsonValue& json,
                      bool* missingKey = nullptr,
                      std::ptrdiff_t programIndex = -1) const -> QDMI_STATUS;
  auto resolveResultJson(Aws::Utils::Json::JsonView& value,
                         Aws::Utils::Json::JsonValue& json,
                         const std::string& directory = {},
                         std::ptrdiff_t programIndex = -1) const -> QDMI_STATUS;
  auto supportsPrograms(QDMI_Program_Format format, size_t count,
                        size_t shots) const -> QDMI_STATUS;
  /// Write the reported position to a non-null `queuePosition` for a queued
  /// task.
  auto updateFromTask(const Aws::Braket::Model::GetQuantumTaskResult& task,
                      QDMI_Job_Status* status,
                      std::optional<size_t>* queuePosition = nullptr) const
      -> QDMI_STATUS;
  using WaitClock = amazon::braket::qdmi::detail::WaitClock;
  static constexpr auto BACKGROUND_INTERVAL = std::chrono::milliseconds{500};
  static constexpr auto POLL_INTERVAL = std::chrono::milliseconds{160};
  enum class Poll : std::uint8_t { CHECK, WAIT, PREFETCH };
  mutable WaitClock::time_point nextPoll_ = WaitClock::time_point::min();
  /// Poll the QuantumTask status. A non-null `queuePosition` requests the
  /// `QueueInfo` attribute and receives the position from the same response.
  auto
  refreshStatus(QDMI_Job_Status* status, std::optional<size_t>* queuePosition,
                WaitClock::time_point deadline = WaitClock::time_point::max(),
                Poll poll = Poll::CHECK) const -> QDMI_STATUS;
  auto
  wait(size_t timeout,
       const amazon::braket::qdmi::detail::JobWaitFunctions& functions) const
      -> QDMI_STATUS {
    const auto currentStatus = status_.load();
    if (currentStatus == QDMI_JOB_STATUS_CREATED) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }

    if (currentStatus == QDMI_JOB_STATUS_DONE ||
        currentStatus == QDMI_JOB_STATUS_FAILED ||
        currentStatus == QDMI_JOB_STATUS_CANCELED) {
      return submissionError_.load();
    }

    auto start = functions.now(functions.context);
    auto activeSince = start;
    const auto deadline =
        amazon::braket::qdmi::detail::waitDeadline(start, timeout);
    QDMI_Job_Status checkedStatus = QDMI_JOB_STATUS_CREATED;

    while (true) {
      const QDMI_STATUS result =
          functions.checkStatus(functions.context, &checkedStatus, deadline);
      if (result != QDMI_SUCCESS) {
        return result;
      }

      if (checkedStatus == QDMI_JOB_STATUS_DONE ||
          checkedStatus == QDMI_JOB_STATUS_FAILED ||
          checkedStatus == QDMI_JOB_STATUS_CANCELED) {
        return QDMI_SUCCESS;
      }

      // Count from queueing or execution so uploads, short tasks and
      // finite waits stay on the fast cadence.
      auto interval = POLL_INTERVAL;
      if (checkedStatus == QDMI_JOB_STATUS_SUBMITTED) {
        activeSince = start;
      } else if (timeout == 0 &&
                 start - activeSince >= std::chrono::seconds{2}) {
        // Reserve fast polling for running tasks that can return results.
        if (programSet_ && checkedStatus == QDMI_JOB_STATUS_QUEUED) {
          interval = BACKGROUND_INTERVAL;
        } else {
          functions.waitForTurn(functions.context, start + BACKGROUND_INTERVAL);
        }
      }
      const auto now = functions.now(functions.context);
      if (now >= deadline) {
        return QDMI_ERROR_TIMEOUT;
      }

      // Count the request time toward the interval between poll starts.
      const auto next = std::min(deadline, start + interval);
      if (now < next) {
        functions.sleepFor(functions.context, next - now);
      }
      start = std::max(now, next);
    }
  }

  friend struct AMAZON_BRAKET_QDMI_Device_Job_TestAccess;
  friend struct AMAZON_BRAKET_QDMI_Device_Session_impl_d;

public:
  explicit AMAZON_BRAKET_QDMI_Device_Job_impl_d(
      AMAZON_BRAKET_QDMI_Device_Session_impl_d* session)
      : session_(session),
        id_(amazon::braket::qdmi::Device::get().generateUniqueID()) {}

  ~AMAZON_BRAKET_QDMI_Device_Job_impl_d();

  auto getSession() -> AMAZON_BRAKET_QDMI_Device_Session_impl_d* {
    return session_;
  }

  auto setParameter(QDMI_Device_Job_Parameter param, size_t size,
                    const void* value) -> QDMI_STATUS;
  auto setPrograms(QDMI_Program_Format format, size_t count,
                   const size_t* sizes, const void* const* programs)
      -> QDMI_STATUS;
  auto getProgram(size_t programIndex, size_t size, void* data,
                  size_t* sizeRet) const -> QDMI_STATUS;
  auto getProgramStatus(size_t programIndex, QDMI_Job_Status* status) const
      -> QDMI_STATUS;
  auto queryProperty(QDMI_Device_Job_Property prop, size_t size, void* value,
                     size_t* sizeRet) const -> QDMI_STATUS;
  auto submit() -> QDMI_STATUS;
  auto cancel() -> QDMI_STATUS;
  auto check(QDMI_Job_Status* status) const -> QDMI_STATUS;
  auto wait(size_t timeout) const -> QDMI_STATUS;
  auto getResults(size_t programIndex, QDMI_Job_Result result, size_t size,
                  void* data, size_t* sizeRet) const -> QDMI_STATUS;
};
