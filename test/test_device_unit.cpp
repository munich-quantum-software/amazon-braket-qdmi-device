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
 * @file test_device_unit.cpp
 * @brief Offline unit tests for the Amazon Braket QDMI device.
 *
 * These tests exercise local code paths only, without making any real AWS API
 * calls.
 *
 * Fixtures:
 *  - AmazonBraketQDMIOfflineTest   : session allocated but NOT initialised
 *  - AmazonBraketQDMILocalJobTest  : session initialised with fake credentials
 */

#include "amazon-braket-qdmi-device/Device.hpp"
#include "amazon-braket-qdmi-device/DeviceParser.hpp"
#include "amazon-braket-qdmi-device/Queue.hpp"
#include "amazon-braket-qdmi-device/Wait.hpp"
#include "amazon-braket-qdmi-device/constants.hpp"
#include "amazon_braket_qdmi/conformance.hpp"
#include "amazon_braket_qdmi/device.h"

#include "../src/study_trace.hpp"
#include "CapabilityFixtures.hpp"
#include "NativeCapabilitySnapshots.hpp"

#include "aws/braket/BraketClient.h"
#include "aws/braket/BraketErrors.h"
#include "aws/braket/BraketServiceClientModel.h"
#include "aws/braket/model/ActionMetadata.h"
#include "aws/braket/model/Association.h"
#include "aws/braket/model/AssociationType.h"
#include "aws/braket/model/CancelQuantumTaskRequest.h"
#include "aws/braket/model/CancelQuantumTaskResult.h"
#include "aws/braket/model/CreateQuantumTaskRequest.h"
#include "aws/braket/model/CreateQuantumTaskResult.h"
#include "aws/braket/model/DeviceQueueInfo.h"
#include "aws/braket/model/DeviceStatus.h"
#include "aws/braket/model/DeviceType.h"
#include "aws/braket/model/GetDeviceRequest.h"
#include "aws/braket/model/GetDeviceResult.h"
#include "aws/braket/model/GetQuantumTaskRequest.h"
#include "aws/braket/model/GetQuantumTaskResult.h"
#include "aws/braket/model/QuantumTaskAdditionalAttributeName.h"
#include "aws/braket/model/QuantumTaskQueueInfo.h"
#include "aws/braket/model/QuantumTaskStatus.h"
#include "aws/core/Aws.h"
#include "aws/core/client/AWSError.h"
#include "aws/core/client/ClientConfiguration.h"
#include "aws/core/client/CoreErrors.h"
#include "aws/core/client/RetryStrategy.h"
#include "aws/core/config/ConfigAndCredentialsCacheManager.h"
#include "aws/core/http/HttpClientFactory.h"
#include "aws/core/http/HttpResponse.h"
#include "aws/core/http/HttpTypes.h"
#include "aws/core/http/standard/StandardHttpResponse.h"
#include "aws/core/utils/DateTime.h"
#include "aws/core/utils/logging/AWSLogging.h"
#include "aws/core/utils/logging/LogLevel.h"
#include "aws/core/utils/logging/LogSystemInterface.h"
#include "aws/core/utils/memory/AWSMemory.h"
#include "aws/core/utils/memory/stl/AWSStringStream.h"
#include "aws/core/utils/stream/ResponseStream.h"
#include "aws/core/utils/threading/Executor.h"
#include "aws/s3/S3Client.h"
#include "aws/s3/S3Errors.h"
#include "aws/s3/S3ServiceClientModel.h"
#include "aws/s3/model/CreateBucketRequest.h"
#include "aws/s3/model/GetObjectRequest.h"
#include "aws/s3/model/GetObjectResult.h"
#include "aws/s3/model/ListObjectsV2Request.h"
#include "aws/s3/model/ListObjectsV2Result.h"
#include "aws/s3/model/Object.h"
#include "aws/sts/STSClient.h"
#include "aws/sts/STSErrors.h"
#include "aws/sts/STSServiceClientModel.h"
#include "aws/sts/model/GetCallerIdentityResult.h"
#include "gmock/gmock-matchers.h"
#include "gtest/gtest.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <future>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <numbers>
#include <optional>
#include <queue>
#include <span>
#include <stdlib.h> // NOLINT(modernize-deprecated-headers): POSIX setenv/unsetenv
#include <string>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

struct AMAZON_BRAKET_QDMI_Device_Job_TestAccess {
  static auto awaitSubmission(AMAZON_BRAKET_QDMI_Device_Job job)
      -> QDMI_STATUS {
    return static_cast<QDMI_STATUS>(
        AMAZON_BRAKET_QDMI_device_job_query_property(
            job, QDMI_DEVICE_JOB_PROPERTY_ID, 0, nullptr, nullptr));
  }

  static auto poll(AMAZON_BRAKET_QDMI_Device_Job job, QDMI_Job_Status* status)
      -> QDMI_STATUS {
    return job->refreshStatus(
        status, nullptr, std::chrono::steady_clock::time_point::max(),
        AMAZON_BRAKET_QDMI_Device_Job_impl_d::Poll::PREFETCH);
  }

  static auto startPrefetch(AMAZON_BRAKET_QDMI_Device_Job job) -> void {
    job->startPrefetch();
  }

  static auto finishPrefetch(AMAZON_BRAKET_QDMI_Device_Job job) -> void {
    const std::scoped_lock lock(*job->prefetchMutex_);
    job->status_.store(QDMI_JOB_STATUS_DONE);
  }

  static auto setStatus(AMAZON_BRAKET_QDMI_Device_Job job,
                        const QDMI_Job_Status status) -> void {
    job->status_.store(status);
  }

  static auto
  wait(AMAZON_BRAKET_QDMI_Device_Job job, const size_t timeout,
       const amazon::braket::qdmi::detail::JobWaitFunctions& functions)
      -> QDMI_STATUS {
    job->status_.store(QDMI_JOB_STATUS_RUNNING);
    return job->wait(timeout, functions);
  }

  [[nodiscard]] static auto outputLocation(AMAZON_BRAKET_QDMI_Device_Job job)
      -> std::pair<std::string, std::string> {
    return {job->outputS3Bucket_, job->outputS3Directory_};
  }
};

struct AMAZON_BRAKET_QDMI_Device_Session_TestAccess {
  static auto holdFetchLock(AMAZON_BRAKET_QDMI_Device_Session session) {
    return std::unique_lock{session->architectureFetchMutex_};
  }

  static auto
  setResultExecutor(AMAZON_BRAKET_QDMI_Device_Session session,
                    std::unique_ptr<Aws::Utils::Threading::Executor> executor)
      -> void {
    std::call_once(session->resultExecutorInit_, [] {});
    session->resultExecutor_ = std::move(executor);
  }

  static auto stopSubmissions(AMAZON_BRAKET_QDMI_Device_Session session)
      -> void {
    session->submissionExecutor_->WaitUntilStopped();
  }

  static auto setArchitecture(
      AMAZON_BRAKET_QDMI_Device_Session session,
      std::shared_ptr<amazon::braket::qdmi::DeviceArchitecture> architecture)
      -> void {
    const std::scoped_lock lock(session->cachedArchitectureMutex_);
    session->cachedArchitecture_ = std::move(architecture);
  }

  static auto setClient(AMAZON_BRAKET_QDMI_Device_Session session,
                        std::unique_ptr<Aws::Braket::BraketClient> client)
      -> void {
    session->client_ = std::move(client);
  }

  static auto setS3Client(AMAZON_BRAKET_QDMI_Device_Session session,
                          std::unique_ptr<Aws::S3::S3Client> client) -> void {
    session->s3Client_ = std::move(client);
  }

  static auto setStsClient(AMAZON_BRAKET_QDMI_Device_Session session,
                           std::unique_ptr<Aws::STS::STSClient> client)
      -> void {
    session->stsClient_ = std::move(client);
  }

  static auto setRegion(AMAZON_BRAKET_QDMI_Device_Session session,
                        std::string region) -> void {
    session->region_ = std::move(region);
  }
};

namespace {
class StubBraketClient final : public Aws::Braket::BraketClient {
public:
  explicit StubBraketClient(
      Aws::Braket::Model::GetQuantumTaskResult result,
      const std::optional<Aws::Braket::BraketErrors> getError = std::nullopt,
      const std::optional<Aws::Braket::BraketErrors> cancelError = std::nullopt,
      const bool failGetAfterFirstCall = false,
      const std::optional<Aws::Braket::BraketErrors> createError = std::nullopt)
      : Aws::Braket::BraketClient(
            Aws::Auth::AWSCredentials{"access-key", "secret-key"},
            clientConfiguration()),
        result_(std::move(result)), getError_(getError),
        cancelError_(cancelError),
        failGetAfterFirstCall_(failGetAfterFirstCall),
        createError_(createError) {}

  auto GetDevice(const Aws::Braket::Model::GetDeviceRequest& request) const
      -> Aws::Braket::Model::GetDeviceOutcome override {
    static_cast<void>(request);
    ++deviceCalls_;
    Aws::Braket::Model::GetDeviceResult result;
    result.SetDeviceName("SV1");
    result.SetProviderName("Amazon Web Services");
    result.SetDeviceType(Aws::Braket::Model::DeviceType::SIMULATOR);
    result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::ONLINE);
    result.SetDeviceCapabilities(capabilities_);
    return result;
  }

  auto
  GetQuantumTask(const Aws::Braket::Model::GetQuantumTaskRequest& request) const
      -> Aws::Braket::Model::GetQuantumTaskOutcome override {
    const std::scoped_lock lock(taskMutex_);
    ++calls_;
    if (pollGate.valid()) {
      pollGate.wait_for(std::chrono::seconds{5});
    }
    requestedArn_ = request.GetQuantumTaskArn();
    const auto& attributes = request.GetAdditionalAttributeNames();
    requestedQueueInfo_ =
        std::ranges::find(
            attributes, Aws::Braket::Model::QuantumTaskAdditionalAttributeName::
                            QueueInfo) != attributes.end();
    if (getError_.has_value() && (!failGetAfterFirstCall_ || calls_ > 1)) {
      Aws::Client::AWSError<Aws::Braket::BraketErrors> error{
          *getError_, "StubError", "stubbed GetQuantumTask failure", false};
      return Aws::Braket::BraketError{std::move(error)};
    }
    return result_;
  }

  auto CancelQuantumTask(
      const Aws::Braket::Model::CancelQuantumTaskRequest& request) const
      -> Aws::Braket::Model::CancelQuantumTaskOutcome override {
    const std::scoped_lock lock(taskMutex_);
    ++cancelCalls_;
    canceledArn_ = request.GetQuantumTaskArn();
    if (cancelError_.has_value()) {
      Aws::Client::AWSError<Aws::Braket::BraketErrors> error{
          *cancelError_, "StubError", "stubbed CancelQuantumTask failure",
          false};
      return Aws::Braket::BraketError{std::move(error)};
    }
    return Aws::Braket::Model::CancelQuantumTaskResult{};
  }

  auto CreateQuantumTask(
      const Aws::Braket::Model::CreateQuantumTaskRequest& request) const
      -> Aws::Braket::Model::CreateQuantumTaskOutcome override {
    ++createCalls_;
    {
      std::unique_lock lock(createMutex_);
      action_ = request.GetAction();
      shots_ = request.GetShots();
      outputBucket_ = request.GetOutputS3Bucket();
      outputPrefix_ = request.GetOutputS3KeyPrefix();
      if (!request.GetAssociations().empty()) {
        reservationArn_ = request.GetAssociations().front().GetArn();
      }
      createChanged_.notify_all();
      createChanged_.wait(lock,
                          [this] { return !blockCreate_ || releaseCreate_; });
    }
    if (createError_.has_value()) {
      Aws::Client::AWSError<Aws::Braket::BraketErrors> error{
          *createError_, "StubError", "stubbed CreateQuantumTask failure",
          false};
      return Aws::Braket::BraketError{std::move(error)};
    }
    return Aws::Braket::Model::CreateQuantumTaskResult{}.WithQuantumTaskArn(
        "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id");
  }

  auto enableProgramSets(const size_t minimumShots = 0) -> void {
    Aws::Utils::Json::JsonValue capabilities(capabilities_);
    auto action = capabilities.View().GetObject("action").Materialize();
    action.WithObject(
        "braket.ir.openqasm.program_set",
        Aws::Utils::Json::JsonValue{
            R"({"version":["1"],"maximumExecutables":100,"minimumTotalShots":2,"maximumTotalShots":1000})"});
    capabilities.WithObject("action", std::move(action));
    capabilities_ = capabilities.View().WriteCompact();
    if (minimumShots != 0) {
      setShotsRange(minimumShots, 1000);
    }
  }
  auto setShotsRange(const size_t minimum, const size_t maximum) -> void {
    Aws::Utils::Json::JsonValue capabilities(capabilities_);
    capabilities.WithObject(
        "service", Aws::Utils::Json::JsonValue{"{\"shotsRange\":[" +
                                               std::to_string(minimum) + "," +
                                               std::to_string(maximum) + "]}"});
    capabilities_ = capabilities.View().WriteCompact();
  }
  [[nodiscard]] auto action() const -> std::string {
    const std::scoped_lock lock(createMutex_);
    return action_;
  }
  [[nodiscard]] auto shots() const -> int64_t {
    const std::scoped_lock lock(createMutex_);
    return shots_;
  }

  [[nodiscard]] auto calls() const -> size_t {
    const std::scoped_lock lock(taskMutex_);
    return calls_;
  }
  [[nodiscard]] auto deviceCalls() const -> size_t { return deviceCalls_; }
  [[nodiscard]] auto cancelCalls() const -> size_t {
    const std::scoped_lock lock(taskMutex_);
    return cancelCalls_;
  }
  [[nodiscard]] auto requestedArn() const -> std::string {
    const std::scoped_lock lock(taskMutex_);
    return requestedArn_;
  }
  [[nodiscard]] auto requestedQueueInfo() const -> bool {
    const std::scoped_lock lock(taskMutex_);
    return requestedQueueInfo_;
  }
  [[nodiscard]] auto canceledArn() const -> std::string {
    const std::scoped_lock lock(taskMutex_);
    return canceledArn_;
  }
  [[nodiscard]] auto createCalls() const -> size_t {
    return createCalls_.load();
  }
  [[nodiscard]] auto outputBucket() const -> std::string {
    const std::scoped_lock lock(createMutex_);
    return outputBucket_;
  }
  [[nodiscard]] auto outputPrefix() const -> std::string {
    const std::scoped_lock lock(createMutex_);
    return outputPrefix_;
  }
  [[nodiscard]] auto reservationArn() const -> std::string {
    const std::scoped_lock lock(createMutex_);
    return reservationArn_;
  }
  std::shared_future<void> pollGate;

  auto blockCreate() -> void {
    const std::scoped_lock lock(createMutex_);
    blockCreate_ = true;
  }
  [[nodiscard]] auto waitForCreate(const size_t count = 1) const -> bool {
    std::unique_lock lock(createMutex_);
    return createChanged_.wait_for(
        lock, std::chrono::seconds{5},
        [this, count] { return createCalls_ >= count; });
  }
  auto releaseCreate() -> void {
    const std::scoped_lock lock(createMutex_);
    releaseCreate_ = true;
    createChanged_.notify_all();
  }

private:
  static auto clientConfiguration() -> Aws::Client::ClientConfiguration {
    Aws::Client::ClientConfiguration config;
    config.region = "us-east-1";
    return config;
  }

  std::string capabilities_{amazon::braket::qdmi::test::SV1};
  mutable std::string action_;
  mutable int64_t shots_ = 0;
  Aws::Braket::Model::GetQuantumTaskResult result_;
  std::optional<Aws::Braket::BraketErrors> getError_;
  std::optional<Aws::Braket::BraketErrors> cancelError_;
  bool failGetAfterFirstCall_;
  std::optional<Aws::Braket::BraketErrors> createError_;
  mutable size_t calls_ = 0;
  mutable std::mutex taskMutex_;
  mutable std::atomic<size_t> deviceCalls_ = 0;
  mutable size_t cancelCalls_ = 0;
  mutable std::string requestedArn_;
  mutable bool requestedQueueInfo_ = false;
  mutable std::string canceledArn_;
  mutable std::atomic<size_t> createCalls_ = 0;
  mutable std::mutex createMutex_;
  mutable std::condition_variable createChanged_;
  mutable bool blockCreate_ = false;
  mutable bool releaseCreate_ = false;
  mutable std::string outputBucket_;
  mutable std::string outputPrefix_;
  mutable std::string reservationArn_;
};

class StubStsClient final : public Aws::STS::STSClient {
public:
  explicit StubStsClient(
      const std::optional<Aws::STS::STSErrors> error = std::nullopt,
      std::string account = "123456789012")
      : Aws::STS::STSClient(Aws::Auth::AWSCredentials{"access", "secret"}),
        error_(error), account_(std::move(account)) {}

  auto GetCallerIdentity(
      const Aws::STS::Model::GetCallerIdentityRequest& request) const
      -> Aws::STS::Model::GetCallerIdentityOutcome override {
    static_cast<void>(request);
    ++calls_;
    if (error_.has_value()) {
      Aws::Client::AWSError<Aws::STS::STSErrors> error{
          *error_, "StubError", "stubbed STS failure", false};
      return Aws::STS::STSError{std::move(error)};
    }
    return Aws::STS::Model::GetCallerIdentityResult{}.WithAccount(account_);
  }

  [[nodiscard]] auto calls() const -> size_t { return calls_; }

private:
  std::optional<Aws::STS::STSErrors> error_;
  std::string account_;
  mutable size_t calls_ = 0;
};

class StubS3Client final : public Aws::S3::S3Client {
public:
  struct Configuration {
    std::optional<Aws::S3::S3Errors> createError = std::nullopt;
    std::optional<Aws::S3::S3Errors> getObjectError = std::nullopt;
    Aws::Http::HttpResponseCode responseCode =
        Aws::Http::HttpResponseCode::REQUEST_NOT_MADE;
    std::string exceptionName = "StubError";
    std::string errorMessage = "stubbed S3 failure";
    std::string resultJson =
        R"({"measuredQubits":[0,1],"measurements":[[0,0],[1,1]]})";
    std::optional<std::string> failingKey = std::nullopt;
  };

  StubS3Client()
      : Aws::S3::S3Client(Aws::Auth::AWSCredentials{"access", "secret"}) {}

  explicit StubS3Client(Configuration configuration)
      : Aws::S3::S3Client(Aws::Auth::AWSCredentials{"access", "secret"}),
        configuration_(std::move(configuration)) {}

  auto CreateBucket(const Aws::S3::Model::CreateBucketRequest& request) const
      -> Aws::S3::Model::CreateBucketOutcome override {
    ++createCalls_;
    bucket_ = request.GetBucket();
    hasLocationConstraint_ = request.CreateBucketConfigurationHasBeenSet();
    if (configuration_.createError.has_value()) {
      Aws::Client::AWSError<Aws::S3::S3Errors> error{
          *configuration_.createError, configuration_.exceptionName,
          configuration_.errorMessage, false};
      error.SetResponseCode(configuration_.responseCode);
      return Aws::S3::S3Error{std::move(error)};
    }
    return Aws::S3::Model::CreateBucketResult{};
  }

  std::map<std::string, std::string> listedETags;

  auto ListObjectsV2(const Aws::S3::Model::ListObjectsV2Request& request) const
      -> Aws::S3::Model::ListObjectsV2Outcome override {
    Aws::S3::Model::ListObjectsV2Result result;
    for (const auto& [key, etag] : listedETags) {
      if (key.starts_with(request.GetPrefix())) {
        result.AddContents(
            Aws::S3::Model::Object{}.WithKey(key).WithETag(etag));
      }
    }
    return result;
  }

  auto GetObject(const Aws::S3::Model::GetObjectRequest& request) const
      -> Aws::S3::Model::GetObjectOutcome override {
    std::unique_lock lock(getMutex_);
    const auto call = ++getObjectCalls_;
    getChanged_.notify_all();
    getChanged_.wait(lock, [this, call] {
      return call <= skipGets_ || call > blockedGets_ || releaseGets_;
    });
    getObjectBucket_ = request.GetBucket();
    getObjectKey_ = request.GetKey();
    if (configuration_.getObjectError.has_value() &&
        (!configuration_.failingKey.has_value() ||
         *configuration_.failingKey == request.GetKey())) {
      Aws::Client::AWSError<Aws::S3::S3Errors> error{
          *configuration_.getObjectError, configuration_.exceptionName,
          configuration_.errorMessage, false};
      error.SetResponseCode(configuration_.responseCode);
      return Aws::S3::S3Error{std::move(error)};
    }
    Aws::S3::Model::GetObjectResult result;
    result.SetETag("initial");
    const auto object = objects_.find(request.GetKey());
    result.ReplaceBody(Aws::New<Aws::StringStream>(
        "AmazonBraketQDMIResult",
        object == objects_.end() ? configuration_.resultJson : object->second));
    return Aws::S3::Model::GetObjectOutcome{std::move(result)};
  }

  auto setResult(std::string key, std::string json) -> void {
    objects_.emplace(std::move(key), std::move(json));
  }

  [[nodiscard]] auto createCalls() const -> size_t { return createCalls_; }
  [[nodiscard]] auto hasLocationConstraint() const -> bool {
    return hasLocationConstraint_;
  }
  [[nodiscard]] auto bucket() const -> const std::string& { return bucket_; }
  [[nodiscard]] auto getObjectCalls() const -> size_t {
    const std::scoped_lock lock(getMutex_);
    return getObjectCalls_;
  }
  [[nodiscard]] auto getObjectBucket() const -> std::string {
    const std::scoped_lock lock(getMutex_);
    return getObjectBucket_;
  }
  [[nodiscard]] auto getObjectKey() const -> std::string {
    const std::scoped_lock lock(getMutex_);
    return getObjectKey_;
  }
  auto blockGets(const size_t count, const size_t skip = 0) -> void {
    const std::scoped_lock lock(getMutex_);
    skipGets_ = skip;
    blockedGets_ = skip + count;
  }
  auto releaseGets() -> void {
    const std::scoped_lock lock(getMutex_);
    releaseGets_ = true;
    getChanged_.notify_all();
  }
  [[nodiscard]] auto waitForGets(const size_t count) const -> bool {
    std::unique_lock lock(getMutex_);
    return getChanged_.wait_for(lock, std::chrono::seconds{5}, [this, count] {
      return getObjectCalls_ >= count;
    });
  }

private:
  std::map<std::string, std::string> objects_;
  Configuration configuration_;
  mutable size_t createCalls_ = 0;
  mutable bool hasLocationConstraint_ = false;
  mutable std::string bucket_;
  mutable size_t getObjectCalls_ = 0;
  mutable std::mutex getMutex_;
  mutable std::condition_variable getChanged_;
  size_t skipGets_ = 0;
  size_t blockedGets_ = 0;
  bool releaseGets_ = false;
  mutable std::string getObjectBucket_;
  mutable std::string getObjectKey_;
};

class StubGetDeviceClient final : public Aws::Braket::BraketClient {
public:
  explicit StubGetDeviceClient(
      Aws::Braket::Model::GetDeviceResult result,
      const std::optional<Aws::Braket::BraketErrors> error = std::nullopt,
      const bool failAfterFirstCall = false,
      std::string exceptionName = "StubError",
      std::string errorMessage = "stubbed GetDevice failure")
      : Aws::Braket::BraketClient(
            Aws::Auth::AWSCredentials{"access-key", "secret-key"},
            clientConfiguration()),
        result_(std::move(result)), error_(error),
        failAfterFirstCall_(failAfterFirstCall),
        exceptionName_(std::move(exceptionName)),
        errorMessage_(std::move(errorMessage)) {}

  auto GetDevice(const Aws::Braket::Model::GetDeviceRequest& request) const
      -> Aws::Braket::Model::GetDeviceOutcome override {
    requestedArn_ = request.GetDeviceArn();
    ++calls_;
    if (error_.has_value() && (!failAfterFirstCall_ || calls_ > 1U)) {
      Aws::Client::AWSError<Aws::Braket::BraketErrors> error{
          *error_, exceptionName_, errorMessage_, false};
      return Aws::Braket::BraketError{std::move(error)};
    }
    return result_;
  }

  [[nodiscard]] auto calls() const -> size_t { return calls_; }
  [[nodiscard]] auto requestedArn() const -> const std::string& {
    return requestedArn_;
  }

private:
  static auto clientConfiguration() -> Aws::Client::ClientConfiguration {
    Aws::Client::ClientConfiguration config;
    config.region = "us-east-1";
    return config;
  }

  Aws::Braket::Model::GetDeviceResult result_;
  std::optional<Aws::Braket::BraketErrors> error_;
  bool failAfterFirstCall_;
  std::string exceptionName_;
  std::string errorMessage_;
  mutable size_t calls_ = 0;
  mutable std::string requestedArn_;
};

class ThrowingGetDeviceClient final : public Aws::Braket::BraketClient {
public:
  ThrowingGetDeviceClient()
      : Aws::Braket::BraketClient(
            Aws::Auth::AWSCredentials{"access-key", "secret-key"},
            clientConfiguration()) {}

  auto GetDevice([[maybe_unused]] const Aws::Braket::Model::GetDeviceRequest&
                     request) const
      -> Aws::Braket::Model::GetDeviceOutcome override {
    switch (calls_++) {
    case 0:
      throw std::bad_alloc{};
    case 1:
      throw std::invalid_argument{"stubbed invalid argument"};
    default:
      throw std::runtime_error{"stubbed unexpected failure"};
    }
  }

private:
  static auto clientConfiguration() -> Aws::Client::ClientConfiguration {
    Aws::Client::ClientConfiguration config;
    config.region = "us-east-1";
    return config;
  }

  mutable size_t calls_ = 0;
};

class ConcurrentGetDeviceClient final : public Aws::Braket::BraketClient {
public:
  explicit ConcurrentGetDeviceClient(Aws::Braket::Model::GetDeviceResult result)
      : Aws::Braket::BraketClient(
            Aws::Auth::AWSCredentials{"access-key", "secret-key"},
            clientConfiguration()),
        result_(std::move(result)) {}

  auto GetDevice([[maybe_unused]] const Aws::Braket::Model::GetDeviceRequest&
                     request) const
      -> Aws::Braket::Model::GetDeviceOutcome override {
    std::unique_lock lock(mutex_);
    ++calls_;
    callsChanged_.notify_all();
    if (calls_ == 1U) {
      // On an unsynchronized implementation, let the second cache miss return
      // and publish its independent architecture first. With serialized
      // publication, this wait expires before the second status refresh.
      callsChanged_.wait_for(lock, std::chrono::milliseconds{250},
                             [this] { return calls_ >= 2U; });
      if (calls_ >= 2U) {
        lock.unlock();
        std::this_thread::sleep_for(std::chrono::milliseconds{25});
      }
    }
    return result_;
  }

  [[nodiscard]] auto waitForFirstCall() const -> bool {
    std::unique_lock lock(mutex_);
    return callsChanged_.wait_for(lock, std::chrono::seconds{5},
                                  [this] { return calls_ >= 1U; });
  }

private:
  static auto clientConfiguration() -> Aws::Client::ClientConfiguration {
    Aws::Client::ClientConfiguration config;
    config.region = "us-east-1";
    return config;
  }

  Aws::Braket::Model::GetDeviceResult result_;
  mutable std::mutex mutex_;
  mutable std::condition_variable callsChanged_;
  mutable size_t calls_ = 0;
};

auto installParsedArchitecture(AMAZON_BRAKET_QDMI_Device_Session session,
                               ParsedDeviceProperties properties)
    -> std::shared_ptr<amazon::braket::qdmi::DeviceArchitecture> {
  auto architecture =
      std::make_shared<amazon::braket::qdmi::DeviceArchitecture>();
  architecture->supportPhysicalQubits = properties.supportPhysicalQubits;
  architecture->supportVerbatim = properties.supportVerbatim;
  architecture->requiresAllQubitsMeasurement =
      properties.requiresAllQubitsMeasurement;
  architecture->sites = std::move(properties.sites);
  architecture->sitesPtr = std::move(properties.sitesPtr);
  architecture->sitesMap = std::move(properties.sitesMap);
  architecture->operations = std::move(properties.operations);
  architecture->allOperationsPtr = std::move(properties.allOperationsPtr);
  architecture->operationsPtr = std::move(properties.operationsPtr);
  architecture->supportedOperationsPtr =
      std::move(properties.supportedOperationsPtr);
  architecture->operationsMap = std::move(properties.operationsMap);
  architecture->couplingMap = std::move(properties.couplingMap);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setArchitecture(session,
                                                                architecture);
  return architecture;
}

struct WaitState {
  QDMI_STATUS checkResult = QDMI_SUCCESS;
  size_t finishOnCheck = 0;
  amazon::braket::qdmi::detail::WaitClock::duration elapsed{};
  size_t checkCalls = 0;
  size_t nowCalls = 0;
  size_t sleepCalls = 0;
  std::chrono::steady_clock::duration slept{};
};

auto makeWaitFunctions(WaitState& state)
    -> amazon::braket::qdmi::detail::JobWaitFunctions {
  return {
      .context = &state,
      .checkStatus =
          [](void* context, QDMI_Job_Status* status,
             amazon::braket::qdmi::detail::WaitClock::time_point) {
            auto* waitState = static_cast<WaitState*>(context);
            ++waitState->checkCalls;
            *status = waitState->checkCalls == waitState->finishOnCheck
                          ? QDMI_JOB_STATUS_DONE
                          : QDMI_JOB_STATUS_RUNNING;
            return waitState->checkResult;
          },
      .now =
          [](void* context) {
            auto* waitState = static_cast<WaitState*>(context);
            ++waitState->nowCalls;
            return amazon::braket::qdmi::detail::WaitClock::time_point{} +
                   (waitState->nowCalls == 1U
                        ? amazon::braket::qdmi::detail::WaitClock::duration{}
                        : waitState->elapsed);
          },
      .waitForTurn =
          [](void*, std::chrono::steady_clock::time_point) {
            ADD_FAILURE() << "Unexpected polling backoff";
          },
      .sleepFor =
          [](void* context, std::chrono::steady_clock::duration duration) {
            auto* waitState = static_cast<WaitState*>(context);
            waitState->slept = duration;
            waitState->elapsed += duration;
            ++waitState->sleepCalls;
          },
  };
}

TEST(AmazonBraketQDMIWaitTimeoutTest, TimeoutUsesSecondsWithoutNarrowing) {
  using amazon::braket::qdmi::detail::WaitClock;
  using amazon::braket::qdmi::detail::waitDeadline;

  const auto start = WaitClock::now();
  EXPECT_EQ(waitDeadline(start, 1U), start + std::chrono::seconds{1});
  EXPECT_EQ(waitDeadline(start, 0U), WaitClock::time_point::max());
  EXPECT_GT(waitDeadline(start, std::numeric_limits<size_t>::max()), start);
}

constexpr const char* BELL_STATE_PROGRAM = "OPENQASM 3.0;\n"
                                           "qubit[2] q;\n"
                                           "bit[2] c;\n"
                                           "h q[0];\n"
                                           "cnot q[0], q[1];\n"
                                           "c[0] = measure q[0];\n"
                                           "c[1] = measure q[1];\n";

constexpr auto IDLE_QUBIT = std::to_array("OPENQASM 2.0;\nqreg q[1];\n");

auto setProgram(AMAZON_BRAKET_QDMI_Device_Job job, const char* program,
                const size_t size) -> int {
  const QDMI_Program_Format format = QDMI_PROGRAM_FORMAT_QASM3;
  const void* payload = program;
  return AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 1, &size,
                                                    &payload);
}

auto createConfiguredJob(AMAZON_BRAKET_QDMI_Device_Session session)
    -> AMAZON_BRAKET_QDMI_Device_Job {
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  if (AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job) !=
          QDMI_SUCCESS ||
      setProgram(job, BELL_STATE_PROGRAM, strlen(BELL_STATE_PROGRAM) + 1) !=
          QDMI_SUCCESS) {
    AMAZON_BRAKET_QDMI_device_job_free(job);
    return nullptr;
  }
  return job;
}

auto submitAndAwaitAcceptance(AMAZON_BRAKET_QDMI_Device_Job job) -> int {
  const auto result = AMAZON_BRAKET_QDMI_device_job_submit(job);
  return result == QDMI_SUCCESS
             ? AMAZON_BRAKET_QDMI_Device_Job_TestAccess::awaitSubmission(job)
             : result;
}

static_assert(AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION ==
              QDMI_DEVICE_SESSION_PARAMETER_CUSTOM2);
static_assert(AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN ==
              QDMI_DEVICE_SESSION_PARAMETER_CUSTOM3);
static_assert(AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI ==
              QDMI_DEVICE_JOB_PARAMETER_CUSTOM1);
static_assert(AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI ==
              QDMI_DEVICE_JOB_PROPERTY_CUSTOM1);

// NOLINTBEGIN(misc-include-cleaner)
class ScopedEnvironment {
public:
  ScopedEnvironment(const char* name, const char* value)
      : name_(name),
        previous_(amazon::braket::qdmi::detail::getEnvironment(name)) {
#ifdef _WIN32
    _putenv_s(name, value != nullptr ? value : "");
#else
    if (value != nullptr) {
      setenv(name, value, 1);
    } else {
      unsetenv(name);
    }
#endif
  }

  ~ScopedEnvironment() {
#ifdef _WIN32
    // The Microsoft CRT defines an empty value as removal, so its observable
    // environment has no distinct "present but empty" state.
    _putenv_s(name_.c_str(), previous_.has_value() ? previous_->c_str() : "");
#else
    if (previous_.has_value()) {
      setenv(name_.c_str(), previous_->c_str(), 1);
    } else {
      unsetenv(name_.c_str());
    }
#endif
  }

private:
  std::string name_;
  std::optional<std::string> previous_;
};
// NOLINTEND(misc-include-cleaner)

#ifdef _WIN32
TEST(ScopedEnvironmentTest, TreatsEmptyValueAsAbsent) {
  constexpr auto* variable = "AMAZON_BRAKET_QDMI_TEST_EMPTY_ENVIRONMENT";
  const ScopedEnvironment emptyEnvironment(variable, "");
  EXPECT_EQ(amazon::braket::qdmi::detail::getEnvironment(variable),
            std::nullopt);
  {
    const ScopedEnvironment temporaryEnvironment(variable, "temporary");
    EXPECT_EQ(amazon::braket::qdmi::detail::getEnvironment(variable),
              "temporary");
  }
  EXPECT_EQ(amazon::braket::qdmi::detail::getEnvironment(variable),
            std::nullopt);
}
#else
TEST(ScopedEnvironmentTest, RestoresExistingEmptyValue) {
  constexpr auto* variable = "AMAZON_BRAKET_QDMI_TEST_EMPTY_ENVIRONMENT";
  const ScopedEnvironment emptyEnvironment(variable, "");
  {
    const ScopedEnvironment temporaryEnvironment(variable, "temporary");
    EXPECT_EQ(amazon::braket::qdmi::detail::getEnvironment(variable),
              "temporary");
  }
  EXPECT_EQ(amazon::braket::qdmi::detail::getEnvironment(variable), "");
}
#endif

class AwsClientConfigurationTest : public testing::Test {
protected:
  void SetUp() override { Aws::InitAPI(options_); }
  void TearDown() override { Aws::ShutdownAPI(options_); }

private:
  Aws::SDKOptions options_;
};

TEST_F(AwsClientConfigurationTest, HonorsExplicitCaBundle) {
  const ScopedEnvironment sslCertificateFile("SSL_CERT_FILE", "/ssl-ca.pem");
  const ScopedEnvironment awsCaBundle("AWS_CA_BUNDLE", "/aws-ca.pem");
  Aws::Client::ClientConfiguration configuration;

  amazon::braket::qdmi::detail::configureCaBundle(configuration);

  EXPECT_EQ(configuration.caFile, "/aws-ca.pem");
}

TEST_F(AwsClientConfigurationTest, HonorsOpenSslCaBundle) {
  const ScopedEnvironment awsCaBundle("AWS_CA_BUNDLE", "");
  const ScopedEnvironment sslCertificateFile("SSL_CERT_FILE", "/ssl-ca.pem");
  Aws::Client::ClientConfiguration configuration;

  amazon::braket::qdmi::detail::configureCaBundle(configuration);

  EXPECT_EQ(configuration.caFile, "/ssl-ca.pem");
}

class AwsRetryConfigurationTest : public AwsClientConfigurationTest {
protected:
  ScopedEnvironment profile_{"AWS_PROFILE", "amazon-braket-qdmi-retry-test"};
  ScopedEnvironment retryMode_{"AWS_RETRY_MODE", ""};
  ScopedEnvironment maxAttempts_{"AWS_MAX_ATTEMPTS", ""};
};

TEST_F(AwsRetryConfigurationTest, UsesTenAttemptsAndSdkErrorClassification) {
  Aws::Client::ClientConfiguration configuration;
  amazon::braket::qdmi::detail::configureRetries(configuration);
  const auto& strategy = configuration.retryStrategy;
  ASSERT_NE(strategy, nullptr);
  EXPECT_STREQ(strategy->GetStrategyName(), "standard");
  EXPECT_EQ(strategy->GetMaxAttempts(), 10);

  for (const auto* name : {
           "ThrottlingException",
           "RequestLimitExceeded",
           "TooManyRequestsException",
       }) {
    const auto error = Aws::Client::CoreErrorsMapper::GetErrorForName(name);
    EXPECT_TRUE(error.ShouldThrottle());
    EXPECT_TRUE(strategy->ShouldRetry(error, 8));
    EXPECT_FALSE(strategy->ShouldRetry(error, 9));
  }
  EXPECT_FALSE(strategy->ShouldRetry(
      Aws::Client::CoreErrorsMapper::GetErrorForName("ValidationException"),
      0));
  EXPECT_FALSE(
      strategy->ShouldRetry(Aws::Braket::BraketErrorMapper::GetErrorForName(
                                "ServiceQuotaExceededException"),
                            0));
}

TEST_F(AwsRetryConfigurationTest, HonorsEnvironmentModeAndAttemptLimit) {
  const ScopedEnvironment retryMode("AWS_RETRY_MODE", "adaptive");
  for (const auto* limit : {"1", "17"}) {
    const ScopedEnvironment maxAttempts("AWS_MAX_ATTEMPTS", limit);
    Aws::Client::ClientConfiguration configuration;
    amazon::braket::qdmi::detail::configureRetries(configuration);
    EXPECT_STREQ(configuration.retryStrategy->GetStrategyName(), "adaptive");
    EXPECT_EQ(configuration.retryStrategy->GetMaxAttempts(), std::stoi(limit));
  }
}

TEST_F(AwsRetryConfigurationTest, RetriesQuotaErrorsOnlyForTaskCreation) {
  Aws::Braket::BraketClientConfiguration configuration;
  configuration.region = "us-east-1";
  amazon::braket::qdmi::detail::configureRetries(configuration);
  struct TestClient : amazon::braket::qdmi::detail::BraketClient {
    using BraketClient::BraketClient;
    using BraketClient::BuildAWSError;
  };
  const TestClient client{Aws::Auth::AWSCredentials{"access", "secret"},
                          nullptr, configuration};
  for (const auto* name : {
           "ServiceQuotaExceededException",
           "ValidationException",
           "AccessDeniedException",
       }) {
    for (const auto method :
         {Aws::Http::HttpMethod::HTTP_POST, Aws::Http::HttpMethod::HTTP_GET}) {
      for (const auto* path : {"/quantum-task", "/job"}) {
        const auto request = Aws::Http::CreateHttpRequest(
            Aws::String{"https://braket.test"} + path, method,
            Aws::Utils::Stream::DefaultResponseStreamFactoryMethod);
        const auto response =
            std::make_shared<Aws::Http::Standard::StandardHttpResponse>(
                request);
        response->SetResponseCode(Aws::Http::HttpResponseCode::BAD_REQUEST);
        response->AddHeader("x-amzn-errortype", name);
        response->GetResponseBody() << R"({"message":"test diagnostic"})";
        const auto error = client.BuildAWSError(response);
        const bool retryable =
            std::strcmp(name, "ServiceQuotaExceededException") == 0 &&
            method == Aws::Http::HttpMethod::HTTP_POST &&
            std::strcmp(path, "/quantum-task") == 0;
        EXPECT_EQ(error.GetExceptionName(), name);
        EXPECT_EQ(error.GetMessage(), "test diagnostic");
        EXPECT_EQ(error.ShouldThrottle(), retryable);
        EXPECT_EQ(configuration.retryStrategy->ShouldRetry(error, 0),
                  retryable);
        EXPECT_FALSE(configuration.retryStrategy->ShouldRetry(error, 9));
      }
    }
  }
}

TEST_F(AwsRetryConfigurationTest, HonorsProfileAndEnvironmentPrecedence) {
  const auto path = testing::TempDir() + "amazon-braket-qdmi-retry.config";
  {
    std::ofstream profile(path);
    profile << "[profile amazon-braket-qdmi-retry-test]\n"
               "retry_mode = adaptive\nmax_attempts = 7\n";
    ASSERT_TRUE(profile.good());
  }
  const ScopedEnvironment configFile("AWS_CONFIG_FILE", path.c_str());
  Aws::Config::ReloadCachedConfigFile();
  std::remove(path.c_str());

  Aws::Client::ClientConfiguration configuration;
  amazon::braket::qdmi::detail::configureRetries(configuration);
  EXPECT_STREQ(configuration.retryStrategy->GetStrategyName(), "adaptive");
  EXPECT_EQ(configuration.retryStrategy->GetMaxAttempts(), 7);

  const ScopedEnvironment retryMode("AWS_RETRY_MODE", "standard");
  const ScopedEnvironment maxAttempts("AWS_MAX_ATTEMPTS", "1");
  amazon::braket::qdmi::detail::configureRetries(configuration);
  EXPECT_STREQ(configuration.retryStrategy->GetStrategyName(), "standard");
  EXPECT_EQ(configuration.retryStrategy->GetMaxAttempts(), 1);
  EXPECT_FALSE(configuration.retryStrategy->ShouldRetry(
      Aws::Client::CoreErrorsMapper::GetErrorForName("ThrottlingException"),
      0));
}

TEST(AwsLoggingInitializationTest, ConfiguresLoggingForEachSdkLifetime) {
  using Aws::Utils::Logging::GetLogSystem;
  using Aws::Utils::Logging::LogLevel;
  for (const auto& [value, expected] : std::array{
           std::pair{static_cast<const char*>(nullptr), LogLevel::Off},
           std::pair{"", LogLevel::Off},
           std::pair{"OFF", LogLevel::Off},
           std::pair{"fatal", LogLevel::Fatal},
           std::pair{"error", LogLevel::Error},
           std::pair{"WaRn", LogLevel::Warn},
           std::pair{"info", LogLevel::Info},
           std::pair{"debug", LogLevel::Debug},
           std::pair{"trace", LogLevel::Trace},
       }) {
    const ScopedEnvironment logLevel(AMAZON_BRAKET_QDMI_DEVICE_ENV_LOG_LEVEL,
                                     value);
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_initialize(), QDMI_SUCCESS);
    auto* const logger = GetLogSystem();
    EXPECT_EQ(logger != nullptr, expected != LogLevel::Off);
    if (logger != nullptr) {
      EXPECT_EQ(logger->GetLogLevel(), expected);
    }
    {
      const ScopedEnvironment changed(AMAZON_BRAKET_QDMI_DEVICE_ENV_LOG_LEVEL,
                                      "invalid");
      EXPECT_EQ(AMAZON_BRAKET_QDMI_device_initialize(), QDMI_SUCCESS);
      EXPECT_EQ(GetLogSystem(), logger);
    }
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_finalize(), QDMI_SUCCESS);
    EXPECT_EQ(GetLogSystem(), nullptr);
  }
}

TEST(AwsLoggingInitializationTest, RejectsInvalidLevelBeforeSdkInitialization) {
  {
    const ScopedEnvironment invalid(AMAZON_BRAKET_QDMI_DEVICE_ENV_LOG_LEVEL,
                                    "verbose");
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_initialize(),
              QDMI_ERROR_INVALIDARGUMENT);
    EXPECT_EQ(Aws::Utils::Logging::GetLogSystem(), nullptr);
  }
  const ScopedEnvironment unset(AMAZON_BRAKET_QDMI_DEVICE_ENV_LOG_LEVEL,
                                nullptr);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_initialize(), QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_finalize(), QDMI_SUCCESS);
}

TEST(AwsLoggingInitializationTest, PreservesApplicationLogging) {
  Aws::SDKOptions options;
  options.loggingOptions.logLevel = Aws::Utils::Logging::LogLevel::Error;
  Aws::InitAPI(options);
  auto* const logger = Aws::Utils::Logging::GetLogSystem();
  const ScopedEnvironment logLevel(AMAZON_BRAKET_QDMI_DEVICE_ENV_LOG_LEVEL,
                                   "warn");
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_initialize(), QDMI_SUCCESS);
  EXPECT_EQ(Aws::Utils::Logging::GetLogSystem(), logger);
  EXPECT_EQ(logger->GetLogLevel(), Aws::Utils::Logging::LogLevel::Error);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_finalize(), QDMI_SUCCESS);
  EXPECT_EQ(Aws::Utils::Logging::GetLogSystem(), logger);
  Aws::ShutdownAPI(options);
}

#ifdef __linux__
TEST_F(AwsClientConfigurationTest, FindsLinuxCaBundle) {
  const ScopedEnvironment awsCaBundle("AWS_CA_BUNDLE", "");
  const ScopedEnvironment sslCertificateFile("SSL_CERT_FILE", "");
  Aws::Client::ClientConfiguration configuration;

  amazon::braket::qdmi::detail::configureCaBundle(configuration);

  EXPECT_FALSE(configuration.caFile.empty());
}
#endif
TEST(QueueValueParsingTest, ParsesExactAndLowerBoundValues) {
  EXPECT_EQ(amazon::braket::qdmi::detail::parseQueueValue("0"), 0U);
  EXPECT_EQ(amazon::braket::qdmi::detail::parseQueueValue("12"), 12U);
  EXPECT_EQ(amazon::braket::qdmi::detail::parseQueueValue(">50"), 50U);
}

TEST(QueueValueParsingTest, RejectsUntrustworthyValues) {
  EXPECT_EQ(amazon::braket::qdmi::detail::parseQueueValue(""), std::nullopt);
  EXPECT_EQ(amazon::braket::qdmi::detail::parseQueueValue(">"), std::nullopt);
  EXPECT_EQ(amazon::braket::qdmi::detail::parseQueueValue("-1"), std::nullopt);
  EXPECT_EQ(amazon::braket::qdmi::detail::parseQueueValue("12 jobs"),
            std::nullopt);
}

// =============================================================================
// Fixture: allocate-only (never initialised)
// =============================================================================

/// Allocate a session for tests that configure it explicitly.
class AmazonBraketQDMIOfflineTest : public ::testing::Test {
protected:
  AMAZON_BRAKET_QDMI_Device_Session session = nullptr;

  void SetUp() override {
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_initialize(), QDMI_SUCCESS);
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_alloc(&session), QDMI_SUCCESS);
  }

  void TearDown() override {
    if (session != nullptr) {
      AMAZON_BRAKET_QDMI_device_session_free(session);
      session = nullptr;
    }
    AMAZON_BRAKET_QDMI_device_finalize();
  }
};

TEST_F(AmazonBraketQDMIOfflineTest, DeviceConformance) {
  const ScopedEnvironment disableMetadata("AWS_EC2_METADATA_DISABLED", "true");
  // The AWS signer resolves credentials during session setup.
  const ScopedEnvironment accessKey("AWS_ACCESS_KEY_ID", "test-access-key");
  const ScopedEnvironment secretKey("AWS_SECRET_ACCESS_KEY", "test-secret-key");
  constexpr std::string_view deviceArn =
      "arn:aws:braket:us-east-1::device/qpu/iqm/Garnet";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                session, QDMI_DEVICE_SESSION_PARAMETER_BACKEND,
                deviceArn.size() + 1, deviceArn.data()),
            QDMI_SUCCESS);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_init(session), QDMI_SUCCESS);

  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceName("Garnet");
  result.SetProviderName("IQM");
  result.SetDeviceType(Aws::Braket::Model::DeviceType::QPU);
  result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::PAUSED);
  result.SetDeviceCapabilities(
      std::string{amazon::braket::qdmi::test::IQM_GARNET}.c_str());
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubGetDeviceClient>(std::move(result)));

  qdmi::conformance::check_device(
      session, QDMI_PROGRAM_FORMAT_QASM2, IDLE_QUBIT, {},
      "arn:aws:braket:us-east-1:123456789012:reservation/fixture");
}

TEST_F(AmazonBraketQDMIOfflineTest, SessionInitUsesEnvironmentFallbacks) {
  const ScopedEnvironment baseUrl(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_DEVICE_ARN,
      "arn:aws:braket:::device/quantum-simulator/amazon/sv1");
  const ScopedEnvironment region(AMAZON_BRAKET_QDMI_DEVICE_ENV_REGION,
                                 "us-east-1");

  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_init(session), QDMI_SUCCESS);
}

// =============================================================================
// Fixture: initialised with fake credentials (no network calls in tests)
// =============================================================================

/**
 * Session initialised with placeholder credentials.
 * init() creates the BraketClient object but makes no outbound API call.
 * Any test that calls queryDeviceProperty() would then hit AWS, so these
 * tests must only exercise local state machine and argument-validation paths.
 */
class AmazonBraketQDMILocalJobTest : public ::testing::Test {
protected:
  AMAZON_BRAKET_QDMI_Device_Session session = nullptr;

  void SetUp() override {
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_initialize(), QDMI_SUCCESS);
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_alloc(&session), QDMI_SUCCESS);

    const char* deviceArn =
        "arn:aws:braket:::device/quantum-simulator/amazon/sv1";
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                  session, QDMI_DEVICE_SESSION_PARAMETER_BACKEND,
                  strlen(deviceArn) + 1, deviceArn),
              QDMI_SUCCESS);

    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_init(session), QDMI_SUCCESS);

    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
        session, std::make_unique<StubBraketClient>(
                     Aws::Braket::Model::GetQuantumTaskResult{}));
  }

  void TearDown() override {
    if (session != nullptr) {
      AMAZON_BRAKET_QDMI_device_session_free(session);
      session = nullptr;
    }
    AMAZON_BRAKET_QDMI_device_finalize();
  }
};

// =============================================================================
// AmazonBraketQDMIOfflineTest — session init() error paths
// =============================================================================

// init() without setting a device ARN must fail.
TEST_F(AmazonBraketQDMIOfflineTest, SessionInitNoDeviceArn) {
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_init(session),
            QDMI_ERROR_INVALIDARGUMENT);
}

// init() without explicit credentials constructs the AWS SDK default credential
// provider chain. Client construction is offline and must not require the chain
// to resolve credentials eagerly.
TEST_F(AmazonBraketQDMIOfflineTest,
       SessionInitUsesDefaultCredentialProviderChain) {
  const char* deviceArn =
      "arn:aws:braket:us-east-1::device/qpu/test/FakeDevice";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                session, QDMI_DEVICE_SESSION_PARAMETER_BACKEND,
                strlen(deviceArn) + 1, deviceArn),
            QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_init(session), QDMI_SUCCESS);
}

TEST_F(AmazonBraketQDMIOfflineTest, RequestTimeoutUsesPositiveMilliseconds) {
  const auto set = [this](const uint64_t value,
                          const size_t size = sizeof(uint64_t)) {
    return AMAZON_BRAKET_QDMI_device_session_set_parameter(
        session, QDMI_DEVICE_SESSION_PARAMETER_REQUESTTIMEOUT, size, &value);
  };
  EXPECT_EQ(set(0), QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(set(2'147'483'648ULL), QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(set(250, 1), QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(set(250), QDMI_SUCCESS);
}

TEST_F(AmazonBraketQDMIOfflineTest, RejectsUnsupportedSessionParameters) {
  for (const auto parameter : {
           QDMI_DEVICE_SESSION_PARAMETER_AUTHFILE,
           QDMI_DEVICE_SESSION_PARAMETER_AUTHURL,
           QDMI_DEVICE_SESSION_PARAMETER_USERNAME,
           QDMI_DEVICE_SESSION_PARAMETER_PASSWORD,
           QDMI_DEVICE_SESSION_PARAMETER_TOKEN,
           QDMI_DEVICE_SESSION_PARAMETER_CHILDDEVICE,
       }) {
    constexpr std::string_view value = "not-used";
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                  session, parameter, value.size() + 1, value.data()),
              QDMI_ERROR_NOTSUPPORTED);
  }
}

TEST_F(AmazonBraketQDMIOfflineTest, UnknownCustomSessionParameterIsRejected) {
  constexpr std::string_view value = "not-used";
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                session, QDMI_DEVICE_SESSION_PARAMETER_CUSTOM4,
                value.size() + 1, value.data()),
            QDMI_ERROR_INVALIDARGUMENT);
}

// =============================================================================
// AmazonBraketQDMIOfflineTest — setParameter() null-termination guards
// =============================================================================

TEST_F(AmazonBraketQDMIOfflineTest, SessionParameterChecksPointerAndSize) {
  constexpr std::array<QDMI_Device_Session_Parameter, 2> parameters{
      AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION,
      AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN,
  };
  constexpr char value = 'x';
  for (const auto parameter : parameters) {
    SCOPED_TRACE(static_cast<int>(parameter));
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                  session, parameter, 0, &value),
              QDMI_ERROR_INVALIDARGUMENT);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                  session, parameter, 1, nullptr),
              QDMI_SUCCESS);
  }
}

TEST_F(AmazonBraketQDMIOfflineTest,
       SessionSetParameterRejectsMalformedStrings) {
  constexpr std::array<QDMI_Device_Session_Parameter, 3> parameters{
      QDMI_DEVICE_SESSION_PARAMETER_BACKEND,
      AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION,
      AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN,
  };
  constexpr std::array missingTerminator{'x', 'y'};
  constexpr std::array embeddedNull{'x', '\0', 'y', '\0'};
  for (const auto parameter : parameters) {
    SCOPED_TRACE(static_cast<int>(parameter));
    for (const auto value : {
             std::span<const char>{missingTerminator},
             std::span<const char>{embeddedNull},
         }) {
      EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                    session, parameter, value.size(), value.data()),
                QDMI_ERROR_INVALIDARGUMENT);
    }
  }
}

// Region is optional and must be accepted without error when valid.
TEST_F(AmazonBraketQDMIOfflineTest, SessionSetParameterRegionValid) {
  const char* region = "eu-north-1";
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                session, AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION,
                strlen(region) + 1, region),
            QDMI_SUCCESS);
}

TEST_F(AmazonBraketQDMIOfflineTest, SessionSetParameterReservationArnValid) {
  const char* reservationArn =
      "arn:aws:braket:us-east-1:123456789012:reservation/"
      "a1b2c3d4-5678-90ab-cdef-1234567890ab";
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                session,
                AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN,
                strlen(reservationArn) + 1, reservationArn),
            QDMI_SUCCESS);
}

// =============================================================================
// AmazonBraketQDMILocalJobTest — session-level state and parameter validation
// =============================================================================

TEST_F(AmazonBraketQDMIOfflineTest,
       SiteAndOperationQueriesRequireInitializedSession) {
  AMAZON_BRAKET_QDMI_Site_impl_d site;
  AMAZON_BRAKET_QDMI_Operation_impl_d operation;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_site_property(
                session, &site, QDMI_SITE_PROPERTY_INDEX, 0, nullptr, nullptr),
            QDMI_ERROR_BADSTATE);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, &operation, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_NAME, 0, nullptr, nullptr),
            QDMI_ERROR_BADSTATE);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       SiteAndOperationQueriesRejectForeignHandles) {
  const auto architecture =
      std::make_shared<amazon::braket::qdmi::DeviceArchitecture>();
  auto ownedSite = std::make_unique<AMAZON_BRAKET_QDMI_Site_impl_d>();
  ownedSite->name_ = "0";
  architecture->sitesPtr.push_back(ownedSite.get());
  architecture->sites.push_back(std::move(ownedSite));
  auto ownedOperation = std::make_unique<AMAZON_BRAKET_QDMI_Operation_impl_d>();
  ownedOperation->name_ = "x";
  architecture->allOperationsPtr.push_back(ownedOperation.get());
  architecture->operationsPtr.push_back(ownedOperation.get());
  architecture->operations.push_back(std::move(ownedOperation));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setArchitecture(session,
                                                                architecture);

  AMAZON_BRAKET_QDMI_Site_impl_d foreignSite;
  AMAZON_BRAKET_QDMI_Operation_impl_d foreignOperation;
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_session_query_site_property(
          session, &foreignSite, QDMI_SITE_PROPERTY_INDEX, 0, nullptr, nullptr),
      QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, &foreignOperation, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_NAME, 0, nullptr, nullptr),
            QDMI_ERROR_INVALIDARGUMENT);

  AMAZON_BRAKET_QDMI_Site foreignSiteHandle = &foreignSite;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, architecture->operationsPtr.front(), 1,
                &foreignSiteHandle, 0, nullptr, QDMI_OPERATION_PROPERTY_NAME, 0,
                nullptr, nullptr),
            QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_site_property(
                session, architecture->sitesPtr.front(),
                QDMI_SITE_PROPERTY_INDEX, 0, nullptr, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, architecture->operationsPtr.front(), 1,
                architecture->sitesPtr.data(), 0, nullptr,
                QDMI_OPERATION_PROPERTY_NAME, 0, nullptr, nullptr),
            QDMI_SUCCESS);
}

TEST_F(AmazonBraketQDMILocalJobTest, SessionConfigurationIsImmutableAfterInit) {
  constexpr std::string_view deviceArn =
      "arn:aws:braket:::device/quantum-simulator/amazon/sv1";
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                session, QDMI_DEVICE_SESSION_PARAMETER_BACKEND,
                deviceArn.size() + 1, deviceArn.data()),
            QDMI_ERROR_BADSTATE);
  constexpr std::string_view reservationArn =
      "arn:aws:braket:us-east-1:123456789012:reservation/"
      "a1b2c3d4-5678-90ab-cdef-1234567890ab";
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                session,
                AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN,
                reservationArn.size() + 1, reservationArn.data()),
            QDMI_ERROR_BADSTATE);
}

TEST_F(AmazonBraketQDMILocalJobTest, ReportsSupportedSessionParameters) {
  AMAZON_BRAKET_QDMI_Device_Session uninitializedSession = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_alloc(&uninitializedSession),
            QDMI_SUCCESS);
  for (const auto parameter : {
           QDMI_DEVICE_SESSION_PARAMETER_BACKEND,
           QDMI_DEVICE_SESSION_PARAMETER_REQUESTTIMEOUT,
           AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION,
           AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN,
       }) {
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                  uninitializedSession, parameter, 0, nullptr),
              QDMI_SUCCESS);
  }
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_set_parameter(
                uninitializedSession, QDMI_DEVICE_SESSION_PARAMETER_BASEURL, 0,
                nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  AMAZON_BRAKET_QDMI_device_session_free(uninitializedSession);
}

// =============================================================================
// AmazonBraketQDMILocalJobTest — retrieving QuantumTasks
// =============================================================================

TEST_F(AmazonBraketQDMILocalJobTest, ProviderTimingUsesReportedTimestamps) {
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithCreatedAt(Aws::Utils::DateTime("2026-01-01T00:00:00.123Z",
                                          Aws::Utils::DateFormat::ISO_8601))
      .WithRequestId("test-request");
  const auto record = braket_study_trace::providerTiming("test-arn", task);
  const auto view = record.View();
  EXPECT_EQ(view.GetString("remote_id"), "test-arn");
  EXPECT_EQ(view.GetString("request_id"), "test-request");
  EXPECT_EQ(view.GetString("status"), "COMPLETED");
  EXPECT_EQ(view.GetInt64("created_at_unix_ms"), 1767225600123LL);
  EXPECT_FALSE(view.ValueExists("ended_at_unix_ms"));
  task.SetEndedAt(Aws::Utils::DateTime("2026-01-01T00:00:01Z",
                                       Aws::Utils::DateFormat::ISO_8601));
  EXPECT_EQ(braket_study_trace::providerTiming("test-arn", task)
                .View()
                .GetInt64("ended_at_unix_ms"),
            1767225601000LL);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobRetrieveExistingQuantumTask) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithShots(42)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("tasks/task-id");
  constexpr std::string_view reservationArn =
      "arn:aws:braket:us-east-1:123456789012:reservation/reservation-id";
  task.AddAssociations(
      Aws::Braket::Model::Association{}
          .WithType(
              Aws::Braket::Model::AssociationType::RESERVATION_TIME_WINDOW_ARN)
          .WithArn(reservationArn.data()));
  auto client = std::make_unique<StubBraketClient>(std::move(task));
  const auto* clientPtr = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(clientPtr->calls(), 1U);
  EXPECT_EQ(clientPtr->requestedArn(), taskArn);

  size_t idSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_ID, 0, nullptr, &idSize),
            QDMI_SUCCESS);
  std::string id(idSize - 1, '\0');
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_ID, idSize, id.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(id, taskArn);

  std::array<char, reservationArn.size() + 1> reservation{};
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_RESERVATIONID, reservation.size(),
                reservation.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(std::string_view(reservation.data(), reservationArn.size()),
            reservationArn);
  EXPECT_EQ(reservation.back(), '\0');

  size_t shots = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_SHOTSNUM, sizeof(shots), &shots,
                nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(shots, 42U);
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_program(job, 0, 0, nullptr, nullptr),
      QDMI_ERROR_NOTSUPPORTED);

  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM, sizeof(shots), &shots),
            QDMI_ERROR_BADSTATE);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(job), QDMI_ERROR_BADSTATE);
  QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_DONE);
  EXPECT_EQ(clientPtr->calls(), 1U);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_Device_Job_TestAccess::outputLocation(job),
            (std::pair<std::string, std::string>{"results", "tasks/task-id"}));

  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       JobRetrieveMapsRemotePreExecutionStatesToSubmitted) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  constexpr std::array remoteStatuses{
      Aws::Braket::Model::QuantumTaskStatus::CREATED,
      Aws::Braket::Model::QuantumTaskStatus::CANCELLING,
  };

  for (const auto remoteStatus : remoteStatuses) {
    Aws::Braket::Model::GetQuantumTaskResult task;
    task.WithQuantumTaskArn(taskArn)
        .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
        .WithStatus(remoteStatus)
        .WithShots(42);
    auto client = std::make_unique<StubBraketClient>(std::move(task));
    const auto* clientPtr = client.get();
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                            std::move(client));

    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                  session, taskArn, &job),
              QDMI_SUCCESS);
    QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
    EXPECT_EQ(status, QDMI_JOB_STATUS_SUBMITTED);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_cancel(job), QDMI_SUCCESS);
    EXPECT_EQ(clientPtr->cancelCalls(), 1U);
    EXPECT_EQ(clientPtr->canceledArn(), taskArn);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest, JobRetrieveMapsRemoteTaskStatuses) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  constexpr std::array statusMappings{
      std::pair{Aws::Braket::Model::QuantumTaskStatus::QUEUED,
                QDMI_JOB_STATUS_QUEUED},
      std::pair{Aws::Braket::Model::QuantumTaskStatus::RUNNING,
                QDMI_JOB_STATUS_RUNNING},
      std::pair{Aws::Braket::Model::QuantumTaskStatus::FAILED,
                QDMI_JOB_STATUS_FAILED},
      std::pair{Aws::Braket::Model::QuantumTaskStatus::CANCELLED,
                QDMI_JOB_STATUS_CANCELED},
  };

  for (const auto& [remoteStatus, expectedStatus] : statusMappings) {
    Aws::Braket::Model::GetQuantumTaskResult task;
    task.WithQuantumTaskArn(taskArn)
        .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
        .WithStatus(remoteStatus)
        .WithShots(42);
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
        session, std::make_unique<StubBraketClient>(std::move(task)));

    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                  session, taskArn, &job),
              QDMI_SUCCESS);
    QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
    EXPECT_EQ(status, expectedStatus);
    if (expectedStatus == QDMI_JOB_STATUS_FAILED) {
      EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(job, 1), QDMI_SUCCESS);
    }
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest, JobRetrieveMapsAwsErrors) {
  const std::array errorMappings{
      std::pair{Aws::Braket::BraketErrors::REQUEST_TIMEOUT, QDMI_ERROR_TIMEOUT},
      std::pair{Aws::Braket::BraketErrors::RESOURCE_NOT_FOUND,
                QDMI_ERROR_NOTFOUND},
      std::pair{Aws::Braket::BraketErrors::VALIDATION,
                QDMI_ERROR_INVALIDARGUMENT},
      std::pair{Aws::Braket::BraketErrors::ACCESS_DENIED,
                QDMI_ERROR_PERMISSIONDENIED},
      std::pair{Aws::Braket::BraketErrors::UNRECOGNIZED_CLIENT,
                QDMI_ERROR_PERMISSIONDENIED},
      std::pair{Aws::Braket::BraketErrors::INTERNAL_FAILURE, QDMI_ERROR_FATAL},
  };

  for (const auto& [error, expected] : errorMappings) {
    auto client = std::make_unique<StubBraketClient>(
        Aws::Braket::Model::GetQuantumTaskResult{}, error);
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                            std::move(client));
    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                  session, "task-arn", &job),
              expected);
    EXPECT_EQ(job, nullptr);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest, JobRetrieveRejectsInvalidRemoteMetadata) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  constexpr std::array invalidTasks{
      std::pair{Aws::Braket::Model::QuantumTaskStatus::RUNNING, -1LL},
      std::pair{Aws::Braket::Model::QuantumTaskStatus::NOT_SET, 42LL},
  };

  for (const auto& [remoteStatus, shots] : invalidTasks) {
    Aws::Braket::Model::GetQuantumTaskResult task;
    task.WithQuantumTaskArn(taskArn)
        .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
        .WithStatus(remoteStatus)
        .WithShots(shots);
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
        session, std::make_unique<StubBraketClient>(std::move(task)));

    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                  session, taskArn, &job),
              QDMI_ERROR_FATAL);
    EXPECT_EQ(job, nullptr);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest, JobRetrieveMapsSubsequentAwsErrors) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  const std::array errorMappings{
      std::pair{Aws::Braket::BraketErrors::ACCESS_DENIED,
                QDMI_ERROR_PERMISSIONDENIED},
      std::pair{Aws::Braket::BraketErrors::INTERNAL_FAILURE, QDMI_ERROR_FATAL},
  };

  for (const auto& [error, expected] : errorMappings) {
    Aws::Braket::Model::GetQuantumTaskResult task;
    task.WithQuantumTaskArn(taskArn)
        .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
        .WithStatus(Aws::Braket::Model::QuantumTaskStatus::CREATED)
        .WithShots(42);
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
        session,
        std::make_unique<StubBraketClient>(task, error, std::nullopt, true));

    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                  session, taskArn, &job),
              QDMI_SUCCESS);
    QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), expected);
    AMAZON_BRAKET_QDMI_device_job_free(job);

    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
        session, std::make_unique<StubBraketClient>(std::move(task),
                                                    std::nullopt, error));
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                  session, taskArn, &job),
              QDMI_SUCCESS);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_cancel(job), expected);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest,
       JobRetrieveRejectsQuantumTaskForDifferentDevice) {
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn("task-arn")
      .WithDeviceArn("different-device")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::RUNNING)
      .WithShots(100);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "task-arn", &job),
            QDMI_ERROR_NOTFOUND);
  EXPECT_EQ(job, nullptr);
}

// =============================================================================
// AmazonBraketQDMILocalJobTest — job setParameter() validation
// =============================================================================

TEST_F(AmazonBraketQDMILocalJobTest, JobSetParameterRejectsInvalidS3Uris) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  constexpr std::array invalidUris{
      "bucket/prefix",
      "s3://bucket",
      "s3:///prefix",
      "s3://bucket/",
  };
  for (const auto* uri : invalidUris) {
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                  freshJob, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                  strlen(uri) + 1, uri),
              QDMI_ERROR_INVALIDARGUMENT);
  }
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       JobParameterCapabilityProbesDoNotMutateState) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  for (const auto parameter : {
           QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM,
           AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
           QDMI_DEVICE_JOB_PARAMETER_RESERVATIONID,
       }) {
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(freshJob, parameter,
                                                          0, nullptr),
              QDMI_SUCCESS);
  }
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

/// Reject invalid enum values and distinguish valid unsupported formats.
TEST_F(AmazonBraketQDMILocalJobTest, JobSetProgramsUnsupportedFormat) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  const auto unsupported = static_cast<QDMI_Program_Format>(0xFF);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(freshJob, unsupported, 1,
                                                       nullptr, nullptr),
            QDMI_ERROR_INVALIDARGUMENT);

  const auto unsupportedFormat = QDMI_PROGRAM_FORMAT_QIRBASESTRING;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                freshJob, unsupportedFormat, 1, nullptr, nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest, AdvertisesOpenQasmFormats) {
  std::array<QDMI_Program_Format, 2> supported{};
  size_t supportedSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_SUPPORTEDPROGRAMFORMATS,
                sizeof(supported), supported.data(), &supportedSize),
            QDMI_SUCCESS);
  EXPECT_EQ(supportedSize, sizeof(supported));
  EXPECT_EQ(supported,
            (std::array{QDMI_PROGRAM_FORMAT_QASM3, QDMI_PROGRAM_FORMAT_QASM2}));
}

TEST_F(AmazonBraketQDMILocalJobTest, JobParameterChecksPointerAndSize) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  constexpr std::array<QDMI_Device_Job_Parameter, 2> parameters{
      AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
      QDMI_DEVICE_JOB_PARAMETER_RESERVATIONID,
  };
  constexpr char value = 'x';
  for (const auto parameter : parameters) {
    SCOPED_TRACE(static_cast<int>(parameter));
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(freshJob, parameter,
                                                          0, &value),
              QDMI_ERROR_INVALIDARGUMENT);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(freshJob, parameter,
                                                          1, nullptr),
              QDMI_SUCCESS);
  }
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobSetParameterRejectsEmbeddedNullBytes) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  constexpr std::array value{'x', '\0', 'y', '\0'};
  for (const auto parameter : {
           AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
           QDMI_DEVICE_JOB_PARAMETER_RESERVATIONID,
       }) {
    SCOPED_TRACE(static_cast<int>(parameter));
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                  freshJob, parameter, value.size(), value.data()),
              QDMI_ERROR_INVALIDARGUMENT);
  }
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

// Custom string parameters must have a null-terminator at buf[size-1].

TEST_F(AmazonBraketQDMILocalJobTest, JobSetParameterS3UriNotNullTerminated) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  const std::array<char, 11> notTerminated = {
      's', '3', ':', '/', '/', 'b', '/', 'p', 'r', 'e', 'f',
  };
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                freshJob, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                notTerminated.size(), notTerminated.data()),
            QDMI_ERROR_INVALIDARGUMENT);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       JobSetParameterReservationArnNotNullTerminated) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  const std::array<char, 7> notTerminated = {'a', 'r', 'n', ':', 'a', 'w', 's'};
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                freshJob, QDMI_DEVICE_JOB_PARAMETER_RESERVATIONID,
                notTerminated.size(), notTerminated.data()),
            QDMI_ERROR_INVALIDARGUMENT);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

// =============================================================================
// AmazonBraketQDMILocalJobTest — job queryProperty()
// =============================================================================

// The durable job ID is the AWS QuantumTask ARN and therefore only becomes
// available after successful submission.
TEST_F(AmazonBraketQDMILocalJobTest, JobIdUnavailableBeforeSubmission) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  size_t idSize = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                freshJob, QDMI_DEVICE_JOB_PROPERTY_ID, 0, nullptr, &idSize),
            QDMI_ERROR_NOTSUPPORTED);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

// Two-step (size then value) query of the indexed program.
// SHOTSNUM defaults to 100.
TEST_F(AmazonBraketQDMILocalJobTest, JobQueryPropertyShotsNum) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  size_t shots = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                freshJob, QDMI_DEVICE_JOB_PROPERTY_SHOTSNUM, sizeof(size_t),
                &shots, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(shots, 100U);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobQueryPropertyOutputS3Uri) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::RUNNING)
      .WithShots(42)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("tasks/task-id");
  auto client = std::make_unique<StubBraketClient>(std::move(task));
  const auto* clientPtr = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  ASSERT_NE(job, nullptr);

  size_t uriSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI, 0,
                nullptr, &uriSize),
            QDMI_SUCCESS);
  ASSERT_GT(uriSize, 0U);

  std::string uri(uriSize - 1, '\0');
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI,
                uriSize, uri.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(uri, "s3://results/tasks/task-id");
  EXPECT_EQ(clientPtr->calls(), 3U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       JobQueryPropertyOutputS3UriRequiresResolvedLocation) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::RUNNING)
      .WithShots(42)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("");
  auto client = std::make_unique<StubBraketClient>(std::move(task));
  const auto* clientPtr = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  ASSERT_NE(job, nullptr);

  size_t uriSize = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI, 0,
                nullptr, &uriSize),
            QDMI_ERROR_BADSTATE);
  EXPECT_EQ(clientPtr->calls(), 2U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       JobQueuePositionRequiresSubmittedQueuedTask) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  size_t queuePosition = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                freshJob, QDMI_DEVICE_JOB_PROPERTY_QUEUEPOSITION,
                sizeof(queuePosition), &queuePosition, nullptr),
            QDMI_ERROR_BADSTATE);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobCheckOmitsQueueInfo) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::QUEUED)
      .WithShots(42)
      .WithQueueInfo(
          Aws::Braket::Model::QuantumTaskQueueInfo{}.WithPosition("3"));
  auto client = std::make_unique<StubBraketClient>(std::move(task));
  const auto* clientPtr = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_QUEUED);
  EXPECT_EQ(clientPtr->calls(), 2U);
  EXPECT_FALSE(clientPtr->requestedQueueInfo());
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobQueuePositionRequestsQueueInfo) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::QUEUED)
      .WithShots(42)
      .WithQueueInfo(
          Aws::Braket::Model::QuantumTaskQueueInfo{}.WithPosition("3"));
  auto client = std::make_unique<StubBraketClient>(std::move(task));
  const auto* clientPtr = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  size_t queuePosition = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_QUEUEPOSITION,
                sizeof(queuePosition), &queuePosition, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(queuePosition, 3U);
  EXPECT_EQ(clientPtr->calls(), 2U);
  EXPECT_TRUE(clientPtr->requestedQueueInfo());
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

// =============================================================================
// AmazonBraketQDMILocalJobTest — job cancel() state machine
// =============================================================================

TEST_F(AmazonBraketQDMILocalJobTest, CancelsCreatedJobLocally) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_cancel(freshJob), QDMI_SUCCESS);
  QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(freshJob, &status),
            QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_CANCELED);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(freshJob, 1), QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_cancel(freshJob),
            QDMI_ERROR_INVALIDARGUMENT);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

// =============================================================================
// AmazonBraketQDMILocalJobTest — job wait() state machine
// =============================================================================

TEST_F(AmazonBraketQDMILocalJobTest, FreshJobRejectsSubmitAndWait) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(freshJob),
            QDMI_ERROR_BADSTATE);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(freshJob, 1),
            QDMI_ERROR_INVALIDARGUMENT);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       PrefetchReusesRecentStatusButCheckRefreshes) {
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::RUNNING);
  auto client = std::make_unique<StubBraketClient>(task);
  const auto* stub = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "task", &job),
            QDMI_SUCCESS);
  QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
  const auto calls = stub->calls();
  status = QDMI_JOB_STATUS_CREATED;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_Device_Job_TestAccess::poll(job, &status),
            QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_RUNNING);
  EXPECT_EQ(stub->calls(), calls);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
  EXPECT_EQ(stub->calls(), calls + 1);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, WaitCanResumeAnOutstandingPoll) {
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::RUNNING);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(task));
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "task", &job),
            QDMI_SUCCESS);

  task.SetStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED);
  auto client = std::make_unique<StubBraketClient>(task);
  const auto* stub = client.get();
  std::promise<void> release;
  client->pollGate = release.get_future().share();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));

  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(job, 1), QDMI_ERROR_TIMEOUT);
  release.set_value();
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(job, 1), QDMI_SUCCESS);
  EXPECT_EQ(stub->calls(), 1U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobWaitTimesOutDeterministically) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);

  WaitState state;
  state.elapsed = std::chrono::seconds{1};
  const auto functions = makeWaitFunctions(state);

  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_Device_Job_TestAccess::wait(freshJob, 1U, functions),
      QDMI_ERROR_TIMEOUT);
  EXPECT_EQ(state.checkCalls, 1U);
  EXPECT_EQ(state.nowCalls, 2U);
  EXPECT_EQ(state.sleepCalls, 0U);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobWaitCompletesAfterPolling) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);

  WaitState state;
  state.elapsed = std::chrono::milliseconds{100};
  state.finishOnCheck = 2;
  const auto functions = makeWaitFunctions(state);

  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_Device_Job_TestAccess::wait(freshJob, 1U, functions),
      QDMI_SUCCESS);
  EXPECT_EQ(state.checkCalls, 2U);
  EXPECT_EQ(state.nowCalls, 2U);
  EXPECT_EQ(state.sleepCalls, 1U);
  EXPECT_EQ(state.slept, std::chrono::milliseconds{60});
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobWaitResumesFastPollingOnHandoff) {
  auto* job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  WaitState state;
  state.elapsed = std::chrono::seconds{3};
  state.finishOnCheck = 5;
  auto functions = makeWaitFunctions(state);
  functions.waitForTurn = [](void* context,
                             std::chrono::steady_clock::time_point until) {
    auto& clock = *static_cast<WaitState*>(context);
    EXPECT_EQ(until.time_since_epoch() - clock.elapsed,
              std::chrono::milliseconds{500});
    // One full interval, then a handoff after 200 ms and a fast poll.
    if (clock.checkCalls == 2) {
      clock.elapsed = until.time_since_epoch();
    } else if (clock.checkCalls == 3) {
      clock.elapsed += std::chrono::milliseconds{200};
    }
  };
  EXPECT_EQ(AMAZON_BRAKET_QDMI_Device_Job_TestAccess::wait(job, 0, functions),
            QDMI_SUCCESS);
  EXPECT_EQ(state.slept, std::chrono::milliseconds{160});
  EXPECT_EQ(state.sleepCalls, 1U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobWaitPropagatesCheckFailure) {
  AMAZON_BRAKET_QDMI_Device_Job freshJob = nullptr;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &freshJob),
      QDMI_SUCCESS);

  WaitState state;
  state.checkResult = QDMI_ERROR_NOTSUPPORTED;
  const auto functions = makeWaitFunctions(state);

  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_Device_Job_TestAccess::wait(freshJob, 1U, functions),
      QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(state.checkCalls, 1U);
  EXPECT_EQ(state.nowCalls, 1U);
  EXPECT_EQ(state.sleepCalls, 0U);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

// =============================================================================
// AmazonBraketQDMILocalJobTest — job submit() local error paths
// =============================================================================

// submit() without a program set → INVALIDARGUMENT.
TEST_F(AmazonBraketQDMILocalJobTest,
       ExplicitS3UriAvoidsStsAndBucketManagement) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://ignored-environment/tasks");
  auto braketClient = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* braket = braketClient.get();
  auto s3Client = std::make_unique<StubS3Client>();
  const auto* s3 = s3Client.get();
  auto stsClient =
      std::make_unique<StubStsClient>(Aws::STS::STSErrors::ACCESS_DENIED);
  const auto* sts = stsClient.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::move(stsClient));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job),
            QDMI_SUCCESS);
  ASSERT_EQ(setProgram(job, BELL_STATE_PROGRAM, strlen(BELL_STATE_PROGRAM) + 1),
            QDMI_SUCCESS);
  constexpr auto s3Uri = "s3://explicit-results/experiments/run-42";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                strlen(s3Uri) + 1, s3Uri),
            QDMI_SUCCESS);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  EXPECT_EQ(sts->calls(), 0U);
  EXPECT_EQ(s3->createCalls(), 0U);
  EXPECT_EQ(braket->outputBucket(), "explicit-results");
  EXPECT_EQ(braket->outputPrefix(), "experiments/run-42");
  EXPECT_EQ(braket->deviceCalls(), 1U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobReservationIsAttachedToQuantumTask) {
  auto braketClient = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* braket = braketClient.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  constexpr std::string_view s3Uri = "s3://explicit-results/tasks";
  constexpr std::string_view reservationArn =
      "arn:aws:braket:us-east-1:123456789012:reservation/"
      "a1b2c3d4-5678-90ab-cdef-1234567890ab";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                s3Uri.size() + 1, s3Uri.data()),
            QDMI_SUCCESS);
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_query_property(
          job, QDMI_DEVICE_JOB_PROPERTY_RESERVATIONID, 0, nullptr, nullptr),
      QDMI_ERROR_BADSTATE);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, QDMI_DEVICE_JOB_PARAMETER_RESERVATIONID,
                reservationArn.size() + 1, reservationArn.data()),
            QDMI_SUCCESS);
  constexpr auto reservationProperty = QDMI_DEVICE_JOB_PROPERTY_RESERVATIONID;
  std::array<char, reservationArn.size() + 1> readback{};
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_query_property(
          job, reservationProperty, readback.size(), readback.data(), nullptr),
      QDMI_SUCCESS);
  EXPECT_EQ(std::string_view(readback.data(), reservationArn.size()),
            reservationArn);
  EXPECT_EQ(readback.back(), '\0');
  constexpr std::string_view malformed = "not-a-reservation-arn";
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, QDMI_DEVICE_JOB_PARAMETER_RESERVATIONID,
                malformed.size() + 1, malformed.data()),
            QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  EXPECT_EQ(braket->reservationArn(), reservationArn);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       JobIsSubmittedAndImmutableBeforeAwsAcceptsTask) {
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::CREATED);
  auto braketClient = std::make_unique<StubBraketClient>(std::move(task));
  auto* const braket = braketClient.get();
  braket->blockCreate();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));

  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  constexpr std::string_view s3Uri = "s3://explicit-results/tasks";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                s3Uri.size() + 1, s3Uri.data()),
            QDMI_SUCCESS);

  auto submission = std::async(std::launch::async, [job] {
    return AMAZON_BRAKET_QDMI_device_job_submit(job);
  });
  if (!braket->waitForCreate()) {
    braket->releaseCreate();
    FAIL() << "CreateQuantumTask was not reached";
  }

  QDMI_Job_Status status = QDMI_JOB_STATUS_FAILED;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_SUBMITTED);
  EXPECT_EQ(submission.wait_for(std::chrono::seconds{5}),
            std::future_status::ready);
  auto cancellation = std::async(std::launch::async, [job] {
    return AMAZON_BRAKET_QDMI_device_job_cancel(job);
  });
  constexpr size_t shots = 100;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM, sizeof(shots), &shots),
            QDMI_ERROR_BADSTATE);

  braket->releaseCreate();
  EXPECT_EQ(submission.get(), QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(job), QDMI_ERROR_BADSTATE);
  EXPECT_EQ(cancellation.get(), QDMI_SUCCESS);
  EXPECT_EQ(braket->cancelCalls(), 1U);
  EXPECT_EQ(braket->canceledArn(),
            "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id");
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_SUBMITTED);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, QueuedSubmissionCanBeCanceledLocally) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://explicit-results/tasks");
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  auto* const braket = client.get();
  braket->blockCreate();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  std::array<AMAZON_BRAKET_QDMI_Device_Job, 12> jobs{};
  for (auto& job : jobs) {
    job = createConfiguredJob(session);
    ASSERT_NE(job, nullptr);
  }
  auto submissions = std::async(std::launch::async, [&jobs] {
    for (auto* job : jobs) {
      EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(job), QDMI_SUCCESS);
    }
  });
  const bool overlapped = braket->waitForCreate(8);
  const auto submitted = submissions.wait_for(std::chrono::seconds{5});
  EXPECT_TRUE(overlapped);
  EXPECT_EQ(submitted, std::future_status::ready);
  EXPECT_EQ(braket->createCalls(), 8U);
  auto cancellation = std::async(std::launch::async, [job = jobs.back()] {
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_cancel(job), QDMI_SUCCESS);
    QDMI_Job_Status status = QDMI_JOB_STATUS_SUBMITTED;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
    EXPECT_EQ(status, QDMI_JOB_STATUS_CANCELED);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(job, 1), QDMI_SUCCESS);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                  job, QDMI_DEVICE_JOB_PROPERTY_ID, 0, nullptr, nullptr),
              QDMI_ERROR_NOTSUPPORTED);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_cancel(job),
              QDMI_ERROR_INVALIDARGUMENT);
  });
  EXPECT_EQ(cancellation.wait_for(std::chrono::seconds{5}),
            std::future_status::ready);
  braket->releaseCreate();
  submissions.get();
  cancellation.get();
  for (auto* job : jobs) {
    EXPECT_EQ(AMAZON_BRAKET_QDMI_Device_Job_TestAccess::awaitSubmission(job),
              job == jobs.back() ? QDMI_ERROR_NOTSUPPORTED : QDMI_SUCCESS);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
  EXPECT_EQ(braket->createCalls(), jobs.size() - 1);
  EXPECT_EQ(braket->cancelCalls(), 0U);
}

TEST_F(AmazonBraketQDMILocalJobTest, JobIdWaitsForAwsAcceptance) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://explicit-results/tasks");
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  auto* const braket = client.get();
  braket->blockCreate();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(job), QDMI_SUCCESS);
  if (!braket->waitForCreate()) {
    braket->releaseCreate();
    FAIL() << "CreateQuantumTask was not reached";
  }
  auto id = std::async(std::launch::async, [job] {
    std::array<char, 256> value{};
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                  job, QDMI_DEVICE_JOB_PROPERTY_ID, value.size(), value.data(),
                  nullptr),
              QDMI_SUCCESS);
    return std::string{value.data()};
  });
  braket->releaseCreate();
  EXPECT_EQ(id.get(),
            "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id");
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, RejectedSubmissionDoesNotStrandHandle) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://explicit-results/tasks");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(
                   Aws::Braket::Model::GetQuantumTaskResult{}));
  auto* const first = createConfiguredJob(session);
  ASSERT_NE(first, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(first), QDMI_SUCCESS);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::stopSubmissions(session);
  auto* const rejected = createConfiguredJob(session);
  ASSERT_NE(rejected, nullptr);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(rejected), QDMI_ERROR_FATAL);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(rejected, 1), QDMI_ERROR_FATAL);
  AMAZON_BRAKET_QDMI_device_job_free(first);
  AMAZON_BRAKET_QDMI_device_job_free(rejected);
}

TEST_F(AmazonBraketQDMILocalJobTest, FreeDrainsPendingSubmissions) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://explicit-results/tasks");
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  auto* const braket = client.get();
  braket->blockCreate();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(job), QDMI_SUCCESS);
  if (!braket->waitForCreate()) {
    braket->releaseCreate();
    FAIL() << "CreateQuantumTask was not reached";
  }
  auto freeing = std::async(std::launch::async,
                            [job] { AMAZON_BRAKET_QDMI_device_job_free(job); });
  braket->releaseCreate();
  freeing.get();
  EXPECT_EQ(braket->createCalls(), 1U);
}

TEST_F(AmazonBraketQDMILocalJobTest, CreateQuantumTaskFailuresMapAwsErrors) {
  constexpr std::array failures{
      std::pair{Aws::Braket::BraketErrors::ACCESS_DENIED,
                QDMI_ERROR_PERMISSIONDENIED},
      std::pair{Aws::Braket::BraketErrors::VALIDATION,
                QDMI_ERROR_INVALIDARGUMENT},
      std::pair{Aws::Braket::BraketErrors::DEVICE_OFFLINE, QDMI_ERROR_BADSTATE},
      std::pair{Aws::Braket::BraketErrors::DEVICE_RETIRED, QDMI_ERROR_BADSTATE},
      std::pair{Aws::Braket::BraketErrors::CONFLICT, QDMI_ERROR_BADSTATE},
      std::pair{Aws::Braket::BraketErrors::SERVICE_UNAVAILABLE,
                QDMI_ERROR_FATAL},
  };
  for (const auto& [error, expected] : failures) {
    SCOPED_TRACE(static_cast<int>(error));
    auto braketClient = std::make_unique<StubBraketClient>(
        Aws::Braket::Model::GetQuantumTaskResult{}, std::nullopt, std::nullopt,
        false, error);
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
        session, std::move(braketClient));
    auto* const job = createConfiguredJob(session);
    ASSERT_NE(job, nullptr);
    constexpr std::string_view s3Uri = "s3://explicit-results/tasks";
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                  job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                  s3Uri.size() + 1, s3Uri.data()),
              QDMI_SUCCESS);
    EXPECT_EQ(submitAndAwaitAcceptance(job), expected);
    QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), expected);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(job, 1), expected);
    EXPECT_EQ(status, QDMI_JOB_STATUS_FAILED);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest,
       EnvironmentS3UriAvoidsStsAndBucketManagement) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://environment-results/tasks");
  auto braketClient = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* braket = braketClient.get();
  auto s3Client = std::make_unique<StubS3Client>();
  const auto* s3 = s3Client.get();
  auto stsClient =
      std::make_unique<StubStsClient>(Aws::STS::STSErrors::ACCESS_DENIED);
  const auto* sts = stsClient.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::move(stsClient));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job),
            QDMI_SUCCESS);
  ASSERT_EQ(setProgram(job, BELL_STATE_PROGRAM, strlen(BELL_STATE_PROGRAM) + 1),
            QDMI_SUCCESS);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  EXPECT_EQ(sts->calls(), 0U);
  EXPECT_EQ(s3->createCalls(), 0U);
  EXPECT_EQ(braket->outputBucket(), "environment-results");
  EXPECT_EQ(braket->outputPrefix(), "tasks");
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, DefaultS3DestinationIsCreatedAndCached) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  auto braketClient = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* braket = braketClient.get();
  auto s3Client = std::make_unique<StubS3Client>();
  const auto* s3 = s3Client.get();
  auto stsClient = std::make_unique<StubStsClient>();
  const auto* sts = stsClient.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::move(stsClient));

  auto* const firstJob = createConfiguredJob(session);
  auto* const secondJob = createConfiguredJob(session);
  ASSERT_NE(firstJob, nullptr);
  ASSERT_NE(secondJob, nullptr);
  auto firstSubmission = std::async(std::launch::async, [firstJob] {
    return submitAndAwaitAcceptance(firstJob);
  });
  auto secondSubmission = std::async(std::launch::async, [secondJob] {
    return submitAndAwaitAcceptance(secondJob);
  });
  EXPECT_EQ(firstSubmission.get(), QDMI_SUCCESS);
  EXPECT_EQ(secondSubmission.get(), QDMI_SUCCESS);
  AMAZON_BRAKET_QDMI_device_job_free(firstJob);
  AMAZON_BRAKET_QDMI_device_job_free(secondJob);
  EXPECT_EQ(sts->calls(), 1U);
  EXPECT_EQ(s3->createCalls(), 1U);
  EXPECT_FALSE(s3->hasLocationConstraint());
  EXPECT_EQ(s3->bucket(), "amazon-braket-us-east-1-123456789012");
  EXPECT_EQ(braket->createCalls(), 2U);
  EXPECT_EQ(braket->outputBucket(), "amazon-braket-us-east-1-123456789012");
  EXPECT_EQ(braket->outputPrefix(), "tasks");
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DefaultS3DestinationMapsStsPermissionFailure) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  auto stsClient =
      std::make_unique<StubStsClient>(Aws::STS::STSErrors::ACCESS_DENIED);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::move(stsClient));
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job),
            QDMI_SUCCESS);
  ASSERT_EQ(setProgram(job, BELL_STATE_PROGRAM, strlen(BELL_STATE_PROGRAM) + 1),
            QDMI_SUCCESS);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_ERROR_PERMISSIONDENIED);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DefaultS3DestinationRequiresStsAndS3Clients) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(session, nullptr);
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_ERROR_BADSTATE);
  AMAZON_BRAKET_QDMI_device_job_free(job);

  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::make_unique<StubStsClient>());
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session, nullptr);
  auto* const secondJob = createConfiguredJob(session);
  ASSERT_NE(secondJob, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(secondJob), QDMI_ERROR_BADSTATE);
  AMAZON_BRAKET_QDMI_device_job_free(secondJob);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DefaultS3DestinationRejectsEmptyAccountId) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::make_unique<StubStsClient>(std::nullopt, ""));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_ERROR_FATAL);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, RegionalDefaultBucketSetsLocation) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setRegion(session,
                                                          "eu-north-1");
  auto braketClient = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* braket = braketClient.get();
  auto s3Client = std::make_unique<StubS3Client>();
  const auto* s3 = s3Client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::make_unique<StubStsClient>());

  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  EXPECT_TRUE(s3->hasLocationConstraint());
  EXPECT_EQ(braket->outputBucket(), "amazon-braket-eu-north-1-123456789012");
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, InvalidEnvironmentS3UriIsRejected) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "s3://missing-prefix");
  auto braketClient = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* braket = braketClient.get();
  auto s3Client = std::make_unique<StubS3Client>();
  const auto* s3 = s3Client.get();
  auto stsClient = std::make_unique<StubStsClient>();
  const auto* sts = stsClient.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::move(stsClient));

  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(sts->calls(), 0U);
  EXPECT_EQ(s3->createCalls(), 0U);
  EXPECT_EQ(braket->createCalls(), 0U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, DefaultBucketNameConflictIsDenied) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  auto s3Client = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .createError = Aws::S3::S3Errors::BUCKET_ALREADY_EXISTS,
  });
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::make_unique<StubStsClient>());
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_ERROR_PERMISSIONDENIED);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, AlreadyOwnedDefaultBucketIsReused) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  auto braketClient = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  auto s3Client = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .createError = Aws::S3::S3Errors::BUCKET_ALREADY_OWNED_BY_YOU,
  });
  const auto* s3 = s3Client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::make_unique<StubStsClient>());
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  EXPECT_EQ(s3->createCalls(), 1U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

class CreateBucketFailureTest
    : public AmazonBraketQDMILocalJobTest,
      public testing::WithParamInterface<
          std::tuple<Aws::S3::S3Errors, QDMI_STATUS>> {};

TEST_P(CreateBucketFailureTest, MapsServiceFailure) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  auto s3Client = std::make_unique<StubS3Client>(
      StubS3Client::Configuration{.createError = std::get<0>(GetParam())});
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::make_unique<StubStsClient>());
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), std::get<1>(GetParam()));
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

INSTANTIATE_TEST_SUITE_P(
    AmazonBraketQDMILocalJobTest, CreateBucketFailureTest,
    testing::Values(std::tuple{Aws::S3::S3Errors::ACCESS_DENIED,
                               QDMI_ERROR_PERMISSIONDENIED},
                    std::tuple{Aws::S3::S3Errors::SERVICE_UNAVAILABLE,
                               QDMI_ERROR_FATAL}));

TEST_F(AmazonBraketQDMILocalJobTest,
       ConcurrentDefaultBucketCreationIsAccepted) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  auto braketClient = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* braket = braketClient.get();
  auto s3Client = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .createError = Aws::S3::S3Errors::UNKNOWN,
      .exceptionName = "OperationAborted",
      .errorMessage = "A conflicting conditional operation is in progress",
  });
  const auto* s3 = s3Client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::move(braketClient));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::make_unique<StubStsClient>());
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  EXPECT_EQ(s3->createCalls(), 1U);
  EXPECT_EQ(braket->createCalls(), 1U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       UnrelatedOperationAbortedBucketFailureIsRejected) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "");
  auto s3Client = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .createError = Aws::S3::S3Errors::UNKNOWN,
      .exceptionName = "OperationAborted",
      .errorMessage = "A different operation was aborted",
  });
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(
      session, std::make_unique<StubStsClient>());

  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_ERROR_FATAL);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       PrefetchIsBoundedAndForegroundResultsBypassItsQueue) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://explicit-results/tasks");
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithOutputS3Bucket("returned-results")
      .WithOutputS3Directory("returned/task");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));
  auto client = std::make_unique<StubS3Client>();
  auto* const s3 = client.get();
  s3->blockGets(8);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session,
                                                            std::move(client));
  std::array<AMAZON_BRAKET_QDMI_Device_Job, 9> jobs{};
  for (auto& job : jobs) {
    job = createConfiguredJob(session);
    EXPECT_NE(job, nullptr);
    EXPECT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  }
  const bool overlapped = s3->waitForGets(8);
  EXPECT_EQ(s3->getObjectCalls(), 8U);
  QDMI_Job_Status status = QDMI_JOB_STATUS_SUBMITTED;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(jobs.back(), &status),
            QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_DONE);
  auto foreground = std::async(std::launch::async, [&jobs] {
    return AMAZON_BRAKET_QDMI_device_job_get_results(
        jobs.back(), 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr);
  });
  const bool bypassed = s3->waitForGets(9);
  if (!bypassed) {
    s3->releaseGets();
  }
  EXPECT_EQ(foreground.get(), QDMI_SUCCESS);
  auto freeing = std::async(std::launch::async, [&jobs] {
    AMAZON_BRAKET_QDMI_device_job_free(jobs.back());
  });
  const auto freed = freeing.wait_for(std::chrono::seconds{5});
  s3->releaseGets();
  EXPECT_TRUE(overlapped);
  EXPECT_TRUE(bypassed);
  EXPECT_EQ(freed, std::future_status::ready);
  freeing.get();
  jobs.back() = nullptr;
  for (auto* job : jobs) {
    if (job == nullptr) {
      continue;
    }
    std::array<char, 6> shots{};
    EXPECT_EQ(
        AMAZON_BRAKET_QDMI_device_job_get_results(
            job, 0, QDMI_JOB_RESULT_SHOTS, shots.size(), shots.data(), nullptr),
        QDMI_SUCCESS);
    EXPECT_STREQ(shots.data(), "00,11");
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
  EXPECT_EQ(s3->getObjectCalls(), jobs.size());
}

TEST_F(AmazonBraketQDMILocalJobTest,
       FailedPrefetchLeavesForegroundRetrievalAvailable) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://explicit-results/tasks");
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithOutputS3Bucket("returned-results")
      .WithOutputS3Directory("returned/task");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));
  auto client = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .getObjectError = Aws::S3::S3Errors::ACCESS_DENIED,
  });
  const auto* const s3 = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session,
                                                            std::move(client));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  ASSERT_TRUE(s3->waitForGets(1));
  EXPECT_EQ(s3->getObjectCalls(), 1U);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(job, 1), QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
            QDMI_ERROR_PERMISSIONDENIED);
  EXPECT_EQ(s3->getObjectCalls(), 2U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, PrefetchDoesNotStarveLaterCompletedJobs) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://explicit-results/tasks");
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::QUEUED)
      .WithOutputS3Bucket("returned-results")
      .WithOutputS3Directory("returned/task");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));
  auto client = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .getObjectError = Aws::S3::S3Errors::ACCESS_DENIED,
  });
  const auto* s3 = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session,
                                                            std::move(client));
  std::array<AMAZON_BRAKET_QDMI_Device_Job, 9> jobs{};
  for (auto& job : jobs) {
    job = createConfiguredJob(session);
    ASSERT_NE(job, nullptr);
    ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  }
  QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_check(jobs.back(), &status),
            QDMI_SUCCESS);
  /// Model a foreground observation of completion while earlier jobs stay
  /// queued.
  AMAZON_BRAKET_QDMI_Device_Job_TestAccess::setStatus(jobs.back(),
                                                      QDMI_JOB_STATUS_DONE);
  EXPECT_TRUE(s3->waitForGets(1));
  AMAZON_BRAKET_QDMI_device_session_free(std::exchange(session, nullptr));
}

TEST_F(AmazonBraketQDMILocalJobTest, SessionFreeStopsBackgroundPolling) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI,
      "s3://explicit-results/tasks");
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::QUEUED);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  QDMI_Job_Status status = QDMI_JOB_STATUS_SUBMITTED;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_QUEUED);
  AMAZON_BRAKET_QDMI_device_session_free(std::exchange(session, nullptr));
}

TEST_F(AmazonBraketQDMILocalJobTest,
       ResultRetrievalUsesTaskReturnedS3Location) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult
      task; // NOLINT(misc-const-correctness)
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithShots(3)
      .WithOutputS3Bucket("task-returned-results")
      .WithOutputS3Directory("returned/task-id");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));
  auto s3Client = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .resultJson =
          R"({"measuredQubits":[2,1,0],"measurements":[[0,0,1],[1,0,1],[0,0,1]]})",
  });
  const auto* s3 = s3Client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::move(s3Client));

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  size_t resultSize = 0; // NOLINT(misc-const-correctness)
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, &resultSize),
            QDMI_SUCCESS);
  std::string result(resultSize - 1, '\0');
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_results(
          job, 0, QDMI_JOB_RESULT_SHOTS, resultSize, result.data(), nullptr),
      QDMI_SUCCESS);
  EXPECT_EQ(result, "001,101,001");
  std::array<char, 8> keys{};
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_results(
          job, 0, QDMI_JOB_RESULT_HIST_KEYS, keys.size(), keys.data(), nullptr),
      QDMI_SUCCESS);
  EXPECT_STREQ(keys.data(), "001,101");
  std::array<size_t, 2> counts{};
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_HIST_VALUES, sizeof(counts),
                counts.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(counts, (std::array<size_t, 2>{2, 1}));
  size_t undersized = 0;
  for (const auto type : {
           QDMI_JOB_RESULT_SHOTS,
           QDMI_JOB_RESULT_HIST_KEYS,
           QDMI_JOB_RESULT_HIST_VALUES,
       }) {
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(job, 0, type, 1,
                                                        &undersized, nullptr),
              QDMI_ERROR_INVALIDARGUMENT);
  }
  for (const auto type : {
           QDMI_JOB_RESULT_STATEVECTOR_DENSE,
           QDMI_JOB_RESULT_PROBABILITIES_DENSE,
       }) {
    size_t unsupportedSize = 99;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                  job, 0, type, 0, nullptr, &unsupportedSize),
              QDMI_ERROR_NOTSUPPORTED);
    EXPECT_EQ(unsupportedSize, 0U);
  }
  EXPECT_EQ(s3->getObjectCalls(), 1U);
  EXPECT_EQ(s3->getObjectBucket(), "task-returned-results");
  EXPECT_EQ(s3->getObjectKey(), "returned/task-id/results.json");
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, ResultRetrievalMapsS3PermissionFailure) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithShots(2)
      .WithOutputS3Bucket("task-returned-results")
      .WithOutputS3Directory("returned/task-id");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::make_unique<StubS3Client>(StubS3Client::Configuration{
                   .getObjectError = Aws::S3::S3Errors::ACCESS_DENIED,
               }));
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
            QDMI_ERROR_PERMISSIONDENIED);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, ResultRetrievalMapsMissingS3Object) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithShots(2)
      .WithOutputS3Bucket("task-returned-results")
      .WithOutputS3Directory("returned/task-id");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::make_unique<StubS3Client>(StubS3Client::Configuration{
                   .getObjectError = Aws::S3::S3Errors::NO_SUCH_KEY,
               }));
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
            QDMI_ERROR_NOTFOUND);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

class InvalidResultDocumentTest
    : public AmazonBraketQDMILocalJobTest,
      public testing::WithParamInterface<std::string> {};

TEST_P(InvalidResultDocumentTest, IsRejected) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithQuantumTaskArn(taskArn)
      .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithShots(2)
      .WithOutputS3Bucket("task-returned-results")
      .WithOutputS3Directory("returned/task-id");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(std::move(task)));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::make_unique<StubS3Client>(
                   StubS3Client::Configuration{.resultJson = GetParam()}));
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &job),
            QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
            QDMI_ERROR_FATAL);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

INSTANTIATE_TEST_SUITE_P(
    AmazonBraketQDMILocalJobTest, InvalidResultDocumentTest,
    testing::Values(
        "not-json", R"({"metadata":{}})", R"({"measurements":[[0,1]]})",
        R"({"measuredQubits":null,"measurements":[[0,1]]})",
        R"({"measuredQubits":0,"measurements":[[0,1]]})",
        R"({"measuredQubits":[0,0],"measurements":[[0,1]]})",
        R"({"measuredQubits":[-1,0],"measurements":[[0,1]]})",
        R"({"measuredQubits":["0",1],"measurements":[[0,1]]})",
        R"({"measuredQubits":[0,1],"measurements":null})",
        R"({"measuredQubits":[0,1],"measurements":0})",
        R"({"measuredQubits":[0,1],"measurements":[0]})",
        R"({"measuredQubits":[0,1],"measurements":[[0]]})",
        R"({"measuredQubits":[0,1],"measurements":[[0,1,0]]})",
        R"({"measuredQubits":[0,1],"measurements":[[0,2]]})",
        R"({"measuredQubits":[0,1],"measurements":[[0,true]]})",
        R"({"measuredQubits":[0,1],"measurements":[[0,4294967296]]})"));

// =============================================================================
// DeviceParser offline error-path tests
// =============================================================================

namespace {
auto operationNames(
    const std::vector<AMAZON_BRAKET_QDMI_Operation_impl_d*>& operations)
    -> std::vector<std::string> {
  std::vector<std::string> names;
  names.reserve(operations.size());
  std::ranges::transform(
      operations, std::back_inserter(names),
      [](const auto* operation) { return operation->name_; });
  return names;
}

auto siteNames(const ParsedDeviceProperties& properties)
    -> std::vector<std::string> {
  std::vector<std::string> names;
  names.reserve(properties.sitesPtr.size());
  std::ranges::transform(properties.sitesPtr, std::back_inserter(names),
                         [](const auto* site) { return site->name_; });
  return names;
}

auto siteIndices(const ParsedDeviceProperties& properties)
    -> std::vector<size_t> {
  std::vector<size_t> indices;
  indices.reserve(properties.sitesPtr.size());
  std::ranges::transform(properties.sitesPtr, std::back_inserter(indices),
                         [](const auto* site) { return site->id_; });
  return indices;
}

struct CapabilityFixtureCase {
  std::string_view name;
  std::string_view json;
  Aws::Braket::Model::DeviceType type;
  std::vector<std::string> sites;
  std::vector<size_t> indices;
  std::vector<std::string> nativeOperations;
  std::vector<std::string> supportedOperations;
  size_t directedEdges;
};
} // namespace

TEST(DeviceParserOfflineTest, RejectsMalformedCapabilityDocuments) {
  ParsedDeviceProperties properties;
  EXPECT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::NOT_SET, R"({})", properties),
            QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::SIMULATOR, R"({)", properties),
            QDMI_ERROR_FATAL);
  EXPECT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::SIMULATOR, R"({})", properties),
            QDMI_ERROR_FATAL);
  EXPECT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::SIMULATOR, R"({"paradigm":{}})",
                properties),
            QDMI_ERROR_FATAL);
  EXPECT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::SIMULATOR,
                R"({"paradigm":{"qubitCount":0}})", properties),
            QDMI_ERROR_FATAL);
  EXPECT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":2,"nativeGateSet":["x"],"connectivity":{"fullyConnected":false,"connectivityGraph":{"a":["b"]}}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_SUCCESS);
  EXPECT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":3,"nativeGateSet":["x"],"connectivity":{"fullyConnected":false,"connectivityGraph":{"a":["b"]}}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_SUCCESS);
  EXPECT_EQ(properties.qubitCount, 3U);
  EXPECT_EQ(siteNames(properties), (std::vector<std::string>{"a", "b"}));
  EXPECT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":1,"nativeGateSet":["x"],"connectivity":{"fullyConnected":false,"connectivityGraph":{"a":["b"]}}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_ERROR_FATAL);
  EXPECT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":2,"nativeGateSet":["x"]},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_ERROR_FATAL);
  EXPECT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":2,"nativeGateSet":["x"],"connectivity":{"fullyConnected":false}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_ERROR_FATAL);
  EXPECT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":2,"nativeGateSet":["x"],"connectivity":{"fullyConnected":false,"connectivityGraph":{"184467440737095516160000":["a"],"a":[]}}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_ERROR_FATAL);
  EXPECT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":2,"connectivity":{"fullyConnected":true}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_ERROR_FATAL);
}

TEST(DeviceParserOfflineTest, HandlesSingleSiteAndCalibrationEdgeCases) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::SIMULATOR,
          R"({"paradigm":{"qubitCount":1},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_SUCCESS);
  EXPECT_FALSE(properties.couplingMap);

  ASSERT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":1,"nativeGateSet":["x"],"connectivity":{"fullyConnected":true}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}},"standardized":{"T1":{"value":1.0,"unit":"min"},"oneQubitProperties":{"0":{"T1":{"value":-1.0,"unit":"S"},"T2":{"value":0.0,"unit":"S"}},"unknown":{"T1":{"value":0.001,"unit":"S"}}}}})",
          properties),
      QDMI_SUCCESS);
  ASSERT_EQ(properties.sitesPtr.size(), 1U);
  EXPECT_EQ(properties.sitesPtr.front()->t1_, std::nullopt);
  EXPECT_EQ(properties.sitesPtr.front()->t2_, std::nullopt);
}

TEST_F(AmazonBraketQDMILocalJobTest, IgnoresMalformedCalibrationFields) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::QPU, R"({
    "paradigm":{"qubitCount":2,"nativeGateSet":["rx","cz"],"connectivity":{"fullyConnected":true}},
    "action":{"braket.ir.openqasm.program":{"supportedOperations":["rx","cz"]}},
    "standardized":{
      "T1":{"value":1e10,"unit":"s"}, "T2":{"value":2e10,"unit":"s"},
      "singleQubitFidelity":{}, "oneQubitProperties":{"0":{"oneQubitFidelity":42}},
      "twoQubitProperties":{"0-1":{"twoQubitGateFidelity":[
        {"gateName":"cz","fidelity":1.1},{"gateName":"CZ","fidelity":0.95}
      ]}}
    }
  })",
                properties),
            QDMI_SUCCESS);
  EXPECT_EQ(properties.sitesPtr.front()->t1_, 10'000'000'000'000'000'000ULL);
  EXPECT_FALSE(properties.sitesPtr.front()->t2_);
  EXPECT_FALSE(properties.operationsMap.at("rx")->fidelity_);
  const auto architecture =
      installParsedArchitecture(session, std::move(properties));
  auto sites = architecture->sitesPtr;
  for (int i = 0; i < 2; ++i) {
    double fidelity = 0;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                  session, architecture->operationsMap.at("cz"), sites.size(),
                  sites.data(), 0, nullptr, QDMI_OPERATION_PROPERTY_FIDELITY,
                  sizeof(fidelity), &fidelity, nullptr),
              QDMI_SUCCESS);
    EXPECT_DOUBLE_EQ(fidelity, 0.95);
    std::ranges::reverse(sites);
  }
}

TEST(DeviceParserOfflineTest, ParsesRepresentativeCapabilityFixtures) {
  using Aws::Braket::Model::DeviceType;
  using namespace amazon::braket::qdmi::test;
  const std::vector<CapabilityFixtureCase> fixtures{
      {
          .name = "AQT IBEX-Q1",
          .json = AQT_IBEX_Q1,
          .type = DeviceType::QPU,
          .sites = {"0", "1", "2", "3"},
          .indices = {0, 1, 2, 3},
          .nativeOperations = {"prx", "xx", "rz", "measure"},
          .supportedOperations =
              {
                  "prx",
                  "xx",
                  "rz",
                  "h",
                  "cnot",
                  "swap",
                  "measure",
              },
          .directedEdges = 12,
      },
      {
          .name = "IonQ Forte",
          .json = IONQ_FORTE,
          .type = DeviceType::QPU,
          .sites = {"0", "1", "2"},
          .indices = {0, 1, 2},
          .nativeOperations = {"gpi", "gpi2", "zz", "measure"},
          .supportedOperations =
              {
                  "x",
                  "y",
                  "z",
                  "rx",
                  "ry",
                  "rz",
                  "h",
                  "cnot",
                  "gpi",
                  "gpi2",
                  "zz",
                  "measure",
              },
          .directedEdges = 6,
      },
      {
          .name = "IQM Garnet",
          .json = IQM_GARNET,
          .type = DeviceType::QPU,
          .sites = {"1", "2", "5"},
          .indices = {1, 2, 5},
          .nativeOperations = {"cz", "prx", "measure"},
          .supportedOperations =
              {
                  "h",
                  "cnot",
                  "cz",
                  "prx",
                  "rx",
                  "rz",
                  "measure",
              },
          .directedEdges = 3,
      },
      {
          .name = "Rigetti Ankaa-3",
          .json = RIGETTI_ANKAA_3,
          .type = DeviceType::QPU,
          .sites = {"0", "1", "2"},
          .indices = {0, 1, 2},
          .nativeOperations = {"rx", "rz", "iswap", "measure"},
          .supportedOperations =
              {
                  "rx",
                  "rz",
                  "iswap",
                  "cz",
                  "xy",
                  "h",
                  "cnot",
                  "measure",
              },
          .directedEdges = 2,
      },
      {
          .name = "Rigetti 12-site ordering",
          .json = RIGETTI_ANKAA_12,
          .type = DeviceType::QPU,
          .sites =
              {
                  "0",
                  "1",
                  "2",
                  "3",
                  "4",
                  "5",
                  "6",
                  "7",
                  "8",
                  "9",
                  "10",
                  "11",
              },
          .indices = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11},
          .nativeOperations = {"rx", "rz", "cz", "measure"},
          .supportedOperations = {"rx", "rz", "cz", "measure"},
          .directedEdges = 11,
      },
      {
          .name = "SV1",
          .json = SV1,
          .type = DeviceType::SIMULATOR,
          .sites = {"0", "1", "2", "3"},
          .indices = {0, 1, 2, 3},
          .nativeOperations =
              {
                  "h",
                  "cnot",
                  "rx",
                  "ry",
                  "rz",
                  "unitary",
                  "gphase",
                  "measure",
              },
          .supportedOperations =
              {
                  "h",
                  "cnot",
                  "rx",
                  "ry",
                  "rz",
                  "unitary",
                  "gphase",
                  "measure",
              },
          .directedEdges = 12,
      },
      {
          .name = "DM1",
          .json = DM1,
          .type = DeviceType::SIMULATOR,
          .sites = {"0", "1", "2"},
          .indices = {0, 1, 2},
          .nativeOperations =
              {
                  "x",
                  "cnot",
                  "kraus",
                  "bit_flip",
                  "gphase",
                  "measure",
              },
          .supportedOperations =
              {
                  "x",
                  "cnot",
                  "kraus",
                  "bit_flip",
                  "gphase",
                  "measure",
              },
          .directedEdges = 6,
      },
  };

  for (const auto& fixture : fixtures) {
    SCOPED_TRACE(fixture.name);
    ParsedDeviceProperties properties;
    ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                  fixture.type, std::string{fixture.json}, properties),
              QDMI_SUCCESS);
    EXPECT_EQ(properties.qubitCount, fixture.sites.size());
    EXPECT_EQ(properties.supportPhysicalQubits, fixture.name == "IQM Garnet");
    EXPECT_EQ(properties.supportVerbatim, fixture.name == "IQM Garnet");
    EXPECT_EQ(properties.requiresAllQubitsMeasurement, fixture.name == "SV1");
    EXPECT_EQ(siteNames(properties), fixture.sites);
    EXPECT_EQ(siteIndices(properties), fixture.indices);
    const bool fullyConnected = fixture.name == "AQT IBEX-Q1" ||
                                fixture.name == "IonQ Forte" ||
                                fixture.type == DeviceType::SIMULATOR;
    EXPECT_EQ(!properties.couplingMap, fullyConnected);
    if (properties.couplingMap) {
      EXPECT_EQ(properties.couplingMap->size(), fixture.directedEdges * 2);
    }
    EXPECT_EQ(operationNames(properties.operationsPtr),
              fixture.nativeOperations);
    EXPECT_EQ(operationNames(properties.supportedOperationsPtr),
              fixture.supportedOperations);
    if (fixture.type == DeviceType::QPU) {
      for (const auto* operation : properties.operationsPtr) {
        EXPECT_TRUE(operation->numQubits_.has_value());
        EXPECT_TRUE(operation->numParams_.has_value());
      }
    }
  }
}

TEST(DeviceParserOfflineTest, CountsDistinctOrderedCouplings) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::QPU,
                R"({
    "paradigm":{"qubitCount":2,"nativeGateSet":["cnot"],
      "connectivity":{"fullyConnected":false,
        "connectivityGraph":{"0":["0","1","1"]}}},
    "action":{"braket.ir.openqasm.program":{"supportedOperations":["cnot"]}}
  })",
                properties),
            QDMI_SUCCESS);
  ASSERT_TRUE(properties.couplingMap);
  EXPECT_EQ(
      *properties.couplingMap,
      (std::vector{properties.sitesMap.at("0"), properties.sitesMap.at("1")}));
}

TEST(DeviceParserOfflineTest, RejectsAliasedDecimalSiteIndices) {
  ParsedDeviceProperties properties;
  EXPECT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":2,"nativeGateSet":["x"],"connectivity":{"fullyConnected":false,"connectivityGraph":{"1":["01"],"01":[]}}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_ERROR_FATAL);
}

TEST_F(AmazonBraketQDMILocalJobTest, ReportsDeviceWideCalibration) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::QPU,
                std::string{amazon::braket::qdmi::test::AQT_IBEX_Q1},
                properties),
            QDMI_SUCCESS);
  const auto architecture =
      installParsedArchitecture(session, std::move(properties));
  for (const auto* site : architecture->sitesPtr) {
    EXPECT_EQ(site->t1_, 1'100'000'000U);
    EXPECT_EQ(site->t2_, 200'000'000U);
  }

  const auto query = [&](const char* name, const QDMI_Operation_Property prop,
                         const std::vector<AMAZON_BRAKET_QDMI_Site>& sites,
                         auto& value) {
    return AMAZON_BRAKET_QDMI_device_session_query_operation_property(
        session, architecture->operationsMap.at(name), sites.size(),
        sites.empty() ? nullptr : sites.data(), 0, nullptr, prop, sizeof(value),
        &value, nullptr);
  };
  const auto& sites = architecture->sitesPtr;
  double fidelity = 0.0;
  uint64_t duration = 0;
  for (const auto& [name, locus, expectedFidelity, expectedDuration] :
       std::vector<std::tuple<const char*, std::vector<AMAZON_BRAKET_QDMI_Site>,
                              double, uint64_t>>{
           {"prx", {}, 0.998, 40'000},
           {"prx", {sites[0]}, 0.999, 40'000},
           {"prx", {sites[1]}, 0.998, 40'000},
           {"xx", {sites[1], sites[3]}, 0.98, 300'000},
           {"measure", {sites[2]}, 0.997, 700'000},
       }) {
    SCOPED_TRACE(name);
    ASSERT_EQ(query(name, QDMI_OPERATION_PROPERTY_FIDELITY, locus, fidelity),
              QDMI_SUCCESS);
    EXPECT_DOUBLE_EQ(fidelity, expectedFidelity);
    ASSERT_EQ(query(name, QDMI_OPERATION_PROPERTY_DURATION, locus, duration),
              QDMI_SUCCESS);
    EXPECT_EQ(duration, expectedDuration);
  }
  EXPECT_EQ(query("xx", QDMI_OPERATION_PROPERTY_FIDELITY, {sites[0]}, fidelity),
            QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(query("xx", QDMI_OPERATION_PROPERTY_DURATION, {sites[0], sites[0]},
                  duration),
            QDMI_ERROR_NOTSUPPORTED);
  // RZ is virtual, and CNOT is not native.
  for (const auto* name : {"rz", "cnot"}) {
    EXPECT_EQ(query(name, QDMI_OPERATION_PROPERTY_FIDELITY, {}, fidelity),
              QDMI_ERROR_NOTSUPPORTED);
    EXPECT_EQ(query(name, QDMI_OPERATION_PROPERTY_DURATION, {}, duration),
              QDMI_ERROR_NOTSUPPORTED);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest, NativeParameterDomains) {
  using namespace amazon::braket::qdmi::test;
  using Domains = std::map<std::string, std::vector<double>>;
  const auto check = [this](std::string_view fixture, const char* provider,
                            Domains domains) {
    ParsedDeviceProperties properties;
    ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                  Aws::Braket::Model::DeviceType::QPU, std::string{fixture},
                  properties),
              QDMI_SUCCESS);
    const auto architecture =
        installParsedArchitecture(session, std::move(properties));
    architecture->provider = provider;
    for (auto* operation : architecture->operationsPtr) {
      SCOPED_TRACE(operation->name_);
      std::array<double, 8> domain{};
      size_t size = 0;
      const auto status =
          AMAZON_BRAKET_QDMI_device_session_query_operation_property(
              session, operation, 0, nullptr, 0, nullptr,
              QDMI_OPERATION_PROPERTY_PARAMETERDOMAIN, sizeof(domain),
              domain.data(), &size);
      const auto expected = domains.find(operation->name_);
      if (expected == domains.end()) {
        EXPECT_EQ(status, QDMI_ERROR_NOTSUPPORTED);
        continue;
      }
      ASSERT_EQ(status, QDMI_SUCCESS);
      ASSERT_EQ(size, expected->second.size() * sizeof(double));
      EXPECT_TRUE(std::ranges::equal(
          expected->second, std::span{domain}.first(expected->second.size())));
      domains.erase(expected);
    }
    EXPECT_TRUE(domains.empty());
  };
  constexpr auto pi = std::numbers::pi;
  check(RIGETTI_ANKAA_3, "Rigetti",
        {{"rx", {-pi, -pi, -pi / 2, -pi / 2, pi / 2, pi / 2, pi, pi}}});
  check(AQT_IBEX_Q1, "AQT",
        {{"prx", {0.0, pi, 0.0, 2 * pi}}, {"xx", {0.0, pi / 2}}});
  check(IONQ_FORTE, "IonQ", {{"zz", {-pi / 2, pi / 2}}});
}

TEST(DeviceParserOfflineTest, AssignsDeterministicNonnumericSiteIndices) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::QPU,
          R"({"paradigm":{"qubitCount":4,"nativeGateSet":["x"],"connectivity":{"fullyConnected":false,"connectivityGraph":{"2":["10"],"10":["alpha"],"alpha":["beta"],"beta":[]}}},"action":{"braket.ir.openqasm.program":{"supportedOperations":["x"]}}})",
          properties),
      QDMI_SUCCESS);
  EXPECT_EQ(siteNames(properties),
            (std::vector<std::string>{"2", "10", "alpha", "beta"}));
  EXPECT_EQ(siteIndices(properties), (std::vector<size_t>{2, 10, 0, 1}));
}

TEST_F(AmazonBraketQDMILocalJobTest,
       SiteIndexQueriesPreserveProviderProgramIndices) {
  const auto checkFixture = [this](const std::string_view json,
                                   const std::vector<size_t>& expected) {
    ParsedDeviceProperties properties;
    ASSERT_EQ(
        GateModelCapabilityParser::parseProperties(
            Aws::Braket::Model::DeviceType::QPU, std::string{json}, properties),
        QDMI_SUCCESS);
    const auto architecture =
        installParsedArchitecture(session, std::move(properties));
    ASSERT_EQ(architecture->sitesPtr.size(), expected.size());
    for (size_t position = 0; position < expected.size(); ++position) {
      SCOPED_TRACE(position);
      size_t index = std::numeric_limits<size_t>::max();
      size_t sizeRet = 0;
      EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_site_property(
                    session, architecture->sitesPtr[position],
                    QDMI_SITE_PROPERTY_INDEX, sizeof(index), &index, &sizeRet),
                QDMI_SUCCESS);
      EXPECT_EQ(sizeRet, sizeof(size_t));
      EXPECT_EQ(index, expected[position]);
    }
  };

  using namespace amazon::braket::qdmi::test;
  checkFixture(IQM_GARNET, {1, 2, 5});
  checkFixture(RIGETTI_ANKAA_12, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11});
}

TEST(DeviceParserOfflineTest,
     NativeAndSupportedViewsShareCanonicalOperationHandles) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::QPU,
                std::string{amazon::braket::qdmi::test::IQM_GARNET},
                properties),
            QDMI_SUCCESS);

  const auto* const nativeCz = properties.operationsPtr.front();
  const auto supportedCz = std::ranges::find_if(
      properties.supportedOperationsPtr,
      [](const auto* operation) { return operation->name_ == "cz"; });
  ASSERT_NE(supportedCz, properties.supportedOperationsPtr.end());
  EXPECT_EQ(nativeCz, *supportedCz);
  EXPECT_EQ(properties.allOperationsPtr.size(), properties.operations.size());
  EXPECT_EQ(properties.sitesMap.at("1")->t1_, 40'000U);
  EXPECT_EQ(properties.sitesMap.at("5")->t2_, 50'000U);
}

TEST(DeviceParserOfflineTest, PreservesMergedOperationSignatureRegistry) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::SIMULATOR,
          R"({"paradigm":{"qubitCount":3},"action":{"braket.ir.openqasm.program":{"supportedOperations":["cc_prx","measure_ff","ms","unitary","kraus","gphase","bit_flip","ccnot"]}}})",
          properties),
      QDMI_SUCCESS);

  ASSERT_EQ(properties.operationsMap.size(), 9U);
  EXPECT_EQ(properties.operationsMap.at("ms")->numQubits_, 2U);
  EXPECT_EQ(properties.operationsMap.at("ms")->numParams_, 3U);
  EXPECT_EQ(properties.operationsMap.at("gphase")->numQubits_, 0U);
  EXPECT_EQ(properties.operationsMap.at("gphase")->numParams_, 1U);

  for (const auto* name : {"cc_prx", "measure_ff"}) {
    const auto* operation = properties.operationsMap.at(name);
    EXPECT_EQ(operation->numQubits_, 1U);
    EXPECT_FALSE(operation->numParams_.has_value());
  }
  for (const auto* name : {"unitary", "kraus", "bit_flip"}) {
    const auto* operation = properties.operationsMap.at(name);
    EXPECT_FALSE(operation->numQubits_.has_value());
    EXPECT_FALSE(operation->numParams_.has_value());
  }
  EXPECT_EQ(properties.operationsMap.at("measure")->numQubits_, 1U);
  EXPECT_EQ(properties.operationsMap.at("measure")->numParams_, 0U);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       PublicQueriesAcceptSupportedAndUnknownOperations) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(
      GateModelCapabilityParser::parseProperties(
          Aws::Braket::Model::DeviceType::SIMULATOR,
          R"({"paradigm":{"qubitCount":3},"action":{"braket.ir.openqasm.program":{"supportedOperations":["gphase","unitary","kraus","future_gate","cnot"]}}})",
          properties),
      QDMI_SUCCESS);
  const auto architecture =
      installParsedArchitecture(session, std::move(properties));

  architecture->deviceType = Aws::Braket::Model::DeviceType::SIMULATOR;
  bool fullyConnected = false;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_ISFULLYCONNECTED,
                sizeof(fullyConnected), &fullyConnected, nullptr),
            QDMI_SUCCESS);
  EXPECT_TRUE(fullyConnected);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_CUSTOM2, 0, nullptr, nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_COUPLINGMAP, 0, nullptr, nullptr),
            QDMI_ERROR_NOTSUPPORTED);

  for (const auto* name : {"cnot", "gphase", "unitary", "kraus"}) {
    SCOPED_TRACE(name);
    auto* const operation = architecture->operationsMap.at(name);
    bool everywhere = false;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                  session, operation, 0, nullptr, 0, nullptr,
                  QDMI_OPERATION_PROPERTY_ISAPPLICABLEEVERYWHERE,
                  sizeof(everywhere), &everywhere, nullptr),
              QDMI_SUCCESS);
    EXPECT_TRUE(everywhere);
  }
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, architecture->operationsMap.at("future_gate"), 0,
                nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_ISAPPLICABLEEVERYWHERE, 0, nullptr,
                nullptr),
            QDMI_ERROR_NOTSUPPORTED);

  auto* const gphase = architecture->operationsMap.at("gphase");
  size_t numQubits = 1;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, gphase, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_QUBITSNUM, sizeof(numQubits),
                &numQubits, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(numQubits, 0U);

  size_t numParameters = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, gphase, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_PARAMETERSNUM, sizeof(numParameters),
                &numParameters, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(numParameters, 1U);

  for (const auto* name : {"unitary", "future_gate"}) {
    auto* const operation = architecture->operationsMap.at(name);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                  session, operation, 0, nullptr, 0, nullptr,
                  QDMI_OPERATION_PROPERTY_QUBITSNUM, sizeof(numQubits),
                  &numQubits, nullptr),
              QDMI_ERROR_NOTSUPPORTED);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                  session, operation, 0, nullptr, 0, nullptr,
                  QDMI_OPERATION_PROPERTY_PARAMETERSNUM, sizeof(numParameters),
                  &numParameters, nullptr),
              QDMI_ERROR_NOTSUPPORTED);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest, ListsFullyConnectedCalibratedGateSites) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::QPU,
                R"({
      "paradigm":{"qubitCount":3,"nativeGateSet":["cnot"],
        "connectivity":{"fullyConnected":true}},
      "action":{"braket.ir.openqasm.program":{"supportedOperations":["cnot"]}},
      "standardized":{"twoQubitProperties":{"0-2":{"twoQubitGateFidelity":[
        {"gateName":"cnot","fidelity":0.97,"direction":{"control":0,"target":2}}
      ]}}}
    })",
                properties),
            QDMI_SUCCESS);
  const auto architecture =
      installParsedArchitecture(session, std::move(properties));
  auto* const operation = architecture->operationsMap.at("cnot");
  size_t siteBytes = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, operation, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_SITES, 0, nullptr, &siteBytes),
            QDMI_SUCCESS);
  const auto& sites = architecture->sitesPtr;
  const std::array expected{
      sites[0], sites[1], sites[0], sites[2], sites[1], sites[0],
      sites[1], sites[2], sites[2], sites[0], sites[2], sites[1],
  };
  alignas(AMAZON_BRAKET_QDMI_Site) std::array<std::byte, sizeof(expected) + 1>
      buffer{};
  const auto placements = std::span{buffer}.subspan<1>();
  EXPECT_EQ(siteBytes, placements.size());
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, operation, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_SITES, placements.size(),
                placements.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_TRUE(
      std::ranges::equal(placements, std::as_bytes(std::span{expected})));
}

TEST_F(AmazonBraketQDMILocalJobTest,
       SupportedOperationHandlesRetainCalibrationQueries) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::QPU,
                std::string{amazon::braket::qdmi::test::IQM_GARNET},
                properties),
            QDMI_SUCCESS);
  const auto architecture =
      installParsedArchitecture(session, std::move(properties));

  bool fullyConnected = true;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_ISFULLYCONNECTED,
                sizeof(fullyConnected), &fullyConnected, nullptr),
            QDMI_SUCCESS);
  EXPECT_FALSE(fullyConnected);

  auto* const cz = architecture->operationsMap.at("cz");
  bool everywhere = true;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, cz, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_ISAPPLICABLEEVERYWHERE,
                sizeof(everywhere), &everywhere, nullptr),
            QDMI_SUCCESS);
  EXPECT_FALSE(everywhere);
  size_t siteBytes = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, cz, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_SITES, 0, nullptr, &siteBytes),
            QDMI_SUCCESS);
  EXPECT_EQ(siteBytes, 6 * sizeof(AMAZON_BRAKET_QDMI_Site));

  const std::array<AMAZON_BRAKET_QDMI_Site, 2> forwardSites{
      architecture->sitesMap.at("1"),
      architecture->sitesMap.at("2"),
  };
  double fidelity = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, cz, forwardSites.size(), forwardSites.data(), 0,
                nullptr, QDMI_OPERATION_PROPERTY_FIDELITY, sizeof(fidelity),
                &fidelity, nullptr),
            QDMI_SUCCESS);
  EXPECT_DOUBLE_EQ(fidelity, 0.987);

  for (const auto& [name, expected] :
       {std::pair{"prx", 0.999}, std::pair{"measure", 0.981}}) {
    auto* const operation = architecture->operationsMap.at(name);
    std::array<AMAZON_BRAKET_QDMI_Site, 3> sites{};
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                  session, operation, 0, nullptr, 0, nullptr,
                  QDMI_OPERATION_PROPERTY_SITES, sizeof(sites),
                  static_cast<void*>(sites.data()), &siteBytes),
              QDMI_SUCCESS);
    EXPECT_EQ(siteBytes, sizeof(sites));
    EXPECT_TRUE(std::ranges::equal(sites, architecture->sitesPtr));
    const auto query = [&](AMAZON_BRAKET_QDMI_Site site) {
      return AMAZON_BRAKET_QDMI_device_session_query_operation_property(
          session, operation, 1, &site, 0, nullptr,
          QDMI_OPERATION_PROPERTY_FIDELITY, sizeof(fidelity), &fidelity,
          nullptr);
    };
    ASSERT_EQ(query(forwardSites[0]), QDMI_SUCCESS);
    EXPECT_DOUBLE_EQ(fidelity, expected);
    EXPECT_EQ(query(forwardSites[1]), QDMI_ERROR_NOTSUPPORTED);
  }

  const double parameter = 0.0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, cz, 0, forwardSites.data(), 0, nullptr,
                QDMI_OPERATION_PROPERTY_NAME, 0, nullptr, nullptr),
            QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, cz, 0, nullptr, 0, &parameter,
                QDMI_OPERATION_PROPERTY_NAME, 0, nullptr, nullptr),
            QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, cz, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_FIDELITY, 0, nullptr, nullptr),
            QDMI_ERROR_NOTSUPPORTED);

  const std::array<AMAZON_BRAKET_QDMI_Site, 2> reverseSites{
      forwardSites[1],
      forwardSites[0],
  };
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, cz, reverseSites.size(), reverseSites.data(), 0,
                nullptr, QDMI_OPERATION_PROPERTY_FIDELITY, sizeof(fidelity),
                &fidelity, nullptr),
            QDMI_ERROR_NOTSUPPORTED);

  auto* const supportedOnly = architecture->operationsMap.at("h");
  size_t nameSize = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, supportedOnly, 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_NAME, 0, nullptr, &nameSize),
            QDMI_SUCCESS);
  EXPECT_EQ(nameSize, 2U);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       RawDevicePropertiesExposeSimulatorExecutableOperations) {
  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceName("SV1");
  result.SetProviderName("Amazon Web Services");
  result.SetDeviceType(Aws::Braket::Model::DeviceType::SIMULATOR);
  result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::ONLINE);
  result.SetDeviceCapabilities(
      std::string{amazon::braket::qdmi::test::SV1}.c_str());
  auto stub = std::make_unique<StubGetDeviceClient>(std::move(result));
  const auto* const stubPtr = stub.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  size_t standardSize = 0;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_query_device_property(
          session, QDMI_DEVICE_PROPERTY_OPERATIONS, 0, nullptr, &standardSize),
      QDMI_SUCCESS);
  size_t supportedSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, AMAZON_BRAKET_QDMI_DEVICE_PROPERTY_SUPPORTEDOPERATIONS,
                0, nullptr, &supportedSize),
            QDMI_SUCCESS);
  EXPECT_EQ(standardSize, supportedSize);

  std::vector<AMAZON_BRAKET_QDMI_Operation> standard(
      standardSize / sizeof(AMAZON_BRAKET_QDMI_Operation));
  std::vector<AMAZON_BRAKET_QDMI_Operation> supported(
      supportedSize / sizeof(AMAZON_BRAKET_QDMI_Operation));
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_OPERATIONS, standardSize,
                static_cast<void*>(standard.data()), nullptr),
            QDMI_SUCCESS);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, AMAZON_BRAKET_QDMI_DEVICE_PROPERTY_SUPPORTEDOPERATIONS,
                supportedSize, static_cast<void*>(supported.data()), nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(standard, supported);
  EXPECT_GE(stubPtr->calls(), 1U);
  EXPECT_EQ(stubPtr->requestedArn(),
            "arn:aws:braket:::device/quantum-simulator/amazon/sv1");
}

TEST_F(AmazonBraketQDMILocalJobTest,
       LocalDevicePropertiesDoNotFetchRemoteMetadata) {
  auto stub = std::make_unique<StubGetDeviceClient>(
      Aws::Braket::Model::GetDeviceResult{},
      Aws::Braket::BraketErrors::INTERNAL_FAILURE);
  const auto* const stubPtr = stub.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  for (const auto property : {
           QDMI_DEVICE_PROPERTY_VERSION,
           QDMI_DEVICE_PROPERTY_LIBRARYVERSION,
           QDMI_DEVICE_PROPERTY_DURATIONUNIT,
           QDMI_DEVICE_PROPERTY_DURATIONSCALEFACTOR,
           QDMI_DEVICE_PROPERTY_SUPPORTEDPROGRAMFORMATS,
       }) {
    size_t size = 0;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                  session, property, 0, nullptr, &size),
              QDMI_SUCCESS);
    const bool isVersion = property == QDMI_DEVICE_PROPERTY_VERSION ||
                           property == QDMI_DEVICE_PROPERTY_LIBRARYVERSION;
    EXPECT_GT(size, isVersion ? 1U : 0U);
    std::vector<char> value(size);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                  session, property, size, value.data(), nullptr),
              QDMI_SUCCESS);
  }
  for (const auto property :
       {QDMI_DEVICE_PROPERTY_CHILDDEVICES, QDMI_DEVICE_PROPERTY_CUSTOM5}) {
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                  session, property, 0, nullptr, nullptr),
              QDMI_ERROR_NOTSUPPORTED);
  }
  EXPECT_EQ(stubPtr->calls(), 0U);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_STATUS, 0, nullptr, nullptr),
            QDMI_ERROR_FATAL);
  EXPECT_EQ(stubPtr->calls(), 1U);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DevicePropertyPropagatesInitialGetDeviceFailure) {
  auto stub = std::make_unique<StubGetDeviceClient>(
      Aws::Braket::Model::GetDeviceResult{},
      Aws::Braket::BraketErrors::INTERNAL_FAILURE);
  const auto* const stubPtr = stub.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  size_t numQubits = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(numQubits),
                &numQubits, nullptr),
            QDMI_ERROR_FATAL);
  EXPECT_EQ(stubPtr->calls(), 1U);
}

TEST_F(AmazonBraketQDMILocalJobTest, QubitCountUsesExplicitTopologySites) {
  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceType(Aws::Braket::Model::DeviceType::QPU);
  result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::ONLINE);
  result.SetDeviceCapabilities(R"({
    "paradigm": {"qubitCount": 3, "nativeGateSet": ["cz"], "connectivity": {
      "fullyConnected": false, "connectivityGraph": {"1": ["3"]}}},
    "action": {"braket.ir.openqasm.program": {"supportedOperations": ["cz"]}}
  })");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubGetDeviceClient>(std::move(result)));

  size_t numQubits = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(numQubits),
                &numQubits, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(numQubits, 2U);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DevicePropertyPropagatesCachedStatusRefreshFailure) {
  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceName("SV1");
  result.SetProviderName("Amazon Web Services");
  result.SetDeviceType(Aws::Braket::Model::DeviceType::SIMULATOR);
  result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::ONLINE);
  result.SetDeviceCapabilities(
      std::string{amazon::braket::qdmi::test::SV1}.c_str());
  auto stub = std::make_unique<StubGetDeviceClient>(
      std::move(result), Aws::Braket::BraketErrors::INTERNAL_FAILURE, true);
  const auto* const stubPtr = stub.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  size_t numQubits = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(numQubits),
                &numQubits, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(numQubits, 4U);
  // A refresh holds the fetch lock for the entire network request.
  auto refresh =
      AMAZON_BRAKET_QDMI_Device_Session_TestAccess::holdFetchLock(session);
  auto cached = std::async(std::launch::async, [this, &numQubits] {
    return AMAZON_BRAKET_QDMI_device_session_query_device_property(
        session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(numQubits), &numQubits,
        nullptr);
  });
  EXPECT_EQ(cached.wait_for(std::chrono::seconds{5}),
            std::future_status::ready);
  refresh.unlock();
  EXPECT_EQ(cached.get(), QDMI_SUCCESS);
  EXPECT_EQ(stubPtr->calls(), 1U);
  QDMI_Device_Status status = QDMI_DEVICE_STATUS_OFFLINE;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_STATUS, sizeof(status), &status,
                nullptr),
            QDMI_ERROR_FATAL);
  EXPECT_EQ(stubPtr->calls(), 2U);
  size_t queueLength = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_QUEUELENGTH, sizeof(queueLength),
                &queueLength, nullptr),
            QDMI_ERROR_FATAL);
  EXPECT_EQ(stubPtr->calls(), 3U);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DevicePropertyPreservesGetDevicePermissionFailure) {
  auto stub = std::make_unique<StubGetDeviceClient>(
      Aws::Braket::Model::GetDeviceResult{},
      Aws::Braket::BraketErrors::ACCESS_DENIED);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  size_t numQubits = 0;
  testing::internal::CaptureStderr();
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(numQubits),
                &numQubits, nullptr),
            QDMI_ERROR_PERMISSIONDENIED);
  EXPECT_THAT(testing::internal::GetCapturedStderr(),
              testing::HasSubstr("Braket GetDevice failed (StubError): "
                                 "stubbed GetDevice failure"));
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DevicePropertyReportsUnnamedAwsFailureMessage) {
  auto stub = std::make_unique<StubGetDeviceClient>(
      Aws::Braket::Model::GetDeviceResult{},
      Aws::Braket::BraketErrors::INTERNAL_FAILURE, false, "",
      "Problem with the SSL CA cert");
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  size_t numQubits = 0;
  testing::internal::CaptureStderr();
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(numQubits),
                &numQubits, nullptr),
            QDMI_ERROR_FATAL);
  const auto diagnostic = testing::internal::GetCapturedStderr();
  EXPECT_THAT(diagnostic,
              testing::HasSubstr(
                  "Braket GetDevice failed: Problem with the SSL CA cert"));
  EXPECT_THAT(diagnostic, testing::Not(testing::HasSubstr("()")));
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DevicePropertyMapsMissingGetDeviceResource) {
  auto stub = std::make_unique<StubGetDeviceClient>(
      Aws::Braket::Model::GetDeviceResult{},
      Aws::Braket::BraketErrors::RESOURCE_NOT_FOUND);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  size_t numQubits = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(numQubits),
                &numQubits, nullptr),
            QDMI_ERROR_NOTFOUND);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DevicePropertyMapsInvalidGetDeviceRequest) {
  auto stub = std::make_unique<StubGetDeviceClient>(
      Aws::Braket::Model::GetDeviceResult{},
      Aws::Braket::BraketErrors::VALIDATION);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  size_t numQubits = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_QUBITSNUM, sizeof(numQubits),
                &numQubits, nullptr),
            QDMI_ERROR_INVALIDARGUMENT);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       StatusSnapshotDistinguishesMissingQueueFromZero) {
  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceType(Aws::Braket::Model::DeviceType::SIMULATOR);
  result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::PAUSED);
  result.SetDeviceCapabilities(
      std::string{amazon::braket::qdmi::test::SV1}.c_str());
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubGetDeviceClient>(std::move(result)));

  QDMI_Device_Status_Snapshot snapshot{};
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_STATUSSNAPSHOT, sizeof(snapshot),
                &snapshot, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(snapshot.has_status, 1);
  EXPECT_EQ(snapshot.status, QDMI_DEVICE_STATUS_BUSY);
  EXPECT_EQ(snapshot.has_queue_length, 0);
}

class DeviceStatusTest
    : public AmazonBraketQDMILocalJobTest,
      public testing::WithParamInterface<
          std::pair<Aws::Braket::Model::DeviceStatus, QDMI_Device_Status>> {};

TEST_P(DeviceStatusTest, QueriesNameAndRefreshesStatus) {
  const auto [braketStatus, expectedStatus] = GetParam();
  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceName("SV1");
  result.SetProviderName("Amazon Web Services");
  result.SetDeviceType(Aws::Braket::Model::DeviceType::SIMULATOR);
  result.SetDeviceStatus(braketStatus);
  result.SetDeviceCapabilities(
      std::string{amazon::braket::qdmi::test::SV1}.c_str());
  result.AddDeviceQueueInfo(
      Aws::Braket::Model::DeviceQueueInfo{}.WithQueueSize(">50"));
  result.AddDeviceQueueInfo(
      Aws::Braket::Model::DeviceQueueInfo{}.WithQueueSize("2"));
  auto stub = std::make_unique<StubGetDeviceClient>(std::move(result));
  const auto* const stubPtr = stub.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  QDMI_Device_Status_Snapshot snapshot{};
  const auto query = [&](size_t size, void* value, size_t* sizeRet) {
    return AMAZON_BRAKET_QDMI_device_session_query_device_property(
        session, QDMI_DEVICE_PROPERTY_STATUSSNAPSHOT, size, value, sizeRet);
  };
  size_t bytes = 0;
  ASSERT_EQ(query(0, nullptr, &bytes), QDMI_SUCCESS);
  ASSERT_EQ(bytes, sizeof(snapshot));
  EXPECT_EQ(query(bytes - 1, &snapshot, nullptr), QDMI_ERROR_INVALIDARGUMENT);
  EXPECT_EQ(stubPtr->calls(), 0U);
  ASSERT_EQ(query(bytes, &snapshot, nullptr), QDMI_SUCCESS);
  EXPECT_EQ(snapshot.has_status, 1);
  EXPECT_EQ(snapshot.status, expectedStatus);
  EXPECT_EQ(snapshot.has_queue_length, 1);
  EXPECT_EQ(snapshot.queue_length, 52U);
  EXPECT_EQ(stubPtr->calls(), 1U);

  size_t nameSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_NAME, 0, nullptr, &nameSize),
            QDMI_SUCCESS);
  EXPECT_EQ(nameSize, sizeof("SV1"));
  QDMI_Device_Status status = QDMI_DEVICE_STATUS_IDLE;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_STATUS, sizeof(status), &status,
                nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(status, expectedStatus);
  EXPECT_EQ(stubPtr->calls(), 2U);
}

INSTANTIATE_TEST_SUITE_P(
    Braket, DeviceStatusTest,
    testing::Values(std::pair{Aws::Braket::Model::DeviceStatus::PAUSED,
                              QDMI_DEVICE_STATUS_BUSY},
                    std::pair{Aws::Braket::Model::DeviceStatus::RETIRED,
                              QDMI_DEVICE_STATUS_OFFLINE},
                    std::pair{Aws::Braket::Model::DeviceStatus::OFFLINE,
                              QDMI_DEVICE_STATUS_MAINTENANCE}));

TEST_F(AmazonBraketQDMILocalJobTest,
       DevicePropertyQueriesTranslateClientExceptions) {
  constexpr std::array expectedStatuses{
      QDMI_ERROR_OUTOFMEM,
      QDMI_ERROR_INVALIDARGUMENT,
      QDMI_ERROR_FATAL,
  };
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<ThrowingGetDeviceClient>());

  for (size_t call = 0; call < expectedStatuses.size(); ++call) {
    SCOPED_TRACE(call);
    size_t nameSize = 0;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                  session, QDMI_DEVICE_PROPERTY_NAME, 0, nullptr, &nameSize),
              expectedStatuses[call]);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest,
       DurationMetadataScalesPublicCalibrationValues) {
  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceName("Garnet");
  result.SetProviderName("IQM");
  result.SetDeviceType(Aws::Braket::Model::DeviceType::QPU);
  result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::ONLINE);
  result.SetDeviceCapabilities(
      std::string{amazon::braket::qdmi::test::IQM_GARNET}.c_str());
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubGetDeviceClient>(std::move(result)));

  std::array<char, 3> unit{};
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_DURATIONUNIT, unit.size(),
                unit.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_STREQ(unit.data(), "us");

  double scaleFactor = 0.0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_DURATIONSCALEFACTOR,
                sizeof(scaleFactor), &scaleFactor, nullptr),
            QDMI_SUCCESS);
  EXPECT_DOUBLE_EQ(scaleFactor, 0.001);

  size_t sitesSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_SITES, 0, nullptr, &sitesSize),
            QDMI_SUCCESS);
  std::vector<AMAZON_BRAKET_QDMI_Site> sites(sitesSize /
                                             sizeof(AMAZON_BRAKET_QDMI_Site));
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_SITES, sitesSize,
                static_cast<void*>(sites.data()), nullptr),
            QDMI_SUCCESS);
  ASSERT_EQ(sites.size(), 3U);

  uint64_t t1 = 0;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_query_site_property(
          session, sites[0], QDMI_SITE_PROPERTY_T1, sizeof(t1), &t1, nullptr),
      QDMI_SUCCESS);
  EXPECT_EQ(t1, 40'000U);
  EXPECT_DOUBLE_EQ(static_cast<double>(t1) * scaleFactor, 40.0);

  uint64_t t2 = 0;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_query_site_property(
          session, sites[2], QDMI_SITE_PROPERTY_T2, sizeof(t2), &t2, nullptr),
      QDMI_SUCCESS);
  EXPECT_EQ(t2, 50'000U);
  EXPECT_DOUBLE_EQ(static_cast<double>(t2) * scaleFactor, 50.0);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       RawQpuPropertiesKeepNativeAndSupportedHandlesStable) {
  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceName("Garnet");
  result.SetProviderName("IQM");
  result.SetDeviceType(Aws::Braket::Model::DeviceType::QPU);
  result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::ONLINE);
  result.SetDeviceCapabilities(
      std::string{amazon::braket::qdmi::test::IQM_GARNET}.c_str());
  auto stub = std::make_unique<StubGetDeviceClient>(std::move(result));
  const auto* const stubPtr = stub.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  size_t nativeSize = 0;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_session_query_device_property(
          session, QDMI_DEVICE_PROPERTY_OPERATIONS, 0, nullptr, &nativeSize),
      QDMI_SUCCESS);
  std::vector<AMAZON_BRAKET_QDMI_Operation> native(
      nativeSize / sizeof(AMAZON_BRAKET_QDMI_Operation));
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, QDMI_DEVICE_PROPERTY_OPERATIONS, nativeSize,
                static_cast<void*>(native.data()), nullptr),
            QDMI_SUCCESS);

  size_t supportedSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, AMAZON_BRAKET_QDMI_DEVICE_PROPERTY_SUPPORTEDOPERATIONS,
                0, nullptr, &supportedSize),
            QDMI_SUCCESS);
  std::vector<AMAZON_BRAKET_QDMI_Operation> supported(
      supportedSize / sizeof(AMAZON_BRAKET_QDMI_Operation));
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_query_device_property(
                session, AMAZON_BRAKET_QDMI_DEVICE_PROPERTY_SUPPORTEDOPERATIONS,
                supportedSize, static_cast<void*>(supported.data()), nullptr),
            QDMI_SUCCESS);

  ASSERT_EQ(native.size(), 3U);
  ASSERT_EQ(supported.size(), 7U);
  EXPECT_EQ(native.front(), supported[2]); // Canonical CZ handle.
  size_t nameSize = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                session, supported.front(), 0, nullptr, 0, nullptr,
                QDMI_OPERATION_PROPERTY_NAME, 0, nullptr, &nameSize),
            QDMI_SUCCESS);
  EXPECT_EQ(nameSize, 2U); // "h" plus the null terminator.
  EXPECT_EQ(stubPtr->calls(), 1U);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       ConcurrentFirstQueriesPublishOneArchitecture) {
  Aws::Braket::Model::GetDeviceResult result;
  result.SetDeviceName("Garnet");
  result.SetProviderName("IQM");
  result.SetDeviceType(Aws::Braket::Model::DeviceType::QPU);
  result.SetDeviceStatus(Aws::Braket::Model::DeviceStatus::ONLINE);
  result.SetDeviceCapabilities(
      std::string{amazon::braket::qdmi::test::IQM_GARNET}.c_str());
  auto stub = std::make_unique<ConcurrentGetDeviceClient>(std::move(result));
  const auto* const stubPtr = stub.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(stub));

  const auto queryNative = [this] {
    std::array<AMAZON_BRAKET_QDMI_Operation, 3> operations{};
    const auto status = static_cast<QDMI_STATUS>(
        AMAZON_BRAKET_QDMI_device_session_query_device_property(
            session, QDMI_DEVICE_PROPERTY_OPERATIONS, sizeof(operations),
            static_cast<void*>(operations.data()), nullptr));
    return std::pair{status, operations};
  };

  auto first = std::async(std::launch::async, queryNative);
  ASSERT_TRUE(stubPtr->waitForFirstCall());
  auto second = std::async(std::launch::async, queryNative);
  const auto [firstStatus, firstOperations] = first.get();
  const auto [secondStatus, secondOperations] = second.get();

  ASSERT_EQ(firstStatus, QDMI_SUCCESS);
  ASSERT_EQ(secondStatus, QDMI_SUCCESS);
  ASSERT_EQ(firstOperations, secondOperations);
  for (auto* const operation : firstOperations) {
    size_t nameSize = 0;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_query_operation_property(
                  session, operation, 0, nullptr, 0, nullptr,
                  QDMI_OPERATION_PROPERTY_NAME, 0, nullptr, &nameSize),
              QDMI_SUCCESS);
    EXPECT_GT(nameSize, 1U);
  }
}

// =============================================================================
// AmazonBraketQDMILocalJobTest — job getResults() local error paths
// =============================================================================

// getResults() on a non-DONE job → BADSTATE.
TEST_F(AmazonBraketQDMILocalJobTest, JobGetResultsNotDone) {
  auto* const freshJob = createConfiguredJob(session);
  ASSERT_NE(freshJob, nullptr);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                freshJob, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
            QDMI_ERROR_BADSTATE);
  AMAZON_BRAKET_QDMI_device_job_free(freshJob);
}

class AmazonBraketQDMINativeJobTest : public AmazonBraketQDMILocalJobTest {
protected:
  void SetUp() override {
    ASSERT_NO_FATAL_FAILURE(AmazonBraketQDMILocalJobTest::SetUp());
    ParsedDeviceProperties properties;
    ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                  Aws::Braket::Model::DeviceType::QPU,
                  std::string{amazon::braket::qdmi::test::IQM_GARNET},
                  properties),
              QDMI_SUCCESS);
    const auto architecture =
        installParsedArchitecture(session, std::move(properties));
    architecture->deviceType = Aws::Braket::Model::DeviceType::QPU;
    architecture->programSetLimits =
        ProgramSetLimits{.maximumExecutables = 4, .maximumTotalShots = 1000};
  }
};

TEST_F(AmazonBraketQDMINativeJobTest, QueuedProgramSetLeavesFastPollingFree) {
  auto* job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  const std::array<const void*, 2> programs{
      BELL_STATE_PROGRAM,
      BELL_STATE_PROGRAM,
  };
  const std::array sizes{
      strlen(BELL_STATE_PROGRAM) + 1,
      strlen(BELL_STATE_PROGRAM) + 1,
  };
  ASSERT_EQ(job->setPrograms(QDMI_PROGRAM_FORMAT_QASM3, programs.size(),
                             sizes.data(), programs.data()),
            QDMI_SUCCESS);

  WaitState state;
  state.elapsed = std::chrono::seconds{3};
  auto functions = makeWaitFunctions(state);
  functions.checkStatus = [](void* context, QDMI_Job_Status* status,
                             std::chrono::steady_clock::time_point) {
    auto& clock = *static_cast<WaitState*>(context);
    constexpr std::array states{
        QDMI_JOB_STATUS_QUEUED,
        QDMI_JOB_STATUS_QUEUED,
        QDMI_JOB_STATUS_RUNNING,
        QDMI_JOB_STATUS_DONE,
    };
    *status = states.at(clock.checkCalls++);
    return QDMI_SUCCESS;
  };
  functions.waitForTurn = [](void* context,
                             std::chrono::steady_clock::time_point) {
    auto& clock = *static_cast<WaitState*>(context);
    EXPECT_EQ(clock.checkCalls, 3U);
    EXPECT_EQ(clock.slept, std::chrono::milliseconds{500});
    clock.elapsed += std::chrono::milliseconds{50};
  };
  EXPECT_EQ(AMAZON_BRAKET_QDMI_Device_Job_TestAccess::wait(job, 0, functions),
            QDMI_SUCCESS);
  EXPECT_EQ(state.slept, std::chrono::milliseconds{110});
  EXPECT_EQ(state.sleepCalls, 2U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMINativeJobTest, WrapsSingleAndBatchedNativePrograms) {
  std::ifstream fixture(std::string{QDMI_CORE_FIXTURES_DIR} +
                        "/core-native.qasm");
  ASSERT_TRUE(fixture);
  const std::string flat{std::istreambuf_iterator<char>(fixture), {}};
  constexpr auto* wrapped =
      "OPENQASM "
      "3;\nbit[2] c;\n#pragma braket verbatim\nbox {\n"
      "prx(1.0, 0.0) $1;\ncz $1, $2;\nbarrier $1, $2;\n}\n"
      "c[0] = measure $1;\nc[1] = measure $2;\n";
  constexpr auto* explicitVerbatim =
      "OPENQASM 3; bit[1] a;\nbit[1] b;\n#pragma braket verbatim\n"
      "box { prx(3.141592653589793, 0.0) $5; }\n"
      "a[0] = measure $1;\nb[0] = measure $5;\n";
  std::string withInclude{explicitVerbatim};
  withInclude.insert(0, "include /* standard library */ \"stdgates.inc\";\n");
  const auto* const reformatted =
      "OPENQASM /* version */ 3; bit [ 2 ] c; prx(1.0,\n0.0) $1; "
      "cz /* pair */ $1,$2; barrier $1,$2; c [0]=measure $1;c[1]=measure $2;";
  std::ifstream permutedFixture(std::string{QDMI_CORE_FIXTURES_DIR} +
                                "/core-permuted.qasm");
  ASSERT_TRUE(permutedFixture);
  const std::string permuted{std::istreambuf_iterator<char>(permutedFixture),
                             {}};
  for (const auto count : {1U, 2U, 3U, 4U}) {
    auto client = std::make_unique<StubBraketClient>(
        Aws::Braket::Model::GetQuantumTaskResult{}.WithStatus(
            Aws::Braket::Model::QuantumTaskStatus::FAILED));
    const auto* observed = client.get();
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                            std::move(client));
    auto* const job = createConfiguredJob(session);
    ASSERT_NE(job, nullptr);
    const std::array<const void*, 4> programs{
        flat.c_str(),
        withInclude.c_str(),
        reformatted,
        permuted.c_str(),
    };
    const std::array sizes{
        flat.size() + 1,
        withInclude.size() + 1,
        strlen(reformatted) + 1,
        permuted.size() + 1,
    };
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                  job, QDMI_PROGRAM_FORMAT_QASM3, count, sizes.data(),
                  programs.data()),
              QDMI_SUCCESS);
    constexpr auto* destination = "s3://results/tasks";
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                  job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                  strlen(destination) + 1, destination),
              QDMI_SUCCESS);
    ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
    const Aws::Utils::Json::JsonValue action(observed->action());
    ASSERT_TRUE(action.WasParseSuccessful());
    if (count == 1) {
      EXPECT_EQ(action.View().GetString("source"), wrapped);
    } else {
      const auto payloads = action.View().GetArray("programs");
      ASSERT_EQ(payloads.GetLength(), count);
      if (count >= 3) {
        EXPECT_NE(
            payloads[2].GetString("source").find("#pragma braket verbatim"),
            std::string::npos);
        EXPECT_NE(payloads[2].GetString("source").find("c[0] = measure $1;"),
                  std::string::npos);
      }
      if (count == 4) {
        EXPECT_EQ(payloads[3].GetString("source"),
                  "OPENQASM 3;\nbit[2] "
                  "c;\n#pragma braket verbatim\nbox {\n"
                  "prx(1.0, 0.0) $1;\ncz $1, $2;\n}\n"
                  "c[0] = measure $1;\nc[1] = measure $5;\n");
      }
      EXPECT_EQ(payloads[0].GetString("source"), wrapped);
      EXPECT_EQ(payloads[1].GetString("source"), explicitVerbatim);
    }
    EXPECT_EQ(observed->createCalls(), 1U);
    EXPECT_EQ(observed->deviceCalls(), 0U);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMINativeJobTest, AcceptsBraketSdkPrograms) {
  // Braket SDK Circuit.to_ir(OPENQASM), with physical qubit serialization.
  constexpr auto* physical =
      "OPENQASM 3.0;\nbit[2] b;\nprx(1.0, 0.0) $1;\ncz $1, $2;\n"
      "b[0] = measure $1;\nb[1] = measure $2;\n";
  // qiskit-braket-provider to_braket(...).to_ir(OPENQASM).
  constexpr auto* virtualProgram =
      "OPENQASM 3.0;\nbit[2] b;\nqubit[2] q;\nx q[0];\n"
      "b[0] = measure q[1];\nb[1] = measure q[0];\n";
  constexpr auto* qasm2 =
      "OPENQASM 2.0; qreg q[2]; creg b[2]; x q[0]; measure q -> b;";
  for (const auto* source : {physical, virtualProgram, qasm2}) {
    auto client = std::make_unique<StubBraketClient>(
        Aws::Braket::Model::GetQuantumTaskResult{}.WithStatus(
            Aws::Braket::Model::QuantumTaskStatus::FAILED));
    const auto* observed = client.get();
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                            std::move(client));
    auto* const job = createConfiguredJob(session);
    const void* program = source;
    const auto size = strlen(source) + 1;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                  job,
                  source == qasm2 ? QDMI_PROGRAM_FORMAT_QASM2
                                  : QDMI_PROGRAM_FORMAT_QASM3,
                  1, &size, &program),
              QDMI_SUCCESS);
    constexpr auto* destination = "s3://results/tasks";
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                  job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                  strlen(destination) + 1, destination),
              QDMI_SUCCESS);
    ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
    const Aws::Utils::Json::JsonValue action(observed->action());
    const auto submitted = action.View().GetString("source");
    if (source == physical) {
      EXPECT_EQ(submitted,
                "OPENQASM 3;\nbit[2] b;\n#pragma braket verbatim\nbox {\n"
                "prx(1.0, 0.0) $1;\ncz $1, $2;\n}\n"
                "b[0] = measure $1;\nb[1] = measure $2;\n");
    } else {
      EXPECT_EQ(submitted, source);
    }
    const Aws::Utils::Json::JsonValue result(
        source == physical
            ? R"({"measuredQubits":[2,1],"measurements":[[1,0]]})"
            : R"({"measuredQubits":[0,1],"measurements":[[1,0]]})");
    EXPECT_EQ(
        amazon::braket::qdmi::parseMeasurementResults(result.View(), submitted)
            .shots,
        source == qasm2 ? "01" : "10");
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMINativeJobTest, WrapsUppercaseIonQNativeCapabilities) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::QPU,
                std::string{amazon::braket::qdmi::test::IONQ_FORTE},
                properties),
            QDMI_SUCCESS);
  const auto architecture =
      installParsedArchitecture(session, std::move(properties));
  architecture->provider = "IonQ";
  architecture->deviceType = Aws::Braket::Model::DeviceType::QPU;
  architecture->supportPhysicalQubits = true;
  architecture->supportVerbatim = true;
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  constexpr auto* program = "OPENQASM 3;\nbit[2] c;\ngpi(0.2) $0;\n"
                            "gpi2(-0.3) $1;\nzz(0.4) $0, $1;\n"
                            "c[0] = measure $0;\nc[1] = measure $1;\n";
  auto* const job = createConfiguredJob(session);
  const void* source = program;
  const auto size = strlen(program) + 1;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, QDMI_PROGRAM_FORMAT_QASM3, 1, &size, &source),
            QDMI_SUCCESS);
  constexpr auto* destination = "s3://results/tasks";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                strlen(destination) + 1, destination),
            QDMI_SUCCESS);
  ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  const Aws::Utils::Json::JsonValue action(observed->action());
  EXPECT_EQ(action.View().GetString("source"),
            "OPENQASM 3;\nbit[2] c;\n"
            "#pragma braket verbatim\nbox {\ngpi(0.2) $0;\n"
            "gpi2(-0.3) $1;\nzz(0.4) $0, $1;\n}\n"
            "c[0] = measure $0;\nc[1] = measure $1;\n");
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMINativeJobTest, WrapsRefreshedNativeCapabilities) {
  struct Fixture {
    std::string_view name;
    std::string_view json;
    size_t siteCount;
    size_t firstSite;
    size_t lastSite;
    std::string_view firstCouplerSite;
    std::string_view secondCouplerSite;
    std::string_view gates;
    std::string_view readout;
  };
  const std::array fixtures{
      Fixture{
          .name = "IQM Emerald",
          .json = amazon::braket::qdmi::test::IQM_EMERALD_SNAPSHOT,
          .siteCount = 54,
          .firstSite = 1,
          .lastSite = 54,
          .firstCouplerSite = "53",
          .secondCouplerSite = "54",
          .gates = "prx(0.2, 0.3) $54;\ncz $53, $54;\n",
          .readout = "c[0] = measure $54;\nc[1] = measure $53;\n",
      },
      Fixture{
          .name = "IonQ Forte-1",
          .json = amazon::braket::qdmi::test::IONQ_FORTE_1_SNAPSHOT,
          .siteCount = 36,
          .firstSite = 0,
          .lastSite = 35,
          .firstCouplerSite = "0",
          .secondCouplerSite = "35",
          .gates = "gpi(0.2) $0;\ngpi2(-0.3) $35;\nzz(0.4) $0, $35;\n",
          .readout = "c[0] = measure $35;\nc[1] = measure $0;\n",
      },
      Fixture{
          .name = "Rigetti Cepheus-1-108Q",
          .json = amazon::braket::qdmi::test::RIGETTI_CEPHEUS_SNAPSHOT,
          .siteCount = 107,
          .firstSite = 0,
          .lastSite = 107,
          .firstCouplerSite = "106",
          .secondCouplerSite = "107",
          .gates = "rx(0.2) $106;\nrz(-0.3) $107;\ncz $106, $107;\n",
          .readout = "c[0] = measure $107;\nc[1] = measure $106;\n",
      },
  };
  for (const auto& fixture : fixtures) {
    SCOPED_TRACE(fixture.name);
    ParsedDeviceProperties properties;
    ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                  Aws::Braket::Model::DeviceType::QPU,
                  std::string{fixture.json}, properties),
              QDMI_SUCCESS);
    const auto architecture =
        installParsedArchitecture(session, std::move(properties));
    architecture->deviceType = Aws::Braket::Model::DeviceType::QPU;
    EXPECT_TRUE(architecture->supportPhysicalQubits);
    EXPECT_TRUE(architecture->supportVerbatim);
    EXPECT_EQ(architecture->sites.size(), fixture.siteCount);
    for (size_t id = fixture.firstSite; id <= fixture.lastSite; ++id) {
      const auto site = architecture->sitesMap.find(std::to_string(id));
      if (fixture.name == "Rigetti Cepheus-1-108Q" && id == 8) {
        EXPECT_EQ(site, architecture->sitesMap.end());
      } else {
        ASSERT_NE(site, architecture->sitesMap.end());
        EXPECT_EQ(site->second->id_, id);
      }
    }
    if (const auto& couplingMap = architecture->couplingMap) {
      const auto* first =
          architecture->sitesMap.at(std::string{fixture.firstCouplerSite});
      const auto* second =
          architecture->sitesMap.at(std::string{fixture.secondCouplerSite});
      bool found = false;
      for (size_t i = 0; i < couplingMap->size(); i += 2) {
        found |=
            couplingMap->at(i) == first && couplingMap->at(i + 1) == second;
      }
      EXPECT_TRUE(found);
    }
    auto client = std::make_unique<StubBraketClient>(
        Aws::Braket::Model::GetQuantumTaskResult{}.WithStatus(
            Aws::Braket::Model::QuantumTaskStatus::FAILED));
    const auto* observed = client.get();
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                            std::move(client));
    auto* const job = createConfiguredJob(session);
    const std::string program = "OPENQASM 3;\nbit[2] c;\n" +
                                std::string{fixture.gates} +
                                std::string{fixture.readout};
    const void* source = program.c_str();
    const auto size = program.size() + 1;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                  job, QDMI_PROGRAM_FORMAT_QASM3, 1, &size, &source),
              QDMI_SUCCESS);
    constexpr auto* destination = "s3://results/tasks";
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                  job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                  strlen(destination) + 1, destination),
              QDMI_SUCCESS);
    ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
    const Aws::Utils::Json::JsonValue action(observed->action());
    const std::string expected =
        "OPENQASM 3;\nbit[2] c;\n#pragma braket verbatim\nbox {\n" +
        std::string{fixture.gates} + "}\n" + std::string{fixture.readout};
    EXPECT_EQ(action.View().GetString("source"), expected);
    EXPECT_EQ(observed->deviceCalls(), 0U);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMINativeJobTest, OmitsBareGlobalPhaseForSimulator) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::SIMULATOR,
                std::string{amazon::braket::qdmi::test::SV1}, properties),
            QDMI_SUCCESS);
  installParsedArchitecture(session, std::move(properties));
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  std::ifstream fixture(std::string{QDMI_CORE_FIXTURES_DIR} +
                        "/core-sv1-phase.qasm");
  ASSERT_TRUE(fixture);
  const std::string program{std::istreambuf_iterator<char>(fixture), {}};
  auto* const job = createConfiguredJob(session);
  const void* source = program.c_str();
  const auto size = program.size() + 1;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, QDMI_PROGRAM_FORMAT_QASM3, 1, &size, &source),
            QDMI_SUCCESS);
  constexpr auto* destination = "s3://results/tasks";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                strlen(destination) + 1, destination),
            QDMI_SUCCESS);
  ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  const Aws::Utils::Json::JsonValue action(observed->action());
  const auto adapted = action.View().GetString("source");
  EXPECT_EQ(adapted.find("gphase"), std::string::npos);
  EXPECT_EQ(adapted.find('$'), std::string::npos);
  EXPECT_NE(adapted.find("qubit[4] q;"), std::string::npos);
  EXPECT_NE(adapted.find("cnot q[0], q[1];"), std::string::npos);
  EXPECT_NE(adapted.find("c[3] = measure q[3];"), std::string::npos);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMINativeJobTest, AdaptsPhysicalSubsetForSimulator) {
  ParsedDeviceProperties properties;
  ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                Aws::Braket::Model::DeviceType::QPU,
                std::string{amazon::braket::qdmi::test::IQM_GARNET},
                properties),
            QDMI_SUCCESS);
  const auto architecture =
      installParsedArchitecture(session, std::move(properties));
  architecture->deviceType = Aws::Braket::Model::DeviceType::SIMULATOR;
  architecture->supportPhysicalQubits = false;
  architecture->requiresAllQubitsMeasurement = true;
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{}
          .WithQuantumTaskArn(taskArn)
          .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
          .WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
          .WithShots(3)
          .WithOutputS3Bucket("results")
          .WithOutputS3Directory("tasks"));
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  constexpr auto* expectedSource =
      "OPENQASM 3;\nqubit[3] q;\nbit[1] "
      "c;\nprx(1.0, 0.0) q[0];\n"
      "cz q[0], q[1];\nc[0] = measure q[2];\nmeasure q[0];\nmeasure q[1];\n";
  Aws::Utils::Json::JsonValue result(
      R"({"measuredQubits":[0,1,2],"measurements":[[0,0,1],[1,0,0],[1,1,1]]})");
  result.WithObject("additionalMetadata",
                    Aws::Utils::Json::JsonValue{}.WithObject(
                        "action", Aws::Utils::Json::JsonValue{}.WithString(
                                      "source", expectedSource)));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::make_unique<StubS3Client>(StubS3Client::Configuration{
                   .resultJson = result.View().WriteCompact(),
               }));
  auto* const job = createConfiguredJob(session);
  std::ifstream fixture(std::string{QDMI_CORE_FIXTURES_DIR} +
                        "/core-partial.qasm");
  ASSERT_TRUE(fixture);
  const std::string program{std::istreambuf_iterator<char>(fixture), {}};
  const void* source = program.c_str();
  const auto size = program.size() + 1;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, QDMI_PROGRAM_FORMAT_QASM3, 1, &size, &source),
            QDMI_SUCCESS);
  constexpr auto* destination = "s3://results/tasks";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                strlen(destination) + 1, destination),
            QDMI_SUCCESS);
  ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  const Aws::Utils::Json::JsonValue action(observed->action());
  EXPECT_EQ(action.View().GetString("source"), expectedSource);
  AMAZON_BRAKET_QDMI_Device_Job reopened = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &reopened),
            QDMI_SUCCESS);
  for (auto* handle : {job, reopened}) {
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(handle, 0), QDMI_SUCCESS);
    std::array<char, 6> shots{};
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                  handle, 0, QDMI_JOB_RESULT_SHOTS, shots.size(), shots.data(),
                  nullptr),
              QDMI_SUCCESS);
    EXPECT_STREQ(shots.data(), "1,0,1");
  }
  AMAZON_BRAKET_QDMI_device_job_free(reopened);
  EXPECT_EQ(observed->deviceCalls(), 0U);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMINativeJobTest, RetainsClassicalSlotsWhenReopened) {
  constexpr auto* taskArn =
      "arn:aws:braket:us-east-1:123456789012:quantum-task/task-id";
  constexpr auto* program = "OPENQASM 3;\nbit[4] c;\nprx(1.0, 0.0) $5;\n"
                            "c[0] = measure $5;\nc[2] = measure $1;\n";
  constexpr auto* submitted =
      "OPENQASM 3;\nbit[4] c;\n#pragma braket verbatim\nbox {\n"
      "prx(1.0, 0.0) $5;\n}\nc[0] = measure $5;\nc[2] = measure $1;\n";
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{}
          .WithQuantumTaskArn(taskArn)
          .WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
          .WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
          .WithShots(2)
          .WithOutputS3Bucket("results")
          .WithOutputS3Directory("tasks"));
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  Aws::Utils::Json::JsonValue result(
      R"({"measuredQubits":[5,1],"measurements":[[1,0],[0,1]]})");
  result.WithObject("additionalMetadata",
                    Aws::Utils::Json::JsonValue{}.WithObject(
                        "action", Aws::Utils::Json::JsonValue{}.WithString(
                                      "source", submitted)));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session, std::make_unique<StubS3Client>(StubS3Client::Configuration{
                   .resultJson = result.View().WriteCompact(),
               }));
  auto* const job = createConfiguredJob(session);
  const void* source = program;
  const auto size = strlen(program) + 1;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, QDMI_PROGRAM_FORMAT_QASM3, 1, &size, &source),
            QDMI_SUCCESS);
  constexpr auto* destination = "s3://results/tasks";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                strlen(destination) + 1, destination),
            QDMI_SUCCESS);
  ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  const Aws::Utils::Json::JsonValue action(observed->action());
  EXPECT_EQ(action.View().GetString("source"), submitted);
  AMAZON_BRAKET_QDMI_Device_Job reopened = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, taskArn, &reopened),
            QDMI_SUCCESS);
  for (auto* handle : {job, reopened}) {
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(handle, 0), QDMI_SUCCESS);
    std::array<char, 10> shots{};
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                  handle, 0, QDMI_JOB_RESULT_SHOTS, shots.size(), shots.data(),
                  nullptr),
              QDMI_SUCCESS);
    EXPECT_STREQ(shots.data(), "0001,0100");
  }
  AMAZON_BRAKET_QDMI_device_job_free(reopened);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMINativeJobTest, HandlesHighLabelsAndEmptyReadout) {
  for (const bool simulator : {false, true}) {
    for (const bool constantOutputs : {false, true}) {
      SCOPED_TRACE(constantOutputs);
      ParsedDeviceProperties properties;
      ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                    Aws::Braket::Model::DeviceType::QPU,
                    std::string{amazon::braket::qdmi::test::IQM_GARNET},
                    properties),
                QDMI_SUCCESS);
      properties.sites.at(0)->id_ = 16;
      properties.sites.at(1)->id_ = 17;
      properties.sites.at(2)->id_ = 20;
      const auto architecture =
          installParsedArchitecture(session, std::move(properties));
      architecture->deviceType = simulator
                                     ? Aws::Braket::Model::DeviceType::SIMULATOR
                                     : Aws::Braket::Model::DeviceType::QPU;
      architecture->supportPhysicalQubits = !simulator;
      architecture->supportVerbatim = !simulator;
      architecture->requiresAllQubitsMeasurement = simulator;
      auto client = std::make_unique<StubBraketClient>(
          Aws::Braket::Model::GetQuantumTaskResult{}.WithStatus(
              Aws::Braket::Model::QuantumTaskStatus::FAILED));
      const auto* observed = client.get();
      AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
          session, std::move(client));
      const std::string classical =
          constantOutputs ? "bit[4] c;\nc = \"0000\";\n" : "";
      const std::string program =
          "OPENQASM 3;\n" + classical +
          (simulator ? "prx(1.0 /* $123 */, 0.0) $16;\ncz $16, $17;\n"
                     : "prx(1.0, 0.0) $20;\n");
      auto* const job = createConfiguredJob(session);
      const void* source = program.c_str();
      const auto size = program.size() + 1;
      ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                    job, QDMI_PROGRAM_FORMAT_QASM3, 1, &size, &source),
                QDMI_SUCCESS);
      constexpr auto* destination = "s3://results/tasks";
      ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                    job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                    strlen(destination) + 1, destination),
                QDMI_SUCCESS);
      ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
      const Aws::Utils::Json::JsonValue action(observed->action());
      const std::string expected =
          "OPENQASM 3;\n" + std::string{simulator ? "qubit[2] q;\n" : ""} +
          classical +
          (simulator
               ? "prx(1.0 /* $123 */, 0.0) q[0];\ncz q[0], q[1];\n"
                 "measure q[0];\nmeasure q[1];\n"
               : "#pragma braket verbatim\nbox {\nprx(1.0, 0.0) $20;\n}\n");
      EXPECT_EQ(action.View().GetString("source"), expected);
      AMAZON_BRAKET_QDMI_device_job_free(job);
    }
  }
}

class WireCapture {
  std::string path_ =
      testing::TempDir() + "braket-wire-" +
      std::to_string(
          std::chrono::steady_clock::now().time_since_epoch().count());
  ScopedEnvironment environment_{"QDMI_STUDY_WIRE_PROGRAMS", path_.c_str()};

public:
  ~WireCapture() { std::remove(path_.c_str()); }
  void check(const std::string& expected) const {
    std::ifstream input(path_);
    std::string line;
    ASSERT_TRUE(std::getline(input, line));
    EXPECT_EQ(line, expected);
    EXPECT_FALSE(std::getline(input, line));
  }
};

TEST_F(AmazonBraketQDMINativeJobTest, StudyRejectsUnwrappedProgramInBatch) {
  const WireCapture capture;
  const ScopedEnvironment strict("QDMI_STUDY_REQUIRE_VERBATIM", "1");
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  auto* const job = createConfiguredJob(session);
  constexpr auto* native =
      "OPENQASM 3; bit[1] c; prx(1.0, 0.0) $1; c[0] = measure $1;";
  constexpr auto* unsupported = "OPENQASM 3; h $1;";
  const std::array<const void*, 2> programs{native, unsupported};
  const std::array sizes{strlen(native) + 1, strlen(unsupported) + 1};
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, QDMI_PROGRAM_FORMAT_QASM3, programs.size(), sizes.data(),
                programs.data()),
            QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_submit(job), QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(observed->createCalls(), 0U);
  ASSERT_EQ(setProgram(job, native, sizes.front()), QDMI_SUCCESS);
  constexpr auto* destination = "s3://results/tasks";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                strlen(destination) + 1, destination),
            QDMI_SUCCESS);
  ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  const Aws::Utils::Json::JsonValue action(observed->action());
  EXPECT_EQ(action.View().GetString("source"),
            "OPENQASM 3;\nbit[1] c;\n#pragma braket verbatim\nbox {\n"
            "prx(1.0, 0.0) $1;\n}\nc[0] = measure $1;\n");
  capture.check(observed->action());
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMINativeJobTest, ForwardsOtherClientsWithoutWrapping) {
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  auto sts = std::make_unique<StubStsClient>();
  const auto* observedSts = sts.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setStsClient(session,
                                                             std::move(sts));
  constexpr auto* includes =
      "OPENQASM 3;\ninclude \"other.inc\";\nbit[1] c;\nc[0] = measure $1;\n";
  constexpr auto* commentedPragma =
      "/*\n#pragma braket verbatim\n*/\nOPENQASM 3;\nbit[1] c;\nh $1;\n"
      "c[0] = measure $1;\n";
  constexpr auto* overflowingSite =
      "OPENQASM 3;\nbit[1] c;\nprx(1.0, 0.0) $18446744073709551615;\n"
      "c[0] = measure $1;\n";
  constexpr auto* controlledPhase =
      "OPENQASM 3;\nbit[1] c;\nctrl @ gphase(1.0) $1;\n"
      "c[0] = measure $1;\n";
  for (const auto* program : {
           BELL_STATE_PROGRAM,
           "OPENQASM 2.0; qreg q[2]; creg b[2]; x q[0]; measure q -> b;",
           "OPENQASM 3; gate custom a { x a; } qubit[1] q; custom q[0];",
           commentedPragma,
           "OPENQASM3; bit[1] c; c[0] = measure $1;",
           "OPENQASM 3; bit[1] c; pr x(1,0) $1; c[0] = measure $1;",
           "OPENQASM 3;\n\"#pragma braket verbatim\"\n",
           "OPENQASM 3;\nbit[1] c;\nh $1;\nc[0] = measure $1;\n",
           controlledPhase,
           "OPENQASM 3;\nbit[1] c;\nmeasure $1;\nc[0] = measure $1;\n",
           "OPENQASM 3;\nbit[1] c;\nbarrier q[0];\nc[0] = measure $1;\n",
           "OPENQASM 3;\nbit[1] c;\nc[0] = measure $1;\nprx(1.0, 0.0) $1;\n",
           includes,
           overflowingSite,
           "OPENQASM 3;\nbit[1] c;\nc[0] = measure $18446744073709551615;\n",
           "OPENQASM 3;\nbit[1] c;\nif (true) { prx(1.0, 0.0) $1; }\n",
       }) {
    SCOPED_TRACE(program);
    auto* const job = createConfiguredJob(session);
    ASSERT_NE(job, nullptr);
    constexpr auto* valid = "OPENQASM 3;\nbit[1] c;\nc[0] = measure $1;\n";
    const std::array<const void*, 2> programs{valid, program};
    const std::array sizes{strlen(valid) + 1, strlen(program) + 1};
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                  job, QDMI_PROGRAM_FORMAT_QASM3, programs.size(), sizes.data(),
                  programs.data()),
              QDMI_SUCCESS);
    constexpr auto* destination = "s3://results/tasks";
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                  job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                  strlen(destination) + 1, destination),
              QDMI_SUCCESS);
    ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
    const Aws::Utils::Json::JsonValue action(observed->action());
    EXPECT_EQ(action.View().GetArray("programs")[1].GetString("source"),
              program);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
  EXPECT_GT(observed->createCalls(), 0U);
  EXPECT_EQ(observed->deviceCalls(), 0U);
  EXPECT_EQ(observedSts->calls(), 0U);
}

#if GTEST_HAS_DEATH_TEST
/// Drives the local job fixture by hand, so that tracing can be switched on
/// before the fixture makes its first device call.
class TracedLocalJobRun : public AmazonBraketQDMILocalJobTest {
  void TestBody() override {
    // Read the trace while it is still open: only flushed records are there.
    bool complete = true;
    const auto readEvents = [&complete] {
      std::vector<std::string> events;
      std::ifstream input(std::getenv("QDMI_STUDY_TRACE"));
      complete = true;
      for (std::string line; std::getline(input, line);) {
        const Aws::Utils::Json::JsonValue record(line);
        if (!record.WasParseSuccessful()) {
          complete = false;
          continue;
        }
        const auto row = record.View();
        const auto& event = events.emplace_back(row.GetString("event"));
        if (event == "submission_executor_delay") {
          EXPECT_EQ(row.GetInt64("end_ns") - row.GetInt64("start_ns"),
                    row.GetInt64("value"));
        } else if (event == "braket.GetQuantumTask") {
          EXPECT_EQ(row.GetString("status"), "COMPLETED");
          const auto source = row.GetObject("arguments");
          EXPECT_TRUE(source.ValueExists("prefetch"));
          EXPECT_EQ(source.GetInt64("wait"), 0);
        }
      }
      return events;
    };

    Aws::Braket::Model::GetQuantumTaskResult task;
    task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED);
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
        session, std::make_unique<StubBraketClient>(task));
    auto* const job = createConfiguredJob(session);
    ASSERT_NE(job, nullptr);
    constexpr auto* uri = "s3://results/tasks";
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                  job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                  strlen(uri) + 1, uri),
              QDMI_SUCCESS);
    ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
    // The submission thread flushes once it has completed the submission.
    auto events = readEvents();
    for (int attempt = 0;
         attempt < 500 && std::ranges::count(events, "accepted") == 0;
         ++attempt) {
      std::this_thread::sleep_for(std::chrono::milliseconds{10});
      events = readEvents();
    }
    EXPECT_EQ(std::ranges::count(events, "accepted"), 1);

    QDMI_Job_Status status{};
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_check(job, &status), QDMI_SUCCESS);
    // The driver's background poll may be the one that saw the terminal state.
    // It flushes when its own status request ends, a moment after this check,
    // and this check's own span then waits for the next flush.
    events = readEvents();
    for (int attempt = 0;
         attempt < 500 &&
         (!complete || std::ranges::count(events, "provider_timing") == 0);
         ++attempt) {
      std::this_thread::sleep_for(std::chrono::milliseconds{10});
      events = readEvents();
    }
    EXPECT_TRUE(complete);
    EXPECT_EQ(std::ranges::count(events, "submission_executor_delay"), 1);
    EXPECT_GE(std::ranges::count(events, "braket.GetQuantumTask"), 1);
    EXPECT_GE(std::ranges::count(events, "provider_timing"), 1);
  }

public:
  void run() {
    SetUp();
    if (!HasFatalFailure()) {
      TestBody();
    }
  }
};

TEST(StudyTraceDeathTest, KeepsAcceptedAndTerminalRecordsBeforeExit) {
  GTEST_FLAG_SET(death_test_style, "threadsafe");
  ASSERT_EXIT(
      {
        const auto path =
            testing::TempDir() + "braket-flush-" +
            std::to_string(
                std::chrono::steady_clock::now().time_since_epoch().count());
        const ScopedEnvironment trace("QDMI_STUDY_TRACE", path.c_str());
        TracedLocalJobRun traced;
        traced.run();
        static_cast<void>(std::remove(path.c_str()));
        std::_Exit(::testing::Test::HasFailure() ? 1 : 0);
      },
      ::testing::ExitedWithCode(0), "");
}
#endif

TEST_F(AmazonBraketQDMILocalJobTest, NewPollDefersQueuedProgramReads) {
  // Drive the worker queue one operation at a time without a timer or sleeps.
  struct ManualExecutor final : Aws::Utils::Threading::Executor {
    std::queue<std::function<void()>> pending;
    auto runNext() -> void {
      ASSERT_FALSE(pending.empty());
      const auto work = std::move(pending.front());
      pending.pop();
      work();
    }

  protected:
    auto SubmitToThread(std::function<void()>&& work) -> bool override {
      pending.push(std::move(work));
      return true;
    }
  };
  auto executor = std::make_unique<ManualExecutor>();
  auto* const worker = executor.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setResultExecutor(
      session, std::move(executor));
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::QUEUED)
      .WithShots(2)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("set")
      .WithActionMetadata(Aws::Braket::Model::ActionMetadata{}
                              .WithActionType("braket.ir.openqasm.program_set")
                              .WithProgramCount(2)
                              .WithExecutableCount(2));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(task));
  auto s3 = std::make_unique<StubS3Client>();
  s3->listedETags.emplace("set/programs/0/results.json", "initial");
  const auto* observed = s3.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session,
                                                            std::move(s3));
  AMAZON_BRAKET_QDMI_Device_Job first = nullptr;
  AMAZON_BRAKET_QDMI_Device_Job second = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "first", &first),
            QDMI_SUCCESS);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "second", &second),
            QDMI_SUCCESS);

  AMAZON_BRAKET_QDMI_Device_Job_TestAccess::startPrefetch(first);
  worker->runNext(); // The background poll sees QUEUED.

  task.SetStatus(Aws::Braket::Model::QuantumTaskStatus::RUNNING);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(task));
  QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_check(first, &status), QDMI_SUCCESS);
  ASSERT_EQ(status, QDMI_JOB_STATUS_RUNNING);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_check(first, &status), QDMI_SUCCESS);
  ASSERT_EQ(worker->pending.size(), 1U);
  worker->runNext(); // List and enqueue the first speculative read.

  AMAZON_BRAKET_QDMI_Device_Job_TestAccess::startPrefetch(second);
  worker->runNext(); // Yield to the other job's poll.
  EXPECT_EQ(observed->getObjectCalls(), 0U);
  worker->runNext();
  worker->runNext();
  EXPECT_EQ(observed->getObjectCalls(), 1U);

  AMAZON_BRAKET_QDMI_Device_Job_TestAccess::startPrefetch(first);
  worker->runNext(); // Rediscover the skipped object.
  worker->runNext();
  EXPECT_EQ(observed->getObjectCalls(), 2U);
  AMAZON_BRAKET_QDMI_device_job_free(first);
  AMAZON_BRAKET_QDMI_device_job_free(second);
}

TEST_F(AmazonBraketQDMILocalJobTest, EarlyProgramResultsRequireFinalETags) {
  const ScopedEnvironment environment(
      AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI, "s3://results/tasks");
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::RUNNING)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("set");
  auto client = std::make_unique<StubBraketClient>(task);
  client->enableProgramSets();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  auto s3 = std::make_unique<StubS3Client>();
  s3->setResult(
      "set/results.json",
      R"({"taskMetadata":{"programMetadata":[{"executables":[{}]},{"executables":[{}]}]},"programResults":["programs/0/results.json","programs/1/results.json"]})");
  for (const auto* key :
       {"set/programs/0/results.json", "set/programs/1/results.json"}) {
    s3->setResult(
        key,
        R"({"source":"program.json","executableResults":[{"inputsIndex":0,"measuredQubits":[0,1],"measurements":[[0,0],[1,1]]}]})");
  }
  s3->listedETags = {
      {"set/programs/0/results.json", "initial"},
      {"set/programs/1/results.json", "changed"},
  };
  const auto* observed = s3.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session,
                                                            std::move(s3));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  const std::array<const void*, 2> programs{
      BELL_STATE_PROGRAM,
      BELL_STATE_PROGRAM,
  };
  const std::array sizes{
      strlen(BELL_STATE_PROGRAM) + 1,
      strlen(BELL_STATE_PROGRAM) + 1,
  };
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, QDMI_PROGRAM_FORMAT_QASM3, programs.size(), sizes.data(),
                programs.data()),
            QDMI_SUCCESS);
  ASSERT_EQ(submitAndAwaitAcceptance(job), QDMI_SUCCESS);
  ASSERT_TRUE(observed->waitForGets(2));
  size_t size = 0;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, &size),
            QDMI_ERROR_BADSTATE);
  AMAZON_BRAKET_QDMI_Device_Job_TestAccess::finishPrefetch(job);
  for (size_t i = 0; i < programs.size(); ++i) {
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                  job, i, QDMI_JOB_RESULT_SHOTS, 0, nullptr, &size),
              QDMI_SUCCESS);
  }
  // Two early reads, the manifest and only the changed object.
  EXPECT_EQ(observed->getObjectCalls(), 4U);
  EXPECT_EQ(observed->getObjectKey(), "set/programs/1/results.json");
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest, ProgramSetsUseOneTaskAndOrderedResults) {
  const WireCapture capture;
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("tasks/set");
  auto client = std::make_unique<StubBraketClient>(task);
  client->enableProgramSets(1);
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  auto s3 = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .resultJson =
          R"({"taskMetadata":{"programMetadata":[{"executables":[{}]},{"executables":[{}]},{"executables":[{}]}]},"programResults":["first.json",{"source":"source.json","executableResults":["second.json"]},{"source":"third.json","executableResults":[{"inputsIndex":0,"measuredQubits":[0],"measurements":[[1]]}]}]})",
  });
  s3->setResult(
      "tasks/set/first.json",
      R"({"source":{"source":"OPENQASM 3;\nqubit[2] q;\nbit[1] c;\nc[0] = measure q[1];\nmeasure q[0];\n"},"executableResults":[{"inputsIndex":0,"measuredQubits":[1,0],"measurements":[[1,0]]}]})");
  s3->setResult(
      "tasks/set/second.json",
      R"({"inputsIndex":0,"measuredQubits":[1,0],"measurements":[[1,0]]})");
  s3->blockGets(2, 1);
  auto* observedS3 = s3.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session,
                                                            std::move(s3));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  const size_t shotsPerProgram = 1;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM,
                sizeof(shotsPerProgram), &shotsPerProgram),
            QDMI_SUCCESS);
  const QDMI_Program_Format format = QDMI_PROGRAM_FORMAT_QASM3;
  std::string firstProgram = BELL_STATE_PROGRAM;
  constexpr auto* secondProgram = "OPENQASM 3.0; qubit[2] q; bit[2] c; x q[1]; "
                                  "c[0] = measure q[1]; c[1] = measure q[0];";
  constexpr auto* thirdProgram = "OPENQASM 3; bit[2] c; c[1] = measure $3;";
  const std::array<const void*, 3> programs{
      firstProgram.c_str(),
      secondProgram,
      thirdProgram,
  };
  const std::array sizes{
      firstProgram.size() + 1,
      strlen(secondProgram) + 1,
      strlen(thirdProgram) + 1,
  };
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, format, programs.size(), sizes.data(), programs.data()),
            QDMI_SUCCESS);
  firstProgram.clear();
  size_t payloadSize = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_program(job, 1, 0, nullptr,
                                                      &payloadSize),
            QDMI_SUCCESS);
  EXPECT_EQ(payloadSize, sizes.at(1));
  std::vector<char> payload(payloadSize);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_program(job, 1, payload.size(),
                                                      payload.data(), nullptr),
            QDMI_SUCCESS);
  EXPECT_STREQ(payload.data(), secondProgram);
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_program(job, 3, 0, nullptr, nullptr),
      QDMI_ERROR_OUTOFRANGE);
  const auto* uri = "s3://results/tasks";
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
                strlen(uri) + 1, uri),
            QDMI_SUCCESS);
  const auto submitted = submitAndAwaitAcceptance(job);
  const bool overlapped = observedS3->waitForGets(3);
  observedS3->releaseGets();
  ASSERT_EQ(submitted, QDMI_SUCCESS);
  EXPECT_TRUE(overlapped);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_wait(job, 1), QDMI_SUCCESS);
  EXPECT_EQ(observed->createCalls(), 1U);
  EXPECT_EQ(observed->shots(), 3);
  const Aws::Utils::Json::JsonValue action(observed->action());
  ASSERT_TRUE(action.WasParseSuccessful());
  EXPECT_EQ(action.View().GetObject("braketSchemaHeader").GetString("name"),
            "braket.ir.openqasm.program_set");
  const auto payloads = action.View().GetArray("programs");
  ASSERT_EQ(payloads.GetLength(), 3U);
  EXPECT_EQ(payloads[0].GetString("source"), BELL_STATE_PROGRAM);
  EXPECT_EQ(payloads[1].GetString("source"), secondProgram);
  capture.check(observed->action());
  EXPECT_EQ(payloads[1].GetObject("braketSchemaHeader").GetString("name"),
            "braket.ir.openqasm.program");
  EXPECT_EQ(payloads[2].GetString("source"),
            "OPENQASM 3;\nqubit[1] q;\nbit[2] c;\nc[1] = measure q[0];\n");
  constexpr std::array expected{"1", "01", "10"};
  for (size_t i = 0; i < expected.size(); ++i) {
    QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_program_status(job, i, &status),
              QDMI_SUCCESS);
    EXPECT_EQ(status, QDMI_JOB_STATUS_DONE);
    std::array<char, 3> shots{};
    ASSERT_EQ(
        AMAZON_BRAKET_QDMI_device_job_get_results(
            job, i, QDMI_JOB_RESULT_SHOTS, shots.size(), shots.data(), nullptr),
        QDMI_SUCCESS);
    EXPECT_STREQ(shots.data(), expected[i]);
  }
  EXPECT_EQ(observedS3->getObjectCalls(), 3U);
  size_t unsupportedSize = 99;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_STATEVECTOR_DENSE, 0, nullptr,
                &unsupportedSize),
            QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(unsupportedSize, 0U);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 3, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
            QDMI_ERROR_OUTOFRANGE);
}

TEST_F(AmazonBraketQDMILocalJobTest, ProgramSetProbesAndReplacementAreAtomic) {
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  client->enableProgramSets();
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  const QDMI_Program_Format format = QDMI_PROGRAM_FORMAT_QASM3;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 2, nullptr,
                                                       nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 101,
                                                       nullptr, nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 11, nullptr,
                                                       nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  const QDMI_Program_Format qasm2 = QDMI_PROGRAM_FORMAT_QASM2;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, qasm2, 2, nullptr,
                                                       nullptr),
            QDMI_SUCCESS);
  constexpr std::array bad{'x', '\0', 'x', '\0'};
  const std::array<const void*, 2> programs{BELL_STATE_PROGRAM, bad.data()};
  const std::array sizes{strlen(BELL_STATE_PROGRAM) + 1, bad.size()};
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, format, programs.size(), sizes.data(), programs.data()),
            QDMI_ERROR_INVALIDARGUMENT);
  size_t count = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_PROGRAMSNUM, sizeof(count),
                &count, nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(count, 1U);
  const std::array<const void*, 2> validPrograms{
      BELL_STATE_PROGRAM,
      BELL_STATE_PROGRAM,
  };
  const std::array validSizes{
      strlen(BELL_STATE_PROGRAM) + 1,
      strlen(BELL_STATE_PROGRAM) + 1,
  };
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                job, format, validPrograms.size(), validSizes.data(),
                validPrograms.data()),
            QDMI_SUCCESS);
  std::array<QDMI_Job_Status, 2> statuses{};
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_program_status(job, 1, &statuses[1]),
      QDMI_ERROR_BADSTATE);
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_cancel(job), QDMI_SUCCESS);
  for (size_t i = 0; i < statuses.size(); ++i) {
    ASSERT_EQ(
        AMAZON_BRAKET_QDMI_device_job_get_program_status(job, i, &statuses[i]),
        QDMI_SUCCESS);
  }
  EXPECT_EQ(statuses,
            (std::array{QDMI_JOB_STATUS_CANCELED, QDMI_JOB_STATUS_CANCELED}));
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
            QDMI_ERROR_BADSTATE);
  EXPECT_EQ(observed->createCalls(), 0U);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       UnsupportedProgramSetsKeepSingleProgramSupport) {
  auto* const job = createConfiguredJob(session);
  ASSERT_NE(job, nullptr);
  const QDMI_Program_Format format = QDMI_PROGRAM_FORMAT_QASM3;
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 2, nullptr,
                                                       nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 1, nullptr,
                                                       nullptr),
            QDMI_SUCCESS);
  QDMI_Job_Status status{};
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_program_status(job, 0, &status),
            QDMI_ERROR_NOTSUPPORTED);
}

TEST_F(AmazonBraketQDMILocalJobTest, ShotsBeforeProgramsDecideProgramSets) {
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  client->enableProgramSets(10);
  const auto* observed = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  // Limits: 100 executables, 2 to 1000 total shots, 10 to 1000 shots each.
  struct Case {
    size_t shots;
    size_t count;
    int expected;
  };
  for (const auto [shots, count, expected] : {
           Case{.shots = 10, .count = 100, .expected = QDMI_SUCCESS},
           Case{.shots = 10, .count = 101, .expected = QDMI_ERROR_NOTSUPPORTED},
           Case{.shots = 500, .count = 2, .expected = QDMI_SUCCESS},
           Case{.shots = 501, .count = 2, .expected = QDMI_ERROR_NOTSUPPORTED},
           Case{.shots = 9, .count = 2, .expected = QDMI_ERROR_NOTSUPPORTED},
           Case{.shots = 9, .count = 1, .expected = QDMI_ERROR_NOTSUPPORTED},
           Case{.shots = 1000, .count = 1, .expected = QDMI_SUCCESS},
           Case{.shots = 1001, .count = 1, .expected = QDMI_ERROR_NOTSUPPORTED},
       }) {
    SCOPED_TRACE(testing::Message() << shots << " shots, " << count);
    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    ASSERT_EQ(
        AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job),
        QDMI_SUCCESS);
    ASSERT_EQ(
        AMAZON_BRAKET_QDMI_device_job_set_parameter(
            job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM, sizeof(shots), &shots),
        QDMI_SUCCESS);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                  job, QDMI_PROGRAM_FORMAT_QASM3, count, nullptr, nullptr),
              expected);
    const std::vector<const void*> programs(count, BELL_STATE_PROGRAM);
    const std::vector sizes(count, strlen(BELL_STATE_PROGRAM) + 1);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(
                  job, QDMI_PROGRAM_FORMAT_QASM3, count, sizes.data(),
                  programs.data()),
              expected);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
  EXPECT_EQ(observed->createCalls(), 0U);
}

TEST_F(AmazonBraketQDMILocalJobTest, SingleProgramsRespectShotsRange) {
  auto client = std::make_unique<StubBraketClient>(
      Aws::Braket::Model::GetQuantumTaskResult{});
  client->setShotsRange(0, 100000);
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(session,
                                                          std::move(client));
  const QDMI_Program_Format format = QDMI_PROGRAM_FORMAT_QASM3;
  for (const size_t shots : {size_t{0}, size_t{100000}}) {
    SCOPED_TRACE(shots);
    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    ASSERT_EQ(
        AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job),
        QDMI_SUCCESS);
    ASSERT_EQ(
        AMAZON_BRAKET_QDMI_device_job_set_parameter(
            job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM, sizeof(shots), &shots),
        QDMI_SUCCESS);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 1,
                                                         nullptr, nullptr),
              QDMI_SUCCESS);
    EXPECT_EQ(
        setProgram(job, BELL_STATE_PROGRAM, strlen(BELL_STATE_PROGRAM) + 1),
        QDMI_SUCCESS);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 2,
                                                         nullptr, nullptr),
              QDMI_ERROR_NOTSUPPORTED);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }

  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job),
            QDMI_SUCCESS);
  const size_t tooMany = 100001;
  ASSERT_EQ(
      AMAZON_BRAKET_QDMI_device_job_set_parameter(
          job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM, sizeof(tooMany), &tooMany),
      QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_set_programs(job, format, 1, nullptr,
                                                       nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  EXPECT_EQ(setProgram(job, BELL_STATE_PROGRAM, strlen(BELL_STATE_PROGRAM) + 1),
            QDMI_ERROR_NOTSUPPORTED);
  const size_t supported = 100;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_set_parameter(
                job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM, sizeof(supported),
                &supported),
            QDMI_SUCCESS);
  ASSERT_EQ(setProgram(job, BELL_STATE_PROGRAM, strlen(BELL_STATE_PROGRAM) + 1),
            QDMI_SUCCESS);
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_set_parameter(
          job, QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM, sizeof(tooMany), &tooMany),
      QDMI_ERROR_NOTSUPPORTED);
  size_t shots = 0;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                job, QDMI_DEVICE_JOB_PROPERTY_SHOTSNUM, sizeof(shots), &shots,
                nullptr),
            QDMI_SUCCESS);
  EXPECT_EQ(shots, supported);
  AMAZON_BRAKET_QDMI_device_job_free(job);
}

TEST_F(AmazonBraketQDMILocalJobTest,
       RetrievedProgramSetRetainsSuccessfulSiblings) {
  for (const auto readout : {1, 2, 3, 4, 5}) {
    SCOPED_TRACE(readout);
    ParsedDeviceProperties properties;
    ASSERT_EQ(GateModelCapabilityParser::parseProperties(
                  Aws::Braket::Model::DeviceType::QPU,
                  std::string{amazon::braket::qdmi::test::IQM_GARNET},
                  properties),
              QDMI_SUCCESS);
    properties.supportPhysicalQubits = true;
    installParsedArchitecture(session, std::move(properties));
    Aws::Braket::Model::GetQuantumTaskResult task;
    task.WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
        .WithStatus(Aws::Braket::Model::QuantumTaskStatus::FAILED)
        .WithShots(6)
        .WithOutputS3Bucket("results")
        .WithOutputS3Directory("tasks/set")
        .WithActionMetadata(
            Aws::Braket::Model::ActionMetadata{}
                .WithActionType("braket.ir.openqasm.program_set")
                .WithProgramCount(3)
                .WithExecutableCount(3));
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
        session, std::make_unique<StubBraketClient>(task));
    auto s3 = std::make_unique<StubS3Client>(StubS3Client::Configuration{
        .resultJson =
            R"({"s3Location":["results","tasks/set"],"taskMetadata":"metadata.json","programResults":["0/results.json",{},{}]})",
    });
    s3->setResult(
        "tasks/set/metadata.json",
        R"({"programMetadata":[{"executables":[{}]},{"executables":[{"failureReason":"compilation failed","retryable":false,"category":"COMPILATION"}]},{"executables":[{"status":"CANCELLED"}]}]})");
    s3->setResult(
        "tasks/set/0/results.json",
        readout == 3
            ? R"({"executableResults":["0.json"]})"
            : R"({"source":"source.json","executableResults":["0.json"]})");
    s3->setResult(
        "tasks/set/0/0.json",
        R"({"inputsIndex":0,"measuredQubits":[0,1],"measurements":[[0,1],[1,0]]})");
    if (readout == 2) {
      s3->setResult("tasks/set/0/source.json",
                    R"({"source":"OPENQASM 3;\nx $0;\n"})");
    } else if (readout == 4) {
      s3->setResult(
          "tasks/set/0/source.json",
          R"({"source":"OPENQASM 3;\nbit[1] c;\nc[0] = measure $1;\n"})");
    }
    if (readout == 5) {
      s3->setResult(
          "tasks/set/0/source.json",
          R"({"source":"OPENQASM 3;\nbit[4] c;\nc = \"0000\";\nx $0;\n"})");
    }
    if (readout < 2) {
      s3->setResult(
          "tasks/set/0/source.json",
          R"({"source":"OPENQASM 3;\nqubit[2] q;\nbit[1] c;\nc[0] = measure q[1];\nmeasure q[0];\n"})");
    }
    const auto* observed = s3.get();
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session,
                                                              std::move(s3));
    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                  session, "task-arn", &job),
              QDMI_SUCCESS);
    size_t shots = 0;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                  job, QDMI_DEVICE_JOB_PROPERTY_SHOTSNUM, sizeof(shots), &shots,
                  nullptr),
              QDMI_SUCCESS);
    EXPECT_EQ(shots, 2U);
    size_t count = 0;
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_query_property(
                  job, QDMI_DEVICE_JOB_PROPERTY_PROGRAMSNUM, sizeof(count),
                  &count, nullptr),
              QDMI_SUCCESS);
    EXPECT_EQ(count, 3U);
    EXPECT_EQ(
        AMAZON_BRAKET_QDMI_device_job_get_program(job, 1, 0, nullptr, nullptr),
        QDMI_ERROR_NOTSUPPORTED);
    std::array<QDMI_Job_Status, 3> statuses{};
    for (size_t i = 0; i < statuses.size(); ++i) {
      ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_program_status(job, i,
                                                                 &statuses[i]),
                QDMI_SUCCESS);
    }
    EXPECT_EQ(statuses,
              (std::array{QDMI_JOB_STATUS_DONE, QDMI_JOB_STATUS_FAILED,
                          QDMI_JOB_STATUS_CANCELED}));
    EXPECT_EQ(observed->getObjectCalls(), 2U);
    std::array<char, 10> samples{};
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                  job, 0, QDMI_JOB_RESULT_SHOTS, samples.size(), samples.data(),
                  nullptr),
              QDMI_SUCCESS);
    EXPECT_STREQ(samples.data(), readout == 2   ? ","
                                 : readout == 3 ? "10,01"
                                 : readout == 5 ? "0000,0000"
                                                : "1,0");
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                  job, 1, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
              QDMI_ERROR_BADSTATE);
    EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                  job, 2, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
              QDMI_ERROR_BADSTATE);
    EXPECT_EQ(observed->getObjectCalls(), readout == 3 ? 4U : 5U);
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest,
       CanceledProgramSetWithoutManifestReportsCanceledPrograms) {
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::CANCELLED)
      .WithShots(2)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("tasks/set")
      .WithActionMetadata(Aws::Braket::Model::ActionMetadata{}
                              .WithActionType("braket.ir.openqasm.program_set")
                              .WithProgramCount(2)
                              .WithExecutableCount(2));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(task));

  for (const auto& [error, expected] : {
           std::pair{Aws::S3::S3Errors::NO_SUCH_KEY, QDMI_SUCCESS},
           std::pair{Aws::S3::S3Errors::NO_SUCH_BUCKET, QDMI_ERROR_NOTFOUND},
           std::pair{Aws::S3::S3Errors::ACCESS_DENIED,
                     QDMI_ERROR_PERMISSIONDENIED},
       }) {
    SCOPED_TRACE(static_cast<int>(error));
    AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
        session, std::make_unique<StubS3Client>(
                     StubS3Client::Configuration{.getObjectError = error}));
    AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
    ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                  session, "task-arn", &job),
              QDMI_SUCCESS);
    for (size_t index = 0; index < 2; ++index) {
      QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
      EXPECT_EQ(
          AMAZON_BRAKET_QDMI_device_job_get_program_status(job, index, &status),
          expected);
      EXPECT_EQ(status, expected == QDMI_SUCCESS ? QDMI_JOB_STATUS_CANCELED
                                                 : QDMI_JOB_STATUS_CREATED);
    }
    AMAZON_BRAKET_QDMI_device_job_free(job);
  }
}

TEST_F(AmazonBraketQDMILocalJobTest,
       RetrievedProgramSetPrefetchesOnFirstResult) {
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::COMPLETED)
      .WithShots(4)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("set")
      .WithActionMetadata(Aws::Braket::Model::ActionMetadata{}
                              .WithActionType("braket.ir.openqasm.program_set")
                              .WithProgramCount(4)
                              .WithExecutableCount(4));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(task));
  auto client = std::make_unique<StubS3Client>(StubS3Client::Configuration{
      .resultJson =
          R"({"executableResults":[{"inputsIndex":0,"measuredQubits":[0],"measurements":[[1]]}]})",
  });
  client->setResult(
      "set/results.json",
      R"({"taskMetadata":{"programMetadata":[{"executables":[{}]},{"executables":[{}]},{"executables":[{}]},{"executables":[{}]}]},"programResults":["a","b","c","d"]})");
  auto* s3 = client.get();
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(session,
                                                            std::move(client));
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "task", &job),
            QDMI_SUCCESS);
  const auto read = [job](const size_t index) {
    return AMAZON_BRAKET_QDMI_device_job_get_results(
        job, index, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr);
  };
  QDMI_Job_Status status = QDMI_JOB_STATUS_CREATED;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_job_get_program_status(job, 0, &status),
            QDMI_SUCCESS);
  EXPECT_EQ(status, QDMI_JOB_STATUS_DONE);
  EXPECT_EQ(s3->getObjectCalls(), 1U);
  s3->blockGets(4, 1);
  auto first = std::async(std::launch::async, read, 0);
  const bool overlapped = s3->waitForGets(5);
  s3->releaseGets();
  EXPECT_TRUE(overlapped);
  EXPECT_EQ(first.get(), QDMI_SUCCESS);
  for (size_t i = 0; i < 4; ++i) {
    EXPECT_EQ(read(i), QDMI_SUCCESS);
  }
  AMAZON_BRAKET_QDMI_device_job_free(job);
  EXPECT_EQ(s3->getObjectCalls(), 5U);
}

TEST_F(AmazonBraketQDMILocalJobTest, ProgramSetMetadataErrorsRemainErrors) {
  Aws::Braket::Model::GetQuantumTaskResult task;
  task.WithDeviceArn("arn:aws:braket:::device/quantum-simulator/amazon/sv1")
      .WithStatus(Aws::Braket::Model::QuantumTaskStatus::FAILED)
      .WithShots(20)
      .WithOutputS3Bucket("results")
      .WithOutputS3Directory("tasks/set")
      .WithActionMetadata(Aws::Braket::Model::ActionMetadata{}
                              .WithActionType("braket.ir.openqasm.program_set")
                              .WithProgramCount(2)
                              .WithExecutableCount(2));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(task));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session,
      std::make_unique<StubS3Client>(StubS3Client::Configuration{
          .getObjectError = Aws::S3::S3Errors::SERVICE_UNAVAILABLE,
          .resultJson =
              R"({"taskMetadata":"metadata.json","programResults":[{},{}]})",
          .failingKey = "tasks/set/metadata.json",
      }));
  AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "task-arn", &job),
            QDMI_SUCCESS);
  std::array<QDMI_Job_Status, 2> statuses{
      QDMI_JOB_STATUS_RUNNING,
      QDMI_JOB_STATUS_RUNNING,
  };
  AMAZON_BRAKET_QDMI_Device_Job_TestAccess::setStatus(job,
                                                      QDMI_JOB_STATUS_RUNNING);
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_program_status(job, 0, statuses.data()),
      QDMI_ERROR_BADSTATE);
  AMAZON_BRAKET_QDMI_Device_Job_TestAccess::setStatus(job,
                                                      QDMI_JOB_STATUS_FAILED);
  EXPECT_EQ(
      AMAZON_BRAKET_QDMI_device_job_get_program_status(job, 0, statuses.data()),
      QDMI_ERROR_FATAL);
  EXPECT_EQ(statuses,
            (std::array{QDMI_JOB_STATUS_RUNNING, QDMI_JOB_STATUS_RUNNING}));
  AMAZON_BRAKET_QDMI_device_job_free(job);

  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setS3Client(
      session,
      std::make_unique<StubS3Client>(StubS3Client::Configuration{
          .resultJson =
              R"({"taskMetadata":{"programMetadata":[{"executables":[{}]},{"executables":[{}]}]},"programResults":[{"executableResults":[{"inputsIndex":0.5,"measuredQubits":[0],"measurements":[[1]]}]},{}]})",
      }));
  ASSERT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "malformed-task", &job),
            QDMI_SUCCESS);
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_job_get_results(
                job, 0, QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr),
            QDMI_ERROR_NOTSUPPORTED);
  AMAZON_BRAKET_QDMI_device_job_free(job);

  task.WithActionMetadata(Aws::Braket::Model::ActionMetadata{}
                              .WithActionType("braket.ir.openqasm.program_set")
                              .WithProgramCount(2)
                              .WithExecutableCount(4));
  AMAZON_BRAKET_QDMI_Device_Session_TestAccess::setClient(
      session, std::make_unique<StubBraketClient>(task));
  EXPECT_EQ(AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
                session, "foreign-task", &job),
            QDMI_ERROR_NOTSUPPORTED);
}

} // namespace
