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

/** @file
 * @brief QDMI device implementation for Amazon Braket
 *
 * This file implements the Quantum Device Management Interface (QDMI)
 * specification for Amazon Braket.
 *
 * QDMI Project: https://github.com/Munich-Quantum-Software-Stack/QDMI
 *
 * ============================================================================
 * Purpose: QDMI Adapter for Amazon Braket
 * ============================================================================
 *
 * This library submits OpenQASM programs through the Amazon Braket API.
 *
 * ============================================================================
 * QDMI to Amazon Braket Mapping
 * ============================================================================
 *
 * This implementation translates QDMI standard calls into Amazon Braket SDK
 * calls:
 *
 * QDMI Concept          | Amazon Braket Equivalent
 * ----------------------|--------------------------------------------------
 * Device                | BraketClient + GetDeviceRequest/Result
 * Session               | BraketClient instance with credentials
 *
 * Job                   | QuantumTask (one or more circuits)
 * Job Status            | QuantumTaskStatus (CREATED, QUEUED, RUNNING, etc.)
 * Job Submission        | BraketClient::CreateQuantumTask()
 * Job Cancellation      | BraketClient::CancelQuantumTask()
 *
 * Program               | Action field (OpenQASM string wrapped in JSON)
 * Shots                 | CreateQuantumTaskRequest::SetShots()
 *
 * Site (Qubit)          | Explicit topology or fully connected register
 * Operation (Gate)      | Parsed from action.braket.ir.openqasm.program
 * Coupling Map          | Explicit edges for devices with restricted
 * connectivity
 *
 */

#include "amazon-braket-qdmi-device/Device.hpp"

#include "amazon-braket-qdmi-device/DeviceParser.hpp"
#include "amazon-braket-qdmi-device/OpenQasm.hpp"
#include "amazon-braket-qdmi-device/Queue.hpp"
#include "amazon-braket-qdmi-device/Wait.hpp"
#include "amazon-braket-qdmi-device/constants.hpp"
#include "amazon_braket_qdmi/device.h"

#include "study_trace.hpp"

#include "aws/braket/BraketClient.h"
#include "aws/braket/BraketErrors.h"
#include "aws/braket/BraketServiceClientModel.h"
#include "aws/braket/model/Association.h"
#include "aws/braket/model/AssociationType.h"
#include "aws/braket/model/CancelQuantumTaskRequest.h"
#include "aws/braket/model/CreateQuantumTaskRequest.h"
#include "aws/braket/model/DeviceStatus.h"
#include "aws/braket/model/DeviceType.h"
#include "aws/braket/model/GetDeviceRequest.h"
#include "aws/braket/model/GetDeviceResult.h"
#include "aws/braket/model/GetQuantumTaskRequest.h"
#include "aws/braket/model/GetQuantumTaskResult.h"
#include "aws/braket/model/QuantumTaskAdditionalAttributeName.h"
#include "aws/braket/model/QuantumTaskStatus.h"
#include "aws/core/Aws.h"
#include "aws/core/auth/AWSCredentialsProviderChain.h"
#include "aws/core/client/AWSError.h"
#include "aws/core/client/ClientConfiguration.h"
#include "aws/core/client/CoreErrors.h"
#include "aws/core/config/EndpointResolver.h"
#include "aws/core/http/HttpRequest.h"
#include "aws/core/http/HttpResponse.h"
#include "aws/core/http/HttpTypes.h"
#include "aws/core/utils/ARN.h"
#include "aws/core/utils/Array.h"
#include "aws/core/utils/StringUtils.h"
#include "aws/core/utils/json/JsonSerializer.h"
#include "aws/core/utils/logging/LogLevel.h"
#include "aws/core/utils/memory/stl/AWSAllocator.h"
#include "aws/core/utils/memory/stl/AWSString.h"
#include "aws/core/utils/threading/PooledThreadExecutor.h"
#include "aws/s3/S3Client.h"
#include "aws/s3/S3ClientConfiguration.h"
#include "aws/s3/S3Errors.h"
#include "aws/s3/S3ServiceClientModel.h"
#include "aws/s3/model/BucketLocationConstraint.h"
#include "aws/s3/model/CreateBucketConfiguration.h"
#include "aws/s3/model/CreateBucketRequest.h"
#include "aws/s3/model/GetObjectRequest.h"
#include "aws/s3/model/ListObjectsV2Request.h"
#include "aws/sts/STSClient.h"
#include "aws/sts/STSServiceClientModel.h"
#include "aws/sts/model/GetCallerIdentityRequest.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <new>
#include <numbers>
#include <optional>
#include <set>
#include <shared_mutex>
#include <span>
#include <stdexcept>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

// NOLINTBEGIN(bugprone-macro-parentheses)
#define ADD_SINGLE_VALUE_PROPERTY(prop_name, prop_type, prop_value, prop,      \
                                  size, value, size_ret)                       \
  {                                                                            \
    if ((prop) == (prop_name)) {                                               \
      if ((value) != nullptr) {                                                \
        if ((size) < sizeof(prop_type)) {                                      \
          return QDMI_ERROR_INVALIDARGUMENT;                                   \
        }                                                                      \
        *static_cast<prop_type*>((value)) = (prop_value);                      \
      }                                                                        \
      if ((size_ret) != nullptr) {                                             \
        *(size_ret) = sizeof(prop_type);                                       \
      }                                                                        \
      return QDMI_SUCCESS;                                                     \
    }                                                                          \
  }

#define ADD_STRING_PROPERTY(prop_name, prop_value, prop, size, value,          \
                            size_ret)                                          \
  {                                                                            \
    if ((prop) == (prop_name)) {                                               \
      const size_t len = strlen((prop_value));                                 \
      if ((value) != nullptr) {                                                \
        if ((size) < len + 1) {                                                \
          return QDMI_ERROR_INVALIDARGUMENT;                                   \
        }                                                                      \
        memcpy(value, (prop_value), len);                                      \
        static_cast<char*>(value)[len] = '\0';                                 \
      }                                                                        \
      if ((size_ret) != nullptr) {                                             \
        *(size_ret) = len + 1;                                                 \
      }                                                                        \
      return QDMI_SUCCESS;                                                     \
    }                                                                          \
  }

#define ADD_LIST_PROPERTY(prop_name, prop_type, prop_values, prop, size,       \
                          value, size_ret)                                     \
  {                                                                            \
    if ((prop) == (prop_name)) {                                               \
      if ((value) != nullptr) {                                                \
        if ((size) < ((prop_values)).size() * sizeof(prop_type)) {             \
          return QDMI_ERROR_INVALIDARGUMENT;                                   \
        }                                                                      \
        if (!(prop_values).empty()) {                                          \
          memcpy(value, static_cast<const void*>((prop_values).data()),        \
                 (prop_values).size() * sizeof(prop_type));                    \
        }                                                                      \
      }                                                                        \
      if ((size_ret) != nullptr) {                                             \
        *(size_ret) = ((prop_values)).size() * sizeof(prop_type);              \
      }                                                                        \
      return QDMI_SUCCESS;                                                     \
    }                                                                          \
  }

// NOLINTEND(bugprone-macro-parentheses)

namespace {
template <class T>
auto writeJobData(const std::span<T> values, const size_t size, void* data,
                  size_t* sizeRet) -> QDMI_STATUS {
  if (data != nullptr) {
    if (size < values.size_bytes()) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    if (!values.empty()) {
      std::memcpy(data, values.data(), values.size_bytes());
    }
  }
  if (sizeRet != nullptr) {
    *sizeRet = values.size_bytes();
  }
  return QDMI_SUCCESS;
}

auto writeCompleteSitePairs(std::span<const AMAZON_BRAKET_QDMI_Site> sites,
                            size_t size, void* value, size_t* sizeRet)
    -> QDMI_STATUS {
  const auto count = sites.size();
  constexpr auto pairBytes = 2 * sizeof(AMAZON_BRAKET_QDMI_Site);
  if (count > 1 &&
      count > std::numeric_limits<size_t>::max() / pairBytes / (count - 1)) {
    return QDMI_ERROR_NOTSUPPORTED;
  }
  const auto bytes = count < 2 ? 0 : count * (count - 1) * pairBytes;
  if (value != nullptr) {
    if (size < bytes) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    auto* out = static_cast<std::byte*>(value);
    for (auto* first : sites) {
      for (auto* second : sites) {
        if (first != second) {
          const std::array pair{first, second};
          memcpy(out, static_cast<const void*>(pair.data()), pairBytes);
          out += pairBytes;
        }
      }
    }
  }
  if (sizeRet != nullptr) {
    *sizeRet = bytes;
  }
  return QDMI_SUCCESS;
}

constexpr std::array SUPPORTED_PROGRAM_FORMATS = {
    QDMI_PROGRAM_FORMAT_QASM3,
    QDMI_PROGRAM_FORMAT_QASM2,
};

struct UtcTimeOfWeek {
  int dayOfWeek = 0; // 0 = Sunday, 1 = Monday, ..., 6 = Saturday
  int secondOfDay = 0;
};

/**
 * @brief Threshold for considering an ONLINE device as BUSY.
 *
 * If the total number of queued quantum tasks across all queue entries
 * is >= this value, the device is reported as QDMI_DEVICE_STATUS_BUSY.
 * Below this value (within an execution window) the device is reported as
 * QDMI_DEVICE_STATUS_IDLE.
 */
constexpr int QUEUE_BUSY_THRESHOLD = 5;

auto stripStandardInclude(std::string_view source) -> std::string {
  amazon::braket::qdmi::detail::OpenQasmTokens tokens(source);
  std::string result;
  size_t copied = 0;
  try {
    for (auto token = tokens.next(); !token.empty(); token = tokens.next()) {
      if (token != "include") {
        continue;
      }
      const auto start = static_cast<size_t>(token.data() - source.data());
      if (tokens.next() != "\"stdgates.inc\"") {
        continue;
      }
      tokens.expect(";");
      result.append(source.substr(copied, start - copied));
      copied = source.size() - tokens.remaining().size();
      if (copied < source.size() && source[copied] == '\n') {
        ++copied;
      }
    }
  } catch (const std::runtime_error&) {
    return std::string{source};
  }
  result.append(source.substr(copied));
  return result;
}

struct NativeProgram {
  std::string gates;
  size_t bits = 0;
  std::string classical;
  std::string initialization;
  std::vector<std::pair<size_t, size_t>> measured;
  std::set<size_t> sites;
};

// Adapt flat native physical programs; forward other OpenQASM constructs to
// AWS.
auto nativeProgram(std::string_view source,
                   const amazon::braket::qdmi::DeviceArchitecture& architecture)
    -> std::optional<NativeProgram> {
  using amazon::braket::qdmi::detail::OpenQasmTokens;
  OpenQasmTokens tokens(source);
  NativeProgram program;
  const auto hasSite = [&](size_t site) {
    return std::ranges::any_of(architecture.sitesPtr, [&](const auto* entry) {
      return entry->id_ == site;
    });
  };
  try {
    tokens.expect("OPENQASM");
    tokens.expect("3");
    auto token = tokens.next();
    if (token == ".") {
      tokens.number();
      token = tokens.next();
    }
    if (token != ";") {
      return std::nullopt;
    }
    for (token = tokens.next(); !token.empty(); token = tokens.next()) {
      if (token == "include") {
        tokens.expect("\"stdgates.inc\"");
        tokens.expect(";");
        continue;
      }
      if (token == "bit" && program.classical.empty() &&
          program.gates.empty()) {
        tokens.expect("[");
        program.bits = tokens.number();
        tokens.expect("]");
        program.classical = tokens.next();
        tokens.expect(";");
        if (program.bits == 0 || program.classical.empty()) {
          return std::nullopt;
        }
        continue;
      }
      if (token == program.classical) {
        token = tokens.next();
        if (token == "=") {
          const auto value = tokens.next();
          if (!program.gates.empty() || !program.measured.empty() ||
              value.size() != program.bits + 2 || !value.starts_with('"') ||
              !value.ends_with('"') ||
              !std::ranges::all_of(
                  value.substr(1, value.size() - 2),
                  [](char bit) { return bit == '0' || bit == '1'; })) {
            return std::nullopt;
          }
          program.initialization =
              program.classical + " = " + std::string{value} + ";\n";
        } else {
          if (token != "[") {
            return std::nullopt;
          }
          const auto slot = tokens.number();
          tokens.expect("]");
          tokens.expect("=");
          tokens.expect("measure");
          tokens.expect("$");
          const auto site = tokens.number();
          if (slot >= program.bits || !hasSite(site)) {
            return std::nullopt;
          }
          program.measured.emplace_back(slot, site);
          program.sites.insert(site);
        }
        tokens.expect(";");
        continue;
      }
      if (!program.measured.empty()) {
        return std::nullopt;
      }
      const auto name = token;
      std::string gate{name};
      token = tokens.next();
      if (token == "(") {
        const auto parameters = tokens.remaining();
        size_t depth = 1;
        while (depth != 0) {
          token = tokens.next();
          if (token.empty() || token == "$") {
            return std::nullopt;
          }
          if (token == "(") {
            ++depth;
          } else if (token == ")") {
            --depth;
          }
        }
        gate += '(';
        gate +=
            parameters.substr(0, parameters.size() - tokens.remaining().size());
        token = tokens.next();
      }
      if (name == "gphase" && gate.size() > name.size() && token == ";") {
        continue; // Sampling probabilities do not depend on global phase.
      }
      if (name == "measure" || name == "reset") {
        return std::nullopt;
      }
      if (name != "barrier" && !std::ranges::any_of(architecture.operationsPtr,
                                                    [&](const auto* operation) {
                                                      return operation->name_ ==
                                                             name;
                                                    })) {
        return std::nullopt;
      }
      bool first = true;
      do {
        if (token != "$") {
          return std::nullopt;
        }
        const auto site = tokens.number();
        if (!hasSite(site)) {
          return std::nullopt;
        }
        program.sites.insert(site);
        gate += first ? " $" : ", $";
        gate += std::to_string(site);
        first = false;
        token = tokens.next();
        if (token == ",") {
          token = tokens.next();
        } else if (token != ";") {
          return std::nullopt;
        }
      } while (token != ";");
      program.gates += gate + ";\n";
    }
  } catch (const std::runtime_error&) {
    return std::nullopt;
  }
  return program;
}

auto adaptProgram(const std::string& source,
                  const amazon::braket::qdmi::DeviceArchitecture& architecture,
                  AMAZON_BRAKET_QDMI_Device_Job job, size_t programIndex,
                  bool requireVerbatim) -> std::optional<std::string> {
  braket_study_trace::Span parseTrace{
      "parse_input_circuit", job->getSession(), job,
      static_cast<std::ptrdiff_t>(programIndex)};
  auto native = nativeProgram(source, architecture);
  parseTrace.finish();
  const bool verbatim =
      architecture.deviceType == Aws::Braket::Model::DeviceType::QPU &&
      architecture.supportPhysicalQubits && architecture.supportVerbatim;
  if (requireVerbatim && (!verbatim || !native)) {
    return std::nullopt;
  }
  if (!native) {
    return stripStandardInclude(source);
  }
  const bool virtualSites = !architecture.supportPhysicalQubits;
  std::map<size_t, size_t> indices;
  if (virtualSites) {
    for (const auto site : native->sites) {
      indices.emplace(site, indices.size());
    }
  }
  std::string prefix = "OPENQASM 3;\n";
  if (virtualSites && !indices.empty()) {
    prefix += "qubit[" + std::to_string(indices.size()) + "] q;\n";
    std::string gates;
    const std::string_view original = native->gates;
    amazon::braket::qdmi::detail::OpenQasmTokens tokens(original);
    size_t copied = 0;
    for (auto token = tokens.next(); !token.empty(); token = tokens.next()) {
      if (token != "$") {
        continue;
      }
      const auto start = static_cast<size_t>(token.data() - original.data());
      const auto site = tokens.number();
      gates.append(original.substr(copied, start - copied));
      gates += "q[" + std::to_string(indices.at(site)) + "]";
      copied = original.size() - tokens.remaining().size();
    }
    gates.append(original.substr(copied));
    native->gates = std::move(gates);
  }
  if (native->bits != 0) {
    prefix += "bit[" + std::to_string(native->bits) + "] " + native->classical +
              ";\n";
    prefix += native->initialization;
  }
  if (verbatim) {
    prefix += "#pragma braket verbatim\nbox {\n" + native->gates + "}\n";
  } else {
    prefix += native->gates;
  }
  const auto reference = [&](size_t site) {
    return virtualSites ? "q[" + std::to_string(indices.at(site)) + "]"
                        : "$" + std::to_string(site);
  };
  for (const auto& [slot, site] : native->measured) {
    prefix += native->classical + "[" + std::to_string(slot) + "] = measure " +
              reference(site) + ";\n";
  }
  if (architecture.requiresAllQubitsMeasurement) {
    std::set<size_t> measuredSites;
    for (const auto& [slot, site] : native->measured) {
      measuredSites.insert(site);
    }
    for (const auto site : native->sites) {
      if (!measuredSites.contains(site)) {
        prefix += "measure " + reference(site) + ";\n";
      }
    }
  }
  return prefix;
}

} // anonymous namespace

namespace {

/**
 * @brief Compute total queue length from a Braket GetDevice result.
 *
 * Sums the `queueSize` field across all entries in `deviceQueueInfo`.
 * AWS returns queue sizes as strings (e.g. "12" or ">50"). A lower bound is
 * represented by its numeric component. If any value cannot be interpreted
 * reliably, no queue length is returned.
 *
 * @param result Result of a successful BraketClient::GetDevice() call
 * @return Total queue length (>= 0)
 */
auto getTotalQueueLength(const Aws::Braket::Model::GetDeviceResult& result)
    -> std::optional<size_t> {
  size_t totalLength = 0;
  for (const auto& queueItem : result.GetDeviceQueueInfo()) {
    const auto length =
        amazon::braket::qdmi::detail::parseQueueValue(queueItem.GetQueueSize());
    if (!length.has_value() ||
        *length > std::numeric_limits<size_t>::max() - totalLength) {
      return std::nullopt;
    }
    totalLength += *length;
  }
  return totalLength;
}

auto parseExecutionWindowTime(const std::string& timeStr, int& secondsOfDay)
    -> bool {
  if (timeStr.size() != 5 && timeStr.size() != 8) {
    return false;
  }
  if (timeStr[2] != ':' || (timeStr.size() == 8 && timeStr[5] != ':')) {
    return false;
  }

  try {
    const int hours = std::stoi(timeStr.substr(0, 2));
    const int minutes = std::stoi(timeStr.substr(3, 2));
    const int seconds =
        timeStr.size() == 8 ? std::stoi(timeStr.substr(6, 2)) : 0;
    if (hours < 0 || hours > 23 || minutes < 0 || minutes > 59 || seconds < 0 ||
        seconds > 59) {
      return false;
    }
    secondsOfDay = (hours * 60 * 60) + (minutes * 60) + seconds;
  } catch (...) {
    return false;
  }
  return true;
}

auto executionDayMatches(const std::string& executionDay, const int dayOfWeek)
    -> bool {
  if (executionDay == "Everyday") {
    return true;
  }
  if (executionDay == "Weekdays") {
    return dayOfWeek >= 1 && dayOfWeek <= 5;
  }
  if (executionDay == "Weekend") {
    return dayOfWeek == 0 || dayOfWeek == 6;
  }
  static const std::array<const char*, 7> DAY_NAMES = {
      "Sunday",   "Monday", "Tuesday",  "Wednesday",
      "Thursday", "Friday", "Saturday",
  };
  if (dayOfWeek < 0) {
    return false;
  }
  const auto dayIndex = static_cast<size_t>(dayOfWeek);
  return dayIndex < DAY_NAMES.size() && executionDay == DAY_NAMES[dayIndex];
}

auto getCurrentUtcTimeOfWeek() -> UtcTimeOfWeek {
  const auto now = std::chrono::system_clock::now();
  const std::time_t nowTime = std::chrono::system_clock::to_time_t(now);
  std::tm utcTime{};
#ifdef _WIN32
  gmtime_s(&utcTime, &nowTime);
#else
  gmtime_r(&nowTime, &utcTime);
#endif
  return {
      .dayOfWeek = utcTime.tm_wday,
      .secondOfDay =
          (utcTime.tm_hour * 60 * 60) + (utcTime.tm_min * 60) + utcTime.tm_sec,
  };
}

auto isTimeInExecutionWindow(const std::string& executionDay,
                             const int windowStart, const int windowEnd,
                             const UtcTimeOfWeek& time) -> bool {
  if (windowStart == windowEnd) {
    // Braket execution windows with equal start/end times are interpreted
    // as an all-day window for the matching executionDay
    return executionDayMatches(executionDay, time.dayOfWeek);
  }

  if (windowStart < windowEnd) {
    return executionDayMatches(executionDay, time.dayOfWeek) &&
           time.secondOfDay >= windowStart && time.secondOfDay <= windowEnd;
  }

  const int previousDayOfWeek = (time.dayOfWeek + 6) % 7;
  return (executionDayMatches(executionDay, time.dayOfWeek) &&
          time.secondOfDay >= windowStart) ||
         (executionDayMatches(executionDay, previousDayOfWeek) &&
          time.secondOfDay <= windowEnd);
}

auto getCurrentExecutionWindowAvailability(
    const Aws::String& deviceCapabilities) -> std::optional<bool> {
  Aws::Utils::Json::JsonValue const json(deviceCapabilities);
  if (!json.WasParseSuccessful()) {
    return std::nullopt;
  }

  const auto propertiesJson = json.View();
  if (!propertiesJson.ValueExists("service")) {
    return std::nullopt;
  }

  const auto service = propertiesJson.GetObject("service");
  if (!service.ValueExists("executionWindows")) {
    return std::nullopt;
  }

  const auto executionWindows = service.GetArray("executionWindows");
  if (executionWindows.GetLength() == 0) {
    return std::nullopt;
  }

  const auto now = getCurrentUtcTimeOfWeek();
  bool anyWindowParsed = false;
  for (size_t i = 0; i < executionWindows.GetLength(); ++i) {
    const auto window = executionWindows[i].AsObject();
    if (!window.ValueExists("executionDay") ||
        !window.ValueExists("windowStartHour") ||
        !window.ValueExists("windowEndHour")) {
      continue;
    }

    int windowStart = 0;
    int windowEnd = 0;
    if (!parseExecutionWindowTime(window.GetString("windowStartHour"),
                                  windowStart) ||
        !parseExecutionWindowTime(window.GetString("windowEndHour"),
                                  windowEnd)) {
      continue;
    }
    anyWindowParsed = true;
    if (isTimeInExecutionWindow(window.GetString("executionDay"), windowStart,
                                windowEnd, now)) {
      return true;
    }
  }
  return anyWindowParsed ? std::optional<bool>{false} : std::nullopt;
}

auto computeQDMIStatusFromDevice(
    const Aws::Braket::Model::GetDeviceResult& device,
    const bool hasReservationArn, const std::optional<size_t> queueLength)
    -> std::optional<QDMI_Device_Status> {
  switch (device.GetDeviceStatus()) {
  case Aws::Braket::Model::DeviceStatus::ONLINE:
    if (queueLength.value_or(QUEUE_BUSY_THRESHOLD) >= QUEUE_BUSY_THRESHOLD ||
        (!hasReservationArn &&
         !getCurrentExecutionWindowAvailability(device.GetDeviceCapabilities())
              .value_or(true))) {
      return QDMI_DEVICE_STATUS_BUSY;
    }
    return QDMI_DEVICE_STATUS_IDLE;
  case Aws::Braket::Model::DeviceStatus::PAUSED:
    return QDMI_DEVICE_STATUS_BUSY;
  case Aws::Braket::Model::DeviceStatus::OFFLINE:
    return QDMI_DEVICE_STATUS_MAINTENANCE;
  case Aws::Braket::Model::DeviceStatus::RETIRED:
    return QDMI_DEVICE_STATUS_OFFLINE;
  case Aws::Braket::Model::DeviceStatus::NOT_SET:
  default:
    std::cerr << "Unknown Braket device status: "
              << Aws::Braket::Model::DeviceStatusMapper::GetNameForDeviceStatus(
                     device.GetDeviceStatus())
              << " (" << static_cast<int>(device.GetDeviceStatus()) << ")\n";
    return std::nullopt;
  }
}

auto statusFromCurrentException() noexcept -> QDMI_STATUS {
  try {
    throw;
  } catch (const std::bad_alloc&) {
    return QDMI_ERROR_OUTOFMEM;
  } catch (const std::invalid_argument&) {
    return QDMI_ERROR_INVALIDARGUMENT;
  } catch (...) {
    return QDMI_ERROR_FATAL;
  }
}

template <class Error> auto isAwsPermissionError(const Error& error) -> bool {
  const auto errorCode = static_cast<int>(error.GetErrorType());
  if (errorCode == static_cast<int>(Aws::Client::CoreErrors::ACCESS_DENIED) ||
      errorCode ==
          static_cast<int>(Aws::Client::CoreErrors::INVALID_ACCESS_KEY_ID) ||
      errorCode ==
          static_cast<int>(Aws::Client::CoreErrors::INVALID_CLIENT_TOKEN_ID) ||
      errorCode ==
          static_cast<int>(Aws::Client::CoreErrors::INVALID_SIGNATURE) ||
      errorCode == static_cast<int>(
                       Aws::Client::CoreErrors::MISSING_AUTHENTICATION_TOKEN) ||
      errorCode ==
          static_cast<int>(Aws::Client::CoreErrors::SIGNATURE_DOES_NOT_MATCH) ||
      errorCode ==
          static_cast<int>(Aws::Client::CoreErrors::UNRECOGNIZED_CLIENT)) {
    return true;
  }
  const auto responseCode = error.GetResponseCode();
  if (responseCode == Aws::Http::HttpResponseCode::UNAUTHORIZED ||
      responseCode == Aws::Http::HttpResponseCode::FORBIDDEN) {
    return true;
  }
  const auto& exceptionName = error.GetExceptionName();
  const std::string_view name{exceptionName.data(), exceptionName.size()};
  return name == "AccessDenied" || name == "AccessDeniedException" ||
         name == "InvalidAccessKeyId" || name == "InvalidClientTokenId" ||
         name == "InvalidSignature" || name == "MissingAuthenticationToken" ||
         name == "SignatureDoesNotMatch" || name == "UnrecognizedClient" ||
         name == "ExpiredToken";
}

template <class Error>
void logAwsServiceError(const Error& error, const std::string_view operation) {
  std::cerr << operation << " failed";
  if (!error.GetExceptionName().empty()) {
    std::cerr << " (" << error.GetExceptionName() << ")";
  }
  if (!error.GetMessage().empty()) {
    std::cerr << ": " << error.GetMessage();
  }
  if (!error.GetRequestId().empty()) {
    std::cerr << " [request ID " << error.GetRequestId() << "]";
  }
  std::cerr << ".\n";
}

template <class Error>
auto mapAwsServiceError(const Error& error, const std::string_view operation)
    -> QDMI_STATUS {
  logAwsServiceError(error, operation);
  using Aws::Client::CoreErrors;
  const auto type = static_cast<CoreErrors>(error.GetErrorType());
  // The AWS curl backend reports CURLE_OPERATION_TIMEDOUT as a network error.
  if (type == CoreErrors::REQUEST_TIMEOUT ||
      (type == CoreErrors::NETWORK_CONNECTION &&
       error.GetMessage().starts_with("curlCode: 28,"))) {
    return QDMI_ERROR_TIMEOUT;
  }
  return isAwsPermissionError(error) ? QDMI_ERROR_PERMISSIONDENIED
                                     : QDMI_ERROR_FATAL;
}

auto mapBraketServiceError(const Aws::Braket::BraketError& error,
                           const std::string_view operation) -> QDMI_STATUS {
  if (const auto status = mapAwsServiceError(error, operation);
      status != QDMI_ERROR_FATAL) {
    return status;
  }
  switch (error.GetErrorType()) {
  case Aws::Braket::BraketErrors::RESOURCE_NOT_FOUND:
    return QDMI_ERROR_NOTFOUND;
  case Aws::Braket::BraketErrors::VALIDATION:
    return QDMI_ERROR_INVALIDARGUMENT;
  case Aws::Braket::BraketErrors::CONFLICT:
  case Aws::Braket::BraketErrors::DEVICE_OFFLINE:
  case Aws::Braket::BraketErrors::DEVICE_RETIRED:
    return QDMI_ERROR_BADSTATE;
  default:
    return QDMI_ERROR_FATAL;
  }
}

auto mapS3ServiceError(const Aws::S3::S3Error& error,
                       const std::string_view operation) -> QDMI_STATUS {
  if (const auto status = mapAwsServiceError(error, operation);
      status != QDMI_ERROR_FATAL) {
    return status;
  }
  switch (error.GetErrorType()) {
  case Aws::S3::S3Errors::NO_SUCH_BUCKET:
  case Aws::S3::S3Errors::NO_SUCH_KEY:
  case Aws::S3::S3Errors::RESOURCE_NOT_FOUND:
    return QDMI_ERROR_NOTFOUND;
  default:
    return QDMI_ERROR_FATAL;
  }
}

auto isValidString(const char* text, const size_t size) -> bool {
  return size != 0 && std::memchr(text, '\0', size) == text + size - 1;
}

auto parseS3Uri(const std::string_view uri, std::string& bucket,
                std::string& prefix) -> bool {
  constexpr std::string_view scheme = "s3://";
  if (!uri.starts_with(scheme)) {
    return false;
  }
  const auto separator = uri.find('/', scheme.size());
  if (separator == std::string_view::npos || separator == scheme.size() ||
      separator + 1 >= uri.size()) {
    return false;
  }
  bucket.assign(uri.substr(scheme.size(), separator - scheme.size()));
  prefix.assign(uri.substr(separator + 1));
  return true;
}
} // anonymous namespace

namespace amazon::braket::qdmi {

auto detail::BraketClient::BuildAWSError(
    const std::shared_ptr<Aws::Http::HttpResponse>& response) const
    -> Aws::Client::AWSError<Aws::Client::CoreErrors> {
  auto error = Aws::Braket::BraketClient::BuildAWSError(response);
  if (error.GetErrorType() ==
          static_cast<Aws::Client::CoreErrors>(
              Aws::Braket::BraketErrors::SERVICE_QUOTA_EXCEEDED) &&
      response->GetOriginatingRequest().GetMethod() ==
          Aws::Http::HttpMethod::HTTP_POST &&
      response->GetOriginatingRequest().GetUri().GetPath().ends_with(
          "/quantum-task")) {
    error.SetRetryableType(Aws::Client::RetryableType::RETRYABLE_THROTTLING);
  }
  return error;
}

/**
 * Device constructor - initializes the global Braket device singleton.
 *
 * This singleton manages all sessions and provides library-level properties.
 * In QDMI terminology:
 * - Braket device = this library singleton (manages sessions, caching)
 * - Session device = actual quantum backend from AWS Braket
 *
 * The Braket device maintains:
 * - Session registry for lifecycle management
 * - Session device architecture cache (shared across credentials)
 * - Random number generation for unique job IDs
 */
Device::Device() = default;

auto Device::sessionAlloc(AMAZON_BRAKET_QDMI_Device_Session* session)
    -> QDMI_STATUS try {
  if (session == nullptr) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  auto uniqueSession =
      std::make_unique<AMAZON_BRAKET_QDMI_Device_Session_impl_d>();
  const std::scoped_lock<std::mutex> lock(sessionsMutex_);
  const auto& it =
      sessions_.emplace(uniqueSession.get(), std::move(uniqueSession)).first;
  *session = it->first;
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

auto Device::sessionFree(AMAZON_BRAKET_QDMI_Device_Session session) -> void {
  if (session != nullptr) {
    const std::scoped_lock<std::mutex> lock(sessionsMutex_);
    if (const auto& it = sessions_.find(session); it != sessions_.end()) {
      sessions_.erase(it);
    }
  }
}

auto Device::clear() -> void {
  {
    const std::scoped_lock<std::mutex> lock(sessionsMutex_);
    sessions_.clear();
  }
  {
    const std::scoped_lock<std::mutex> lock(deviceCacheMutex_);
    deviceCache_.clear();
  }
}

auto Device::queryProperty(const QDMI_Device_Property prop, const size_t size,
                           void* value, size_t* sizeRet) -> QDMI_STATUS {
  // Validate arguments and reject MAX sentinel value
  if ((value != nullptr && size == 0) || prop == QDMI_DEVICE_PROPERTY_MAX) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  ADD_STRING_PROPERTY(QDMI_DEVICE_PROPERTY_NAME, "Amazon Braket QDMI Device",
                      prop, size, value, sizeRet)
  ADD_STRING_PROPERTY(QDMI_DEVICE_PROPERTY_VERSION,
                      AMAZON_BRAKET_QDMI_DEVICE_VERSION, prop, size, value,
                      sizeRet)
  // Braket device properties (library-level, not session device-specific)
  ADD_STRING_PROPERTY(QDMI_DEVICE_PROPERTY_LIBRARYVERSION, QDMI_VERSION, prop,
                      size, value, sizeRet)
  // Session device properties are handled by Session, not Braket device
  // singleton
  return QDMI_ERROR_NOTSUPPORTED;
}

auto Device::generateUniqueID() -> int {
  const std::scoped_lock<std::mutex> lock(rngMutex_);
  return dis_(rng_);
}

auto Device::getCachedArchitecture(const std::string& deviceArn) const
    -> std::shared_ptr<DeviceArchitecture> {
  const std::scoped_lock<std::mutex> lock(deviceCacheMutex_);
  const auto it = deviceCache_.find(deviceArn);
  if (it != deviceCache_.end()) {
    return it->second;
  }
  return nullptr;
}

auto Device::setCachedArchitecture(
    const std::string& deviceArn,
    std::shared_ptr<DeviceArchitecture> architecture) -> void {
  const std::scoped_lock<std::mutex> lock(deviceCacheMutex_);
  deviceCache_[deviceArn] =
      std::move(architecture); // NOLINT(misc-include-cleaner)
}

} // namespace amazon::braket::qdmi

// ============================================================================
// Session Implementation
// ============================================================================

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::fetchDeviceArchitecture(
    const bool refreshStatus) const -> QDMI_STATUS try {
  const braket_study_trace::Span trace{"get_device_architecture", this};
  if (deviceArn_.empty() || client_ == nullptr) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  // Published handles never change. A status refresh need not delay their use.
  if (!refreshStatus) {
    const std::scoped_lock lock(cachedArchitectureMutex_);
    if (cachedArchitecture_) {
      return QDMI_SUCCESS;
    }
  }
  const std::scoped_lock fetchLock(architectureFetchMutex_);

  // Keep a complete architecture in the device session. QDMI site and
  // operation handles remain valid for the lifetime of that session. The
  // process-wide cache shares simulator architectures across sessions.
  std::shared_ptr<amazon::braket::qdmi::DeviceArchitecture> localArch;
  {
    const std::scoped_lock lock(cachedArchitectureMutex_);
    if (cachedArchitecture_ == nullptr) {
      cachedArchitecture_ =
          amazon::braket::qdmi::Device::get().getCachedArchitecture(deviceArn_);
    }
    localArch = cachedArchitecture_;
  }

  if (localArch != nullptr) {
    if (!refreshStatus) {
      return QDMI_SUCCESS;
    }
    // Architecture cache hit: refresh only the mutable device status and queue
    // length. Replacing a QPU architecture here would invalidate handles that
    // the caller obtained from an earlier property query.
    Aws::Braket::Model::GetDeviceRequest request;
    request.SetDeviceArn(deviceArn_.c_str());
    auto outcome = [&] {
      const braket_study_trace::Span requestTrace{"braket.GetDevice", this};
      return client_->GetDevice(request);
    }();
    if (!outcome.IsSuccess()) {
      return mapBraketServiceError(outcome.GetError(), "Braket GetDevice");
    }
    const auto& device = outcome.GetResult();
    const auto queueLength = getTotalQueueLength(device);
    const auto qdmiStatus = computeQDMIStatusFromDevice(
        device, !reservationArn_.empty(), queueLength);
    if (!qdmiStatus.has_value()) {
      return QDMI_ERROR_NOTSUPPORTED;
    }
    braketDeviceStatus_.store(*qdmiStatus);
    {
      const std::scoped_lock lock(cachedArchitectureMutex_);
      queueLength_ = queueLength;
    }
    return QDMI_SUCCESS;
  }

  // Request the complete architecture on a cache miss.
  Aws::Braket::Model::GetDeviceRequest request;
  request.SetDeviceArn(deviceArn_.c_str());

  auto outcome = [&] {
    const braket_study_trace::Span requestTrace{"braket.GetDevice", this};
    return client_->GetDevice(request);
  }();
  if (!outcome.IsSuccess()) {
    return mapBraketServiceError(outcome.GetError(), "Braket GetDevice");
  }

  const auto& device = outcome.GetResult();

  // Create new cached architecture
  auto architecture =
      std::make_shared<amazon::braket::qdmi::DeviceArchitecture>();
  architecture->name = device.GetDeviceName();
  architecture->provider = device.GetProviderName();
  architecture->deviceType = device.GetDeviceType();

  const auto queueLength = getTotalQueueLength(device);
  const auto qdmiStatus = computeQDMIStatusFromDevice(
      device, !reservationArn_.empty(), queueLength);
  if (!qdmiStatus.has_value()) {
    return QDMI_ERROR_NOTSUPPORTED;
  }
  braketDeviceStatus_.store(*qdmiStatus);

  // Parse session device properties JSON
  const auto& propertiesStr = device.GetDeviceCapabilities();

  // Parse Session Device Properties
  ParsedDeviceProperties properties;
  braket_study_trace::Span parseTrace{"parse_device_capabilities", this};
  const auto status = GateModelCapabilityParser::parseProperties(
      architecture->deviceType, propertiesStr, properties);
  if (status != QDMI_SUCCESS) {
    std::cerr << "Failed to parse session device properties\n";
    return static_cast<QDMI_STATUS>(status);
  }

  architecture->supportPhysicalQubits = properties.supportPhysicalQubits;
  architecture->requiresAllQubitsMeasurement =
      properties.requiresAllQubitsMeasurement;
  architecture->supportVerbatim = properties.supportVerbatim;

  // Transfer Parsed Data to Cached Architecture
  architecture->programSetLimits = properties.programSetLimits;
  parseTrace.finish();
  architecture->shotsRange = properties.shotsRange;
  architecture->couplingMap = std::move(properties.couplingMap);

  architecture->sites = std::move(properties.sites);
  architecture->sitesPtr = std::move(properties.sitesPtr);
  architecture->sitesMap = std::move(properties.sitesMap);

  architecture->operations = std::move(properties.operations);
  architecture->allOperationsPtr = std::move(properties.allOperationsPtr);
  architecture->operationsPtr = std::move(properties.operationsPtr);
  architecture->supportedOperationsPtr =
      std::move(properties.supportedOperationsPtr);
  architecture->operationsMap = std::move(properties.operationsMap);

  {
    const std::scoped_lock lock(cachedArchitectureMutex_);
    if (architecture->deviceType == Aws::Braket::Model::DeviceType::SIMULATOR) {
      amazon::braket::qdmi::Device::get().setCachedArchitecture(deviceArn_,
                                                                architecture);
    }
    cachedArchitecture_ = std::move(architecture);
    queueLength_ = queueLength;
  }
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

/**
 * Initialize a device session.
 *
 * Session initialization involves:
 * 1. Validating the required device ARN
 * 2. Setting up the AWS SDK client with proper region configuration
 * 3. Transitioning the session to INITIALIZED state
 *
 * Configuration:
 * - QDMI_DEVICE_SESSION_PARAMETER_BACKEND
 * - Credentials are resolved by the AWS SDK default credential provider chain.
 * - AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION (defaults to the value
 *   from the ARN or us-east-1)
 * - AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN (optional
 *   session default; skips public execution-window status checks and is
 *   inherited by jobs)
 *
 *
 * @return QDMI_SUCCESS on successful initialization
 * @return QDMI_ERROR_BADSTATE if session is not in ALLOCATED state
 * @return QDMI_ERROR_INVALIDARGUMENT if device ARN is not configured
 */
auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::init() -> QDMI_STATUS try {
  if (initialized_) {
    return QDMI_ERROR_BADSTATE;
  }

  // Explicit API parameters take precedence over environment configuration.
  const auto applyEnvironmentFallback = [](std::string& destination,
                                           const char* variable) {
    if (destination.empty()) {
      destination =
          amazon::braket::qdmi::detail::getEnvironment(variable).value_or("");
    }
  };
  applyEnvironmentFallback(deviceArn_,
                           AMAZON_BRAKET_QDMI_DEVICE_ENV_DEVICE_ARN);
  applyEnvironmentFallback(region_, AMAZON_BRAKET_QDMI_DEVICE_ENV_REGION);
  applyEnvironmentFallback(reservationArn_,
                           AMAZON_BRAKET_QDMI_DEVICE_ENV_RESERVATION_ARN);
  // Check that required parameters are set
  if (deviceArn_.empty()) {
    std::cerr << "ERROR: Device ARN not configured. Set via:\n";
    std::cerr << "  AMAZON_BRAKET_QDMI_device_session_set_parameter() with "
                 "QDMI_DEVICE_SESSION_PARAMETER_BACKEND\n";
    return QDMI_ERROR_INVALIDARGUMENT;
  }

  // Extract region from ARN if not explicitly set
  // ARN format: arn:aws:braket:<region>::device/... or
  // arn:aws:braket:::<device> (global)
  if (region_.empty() && !deviceArn_.empty()) {
    // Parse ARN: arn:aws:braket:REGION::device/...
    const size_t start = deviceArn_.find("braket:");
    if (start != std::string::npos) {
      size_t const startPos = start + 7; // Skip "braket:"
      const size_t end = deviceArn_.find(':', startPos);
      if (end != std::string::npos && end > startPos) {
        region_ = deviceArn_.substr(startPos, end - startPos);
      }
    }
    // If region is still empty (global ARN like simulators), default to
    // us-east-1
    if (region_.empty()) {
      region_ = "us-east-1";
    }
  }

  const auto configure = [this](Aws::Client::ClientConfiguration& config) {
    config.region = region_;
    amazon::braket::qdmi::detail::configureRetries(config);
    amazon::braket::qdmi::detail::configureCaBundle(config);
    if (requestTimeoutMs_ != 0) {
      // Curl uses a transfer deadline. Disable its separate whole-second
      // low-speed limit. WinHTTP uses the socket read and connect timeouts.
      config.httpRequestTimeoutMs = requestTimeoutMs_;
      config.lowSpeedLimit = 0;
      config.requestTimeoutMs = requestTimeoutMs_;
      config.connectTimeoutMs =
          std::min(config.connectTimeoutMs, config.httpRequestTimeoutMs);
    }
  };
  Aws::Braket::BraketClientConfiguration config;
  configure(config);

  credentialsProvider_ =
      Aws::MakeShared<Aws::Auth::DefaultAWSCredentialsProviderChain>(
          "AmazonBraketQDMICredentialsProvider",
          config.ResolveCredentialProviderConfig());
  client_ = std::make_unique<amazon::braket::qdmi::detail::BraketClient>(
      credentialsProvider_, nullptr, config);
  Aws::S3::S3ClientConfiguration s3Config;
  configure(s3Config);
  s3Client_ = std::make_unique<Aws::S3::S3Client>(credentialsProvider_, nullptr,
                                                  s3Config);
  Aws::STS::STSClientConfiguration stsConfig;
  configure(stsConfig);
  // AWS SDK 1.11 does not pass a service name to the STS endpoint provider.
  // Resolve its standard service-specific environment/profile override here;
  // Braket and S3 perform this step internally.
  stsConfig.endpointOverride = Aws::Config::EndpointResolver::EndpointSource(
      "sts", stsConfig.profileName);
  stsClient_ = std::make_unique<Aws::STS::STSClient>(credentialsProvider_,
                                                     nullptr, stsConfig);

  initialized_ = true;
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::setParameter(
    const QDMI_Device_Session_Parameter param, const size_t size,
    const void* value) -> QDMI_STATUS try {
  // Validate parameter: must be standard QDMI param or one of the specifically
  // defined custom params (REGION, RESERVATION_ARN)
  const bool isStandardParam = param < QDMI_DEVICE_SESSION_PARAMETER_MAX;
  const bool isDefinedCustomParam =
      (param == AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION ||
       param == AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN);

  if (!isStandardParam && !isDefinedCustomParam) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }

  // Parameters can only be set before initialization
  if (initialized_) {
    return QDMI_ERROR_BADSTATE;
  }

  if (value != nullptr && size == 0) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  std::string* destination = nullptr;
  switch (param) {
  case QDMI_DEVICE_SESSION_PARAMETER_REQUESTTIMEOUT:
    if (value != nullptr) {
      uint64_t milliseconds{};
      if (size != sizeof(milliseconds)) {
        return QDMI_ERROR_INVALIDARGUMENT;
      }
      std::memcpy(&milliseconds, value, sizeof(milliseconds));
      if (milliseconds == 0 || !std::in_range<int32_t>(milliseconds)) {
        return QDMI_ERROR_INVALIDARGUMENT;
      }
      requestTimeoutMs_ = static_cast<int32_t>(milliseconds);
    }
    return QDMI_SUCCESS;
  case QDMI_DEVICE_SESSION_PARAMETER_BACKEND:
    destination = &deviceArn_;
    break;
  case AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION:
    destination = &region_;
    break;
  case AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN:
    destination = &reservationArn_;
    break;
  default:
    return QDMI_ERROR_NOTSUPPORTED;
  }
  if (value != nullptr) {
    const auto* text = static_cast<const char*>(value);
    if (!isValidString(text, size)) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    destination->assign(text, size - 1);
  }
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::resolveS3Destination(
    const std::string& jobS3Uri, S3Destination& destination) -> QDMI_STATUS {
  const braket_study_trace::Span trace{"resolve_s3_destination", this};
  std::string uri = jobS3Uri;
  if (uri.empty()) {
    uri = amazon::braket::qdmi::detail::getEnvironment(
              AMAZON_BRAKET_QDMI_DEVICE_ENV_TASK_RESULTS_S3_URI)
              .value_or("");
  }
  if (!uri.empty()) {
    if (!parseS3Uri(uri, destination.bucket, destination.prefix)) {
      std::cerr << "Invalid Amazon Braket task results S3 URI. Expected "
                   "s3://bucket/prefix.\n";
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    return QDMI_SUCCESS;
  }

  const std::scoped_lock lock(defaultS3DestinationMutex_);
  if (defaultS3Destination_.has_value()) {
    destination = *defaultS3Destination_;
    return QDMI_SUCCESS;
  }
  if (stsClient_ == nullptr || s3Client_ == nullptr) {
    return QDMI_ERROR_BADSTATE;
  }

  const Aws::STS::Model::GetCallerIdentityRequest identityRequest;
  const auto identityOutcome = [&] {
    const braket_study_trace::Span requestTrace{"sts.GetCallerIdentity", this};
    return stsClient_->GetCallerIdentity(identityRequest);
  }();
  if (!identityOutcome.IsSuccess()) {
    return mapAwsServiceError(identityOutcome.GetError(),
                              "STS GetCallerIdentity");
  }
  const std::string accountId = identityOutcome.GetResult().GetAccount();
  if (accountId.empty()) {
    std::cerr << "STS GetCallerIdentity returned an empty account ID.\n";
    return QDMI_ERROR_FATAL;
  }

  S3Destination resolved{
      .bucket = "amazon-braket-" + region_ + "-" + accountId,
      .prefix = "tasks",
  };

  Aws::S3::Model::CreateBucketRequest createRequest;
  createRequest.SetBucket(resolved.bucket);
  if (region_ != "us-east-1") {
    Aws::S3::Model::CreateBucketConfiguration configuration;
    configuration.SetLocationConstraint(
        Aws::S3::Model::BucketLocationConstraintMapper::
            GetBucketLocationConstraintForName(region_));
    createRequest.SetCreateBucketConfiguration(configuration);
  }
  const auto createOutcome = [&] {
    const braket_study_trace::Span requestTrace{"s3.CreateBucket", this};
    return s3Client_->CreateBucket(createRequest);
  }();
  if (!createOutcome.IsSuccess()) {
    const auto& error = createOutcome.GetError();
    if (error.GetErrorType() == Aws::S3::S3Errors::BUCKET_ALREADY_EXISTS) {
      logAwsServiceError(error, "S3 CreateBucket");
      return QDMI_ERROR_PERMISSIONDENIED;
    }
    const std::string_view exceptionName{error.GetExceptionName().data(),
                                         error.GetExceptionName().size()};
    const std::string_view message{error.GetMessage().data(),
                                   error.GetMessage().size()};
    const bool concurrentCreation =
        exceptionName == "OperationAborted" &&
        message.find("conflicting conditional operation") !=
            std::string_view::npos;
    if (error.GetErrorType() !=
            Aws::S3::S3Errors::BUCKET_ALREADY_OWNED_BY_YOU &&
        !concurrentCreation) {
      return mapS3ServiceError(error, "S3 CreateBucket");
    }
  }

  defaultS3Destination_ = resolved;
  destination = std::move(resolved);
  return QDMI_SUCCESS;
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::createDeviceJob(
    AMAZON_BRAKET_QDMI_Device_Job* job) -> QDMI_STATUS try {
  if (job == nullptr) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  if (!initialized_) {
    return QDMI_ERROR_BADSTATE;
  }

  // Amazon Braket validates device availability during CreateQuantumTask().
  auto uniqueJob = std::make_unique<AMAZON_BRAKET_QDMI_Device_Job_impl_d>(this);
  const std::scoped_lock<std::mutex> lock(jobsMutex_);
  *job = jobs_.emplace(uniqueJob.get(), std::move(uniqueJob)).first->first;
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::openDeviceJob(
    const char* jobId, AMAZON_BRAKET_QDMI_Device_Job* job) -> QDMI_STATUS try {
  if (jobId == nullptr || *jobId == '\0' || job == nullptr) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  if (!initialized_) {
    return QDMI_ERROR_BADSTATE;
  }

  Aws::Braket::Model::GetQuantumTaskRequest request;
  request.SetQuantumTaskArn(jobId);
  braket_study_trace::Span requestTrace{"braket.GetQuantumTask", this};
  const auto outcome = client_->GetQuantumTask(request);
  requestTrace.finish(0, outcome.IsSuccess()
                             ? outcome.GetResult().GetStatus()
                             : Aws::Braket::Model::QuantumTaskStatus::NOT_SET);
  if (!outcome.IsSuccess()) {
    return mapBraketServiceError(outcome.GetError(), "Braket GetQuantumTask");
  }

  const auto& task = outcome.GetResult();
  if (task.GetDeviceArn() != deviceArn_) {
    return QDMI_ERROR_NOTFOUND;
  }
  if (!std::in_range<size_t>(task.GetShots())) {
    return QDMI_ERROR_FATAL;
  }

  auto uniqueJob = std::make_unique<AMAZON_BRAKET_QDMI_Device_Job_impl_d>(this);
  uniqueJob->retrieved_ = true;
  const auto& associations = task.GetAssociations();
  const auto reservation = std::ranges::find(
      associations,
      Aws::Braket::Model::AssociationType::RESERVATION_TIME_WINDOW_ARN,
      &Aws::Braket::Model::Association::GetType);
  if (reservation != associations.end()) {
    uniqueJob->reservationArn_ = reservation->GetArn();
  }
  uniqueJob->taskArn_ = jobId;
  uniqueJob->shots_ = static_cast<size_t>(task.GetShots());
  size_t count = 1;
  const auto& action = task.GetActionMetadata();
  if (action.GetActionType() == "braket.ir.openqasm.program_set") {
    if (action.GetProgramCount() <= 0 ||
        action.GetProgramCount() != action.GetExecutableCount() ||
        !std::in_range<size_t>(action.GetProgramCount())) {
      return QDMI_ERROR_NOTSUPPORTED;
    }
    count = static_cast<size_t>(action.GetProgramCount());
    if (uniqueJob->shots_ % count != 0) {
      return QDMI_ERROR_NOTSUPPORTED;
    }
    uniqueJob->shots_ /= count;
    uniqueJob->programSet_ = true;
    uniqueJob->prefetchMutex_ = std::make_shared<std::shared_mutex>();
  }
  uniqueJob->programs_ = decltype(uniqueJob->programs_)(count);
  uniqueJob->status_.store(QDMI_JOB_STATUS_SUBMITTED);
  QDMI_Job_Status status = QDMI_JOB_STATUS_SUBMITTED;
  if (const auto result = uniqueJob->updateFromTask(task, &status);
      result != QDMI_SUCCESS) {
    return QDMI_ERROR_FATAL;
  }

  const std::scoped_lock<std::mutex> lock(jobsMutex_);
  *job = jobs_.emplace(uniqueJob.get(), std::move(uniqueJob)).first->first;
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

AMAZON_BRAKET_QDMI_Device_Session_impl_d::
    ~AMAZON_BRAKET_QDMI_Device_Session_impl_d() {
  // Stop polling and drain requests before destroying the AWS clients.
  pollTimer_ = {};
  for (const auto& [job, storage] : jobs_) {
    job->stopPrefetch_.request_stop();
  }
  jobs_.clear();
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::pollPendingJobs(
    const std::stop_token& stop) -> void {
  // One session timer keeps idle polls off the result workers.
  std::condition_variable_any timer;
  std::unique_lock lock(jobsMutex_);
  while (!timer.wait_for(
      lock, stop, AMAZON_BRAKET_QDMI_Device_Job_impl_d::BACKGROUND_INTERVAL,
      [&stop] { return stop.stop_requested(); })) {
    for (const auto& entry : jobs_) {
      if (entry.first->pollAgain_.exchange(false)) {
        entry.first->startPrefetch();
      }
    }
  }
}

AMAZON_BRAKET_QDMI_Device_Job_impl_d::~AMAZON_BRAKET_QDMI_Device_Job_impl_d() {
  stopPrefetch_.request_stop();
  if (jobHandle_.valid()) {
    jobHandle_.wait();
  }
  if (prefetchMutex_) {
    const std::scoped_lock lock(*prefetchMutex_);
  }
  if (pendingPoll_.valid()) {
    pendingPoll_.wait();
  }
}

template <class Work>
auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::enqueue(Work work) const noexcept
    -> void try {
  if (stopPrefetch_.stop_requested()) {
    return;
  }
  std::call_once(session_->resultExecutorInit_, [this] {
    session_->resultExecutor_ =
        std::make_unique<Aws::Utils::Threading::PooledThreadExecutor>(8);
  });
  static_cast<void>(session_->resultExecutor_->Submit(
      [mutex = prefetchMutex_, stop = stopPrefetch_.get_token(),
       work = std::move(work)] {
        try {
          const std::shared_lock lifetimeLock(*mutex);
          if (!stop.stop_requested()) {
            work();
          }
        } catch (...) {
          /// Prefetch is optional; foreground calls retain normal error
          /// reporting.
          std::fputs("Result prefetch failed; using on-demand retrieval.\n",
                     stderr);
        }
      }));
} catch (...) {
  /// Prefetch is optional; foreground calls report errors.
  std::fputs("Could not start result prefetch; using on-demand retrieval.\n",
             stderr);
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::startPrefetch(
    const std::optional<size_t> programIndex) const noexcept -> void {
  // New polls and completed tasks supersede speculative reads still in the
  // queue.
  ++session_->prefetchEpoch_;
  enqueue([this, programIndex] {
    QDMI_Job_Status status = QDMI_JOB_STATUS_SUBMITTED;
    if (!programIndex &&
        refreshStatus(&status, nullptr, WaitClock::time_point::max(),
                      Poll::PREFETCH) != QDMI_SUCCESS) {
      return;
    }
    if (programSet_ && status == QDMI_JOB_STATUS_RUNNING) {
      scanResults(false);
    }
    if (programIndex || status == QDMI_JOB_STATUS_DONE ||
        status == QDMI_JOB_STATUS_FAILED ||
        status == QDMI_JOB_STATUS_CANCELED) {
      const braket_study_trace::Span prefetchTrace{
          "prefetch_results", session_, this,
          programIndex ? static_cast<std::ptrdiff_t>(*programIndex) : -1};
      static_cast<void>(getResults(programIndex.value_or(0),
                                   QDMI_JOB_RESULT_SHOTS, 0, nullptr, nullptr));
    }
  });
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::awaitSubmission() const
    -> QDMI_STATUS {
  const braket_study_trace::Span trace{"await_submission", session_, this};
  std::shared_future<void> submission;
  {
    const std::scoped_lock lock(jobMutex_);
    if (status_.load() == QDMI_JOB_STATUS_CANCELED && !submissionStarted_) {
      return QDMI_SUCCESS;
    }
    submission = jobHandle_;
  }
  if (submission.valid()) {
    submission.get();
  }
  return submissionError_.load();
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::freeDeviceJob(
    AMAZON_BRAKET_QDMI_Device_Job job) -> void {
  if (job != nullptr) {
    const std::scoped_lock<std::mutex> lock(jobsMutex_);
    jobs_.erase(job);
  }
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::queryDeviceProperty(
    const QDMI_Device_Property prop, const size_t size, void* value,
    size_t* sizeRet) const -> QDMI_STATUS {
  if (!initialized_) {
    return QDMI_ERROR_BADSTATE;
  }

  constexpr auto durationUnit = "us";
  constexpr double durationScaleFactor = 0.001;
  ADD_STRING_PROPERTY(QDMI_DEVICE_PROPERTY_DURATIONUNIT, durationUnit, prop,
                      size, value, sizeRet)
  ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_PROPERTY_DURATIONSCALEFACTOR, double,
                            durationScaleFactor, prop, size, value, sizeRet)
  ADD_LIST_PROPERTY(QDMI_DEVICE_PROPERTY_SUPPORTEDPROGRAMFORMATS,
                    QDMI_Program_Format, SUPPORTED_PROGRAM_FORMATS, prop, size,
                    value, sizeRet)

  switch (prop) {
  case QDMI_DEVICE_PROPERTY_NAME:
  case QDMI_DEVICE_PROPERTY_QUBITSNUM:
  case QDMI_DEVICE_PROPERTY_SITES:
  case QDMI_DEVICE_PROPERTY_OPERATIONS:
  case AMAZON_BRAKET_QDMI_DEVICE_PROPERTY_SUPPORTEDOPERATIONS:
  case QDMI_DEVICE_PROPERTY_COUPLINGMAP:
  case QDMI_DEVICE_PROPERTY_ISFULLYCONNECTED:
  case QDMI_DEVICE_PROPERTY_STATUS:
  case QDMI_DEVICE_PROPERTY_QUEUELENGTH:
    break;
  default:
    return amazon::braket::qdmi::Device::queryProperty(prop, size, value,
                                                       sizeRet);
  }

  const bool refreshStatus = prop == QDMI_DEVICE_PROPERTY_STATUS ||
                             prop == QDMI_DEVICE_PROPERTY_QUEUELENGTH;
  if (const auto ret = fetchDeviceArchitecture(refreshStatus);
      ret != QDMI_SUCCESS) {
    return ret;
  }

  // Snapshot the shared_ptr under the lock
  std::shared_ptr<amazon::braket::qdmi::DeviceArchitecture> arch;
  std::optional<size_t> queueLength;
  {
    const std::scoped_lock lock(cachedArchitectureMutex_);
    arch = cachedArchitecture_;
    queueLength = queueLength_;
  }

  ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_PROPERTY_ISFULLYCONNECTED, bool,
                            !arch->couplingMap, prop, size, value, sizeRet)
  if (arch->couplingMap) {
    ADD_LIST_PROPERTY(QDMI_DEVICE_PROPERTY_COUPLINGMAP, AMAZON_BRAKET_QDMI_Site,
                      *arch->couplingMap, prop, size, value, sizeRet)
  }

  // Session device architecture properties (from cache)
  ADD_LIST_PROPERTY(QDMI_DEVICE_PROPERTY_SITES, AMAZON_BRAKET_QDMI_Site,
                    arch->sitesPtr, prop, size, value, sizeRet)
  ADD_LIST_PROPERTY(QDMI_DEVICE_PROPERTY_OPERATIONS,
                    AMAZON_BRAKET_QDMI_Operation, arch->operationsPtr, prop,
                    size, value, sizeRet)
  ADD_LIST_PROPERTY(AMAZON_BRAKET_QDMI_DEVICE_PROPERTY_SUPPORTEDOPERATIONS,
                    AMAZON_BRAKET_QDMI_Operation, arch->supportedOperationsPtr,
                    prop, size, value, sizeRet)
  ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_PROPERTY_QUBITSNUM, size_t,
                            arch->sites.size(), prop, size, value, sizeRet)
  ADD_STRING_PROPERTY(QDMI_DEVICE_PROPERTY_NAME, arch->name.c_str(), prop, size,
                      value, sizeRet)
  // Return device status from Amazon Braket (mutable, per-query)
  ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_PROPERTY_STATUS, QDMI_Device_Status,
                            braketDeviceStatus_.load(), prop, size, value,
                            sizeRet)
  if (prop == QDMI_DEVICE_PROPERTY_QUEUELENGTH) {
    if (!queueLength.has_value()) {
      return QDMI_ERROR_NOTSUPPORTED;
    }
    ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_PROPERTY_QUEUELENGTH, size_t,
                              *queueLength, prop, size, value, sizeRet)
  }

  return QDMI_ERROR_NOTSUPPORTED;
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::querySiteProperty(
    AMAZON_BRAKET_QDMI_Site_impl_d* site, const QDMI_Site_Property prop,
    const size_t size, void* value, size_t* sizeRet) const -> QDMI_STATUS {
  if (!initialized_) {
    return QDMI_ERROR_BADSTATE;
  }
  if (site == nullptr || (value != nullptr && size == 0) ||
      prop == QDMI_SITE_PROPERTY_MAX) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }

  std::shared_ptr<amazon::braket::qdmi::DeviceArchitecture> architecture;
  {
    const std::scoped_lock lock(cachedArchitectureMutex_);
    architecture = cachedArchitecture_;
  }
  if (architecture == nullptr ||
      std::ranges::find(architecture->sitesPtr, site) ==
          architecture->sitesPtr.end()) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }

  ADD_SINGLE_VALUE_PROPERTY(QDMI_SITE_PROPERTY_INDEX, size_t, site->id_, prop,
                            size, value, sizeRet)
  ADD_STRING_PROPERTY(QDMI_SITE_PROPERTY_NAME, site->name_.c_str(), prop, size,
                      value, sizeRet)
  if (site->t1_.has_value()) {
    ADD_SINGLE_VALUE_PROPERTY(QDMI_SITE_PROPERTY_T1, uint64_t, *site->t1_, prop,
                              size, value, sizeRet)
  }
  if (site->t2_.has_value()) {
    ADD_SINGLE_VALUE_PROPERTY(QDMI_SITE_PROPERTY_T2, uint64_t, *site->t2_, prop,
                              size, value, sizeRet)
  }

  return QDMI_ERROR_NOTSUPPORTED;
}

auto AMAZON_BRAKET_QDMI_Device_Session_impl_d::queryOperationProperty(
    AMAZON_BRAKET_QDMI_Operation_impl_d* operation, const size_t numSites,
    const AMAZON_BRAKET_QDMI_Site_impl_d* const* sites, const size_t numParams,
    const double* params, const QDMI_Operation_Property prop, const size_t size,
    void* value, size_t* sizeRet) const -> QDMI_STATUS {
  if (!initialized_) {
    return QDMI_ERROR_BADSTATE;
  }
  if (operation == nullptr || (value != nullptr && size == 0) ||
      (sites != nullptr && numSites == 0) ||
      (params != nullptr && numParams == 0) ||
      prop == QDMI_OPERATION_PROPERTY_MAX) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  std::shared_ptr<amazon::braket::qdmi::DeviceArchitecture> architecture;
  {
    const std::scoped_lock lock(cachedArchitectureMutex_);
    architecture = cachedArchitecture_;
  }
  if (architecture == nullptr ||
      std::ranges::find(architecture->allOperationsPtr, operation) ==
          architecture->allOperationsPtr.end() ||
      (sites != nullptr &&
       std::ranges::any_of(
           std::span{sites, numSites}, [&architecture](const auto* site) {
             const auto& valid = architecture->sitesPtr;
             return std::find(valid.begin(), valid.end(), site) == valid.end();
           }))) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }

  if (prop == QDMI_OPERATION_PROPERTY_PARAMETERDOMAIN) {
    constexpr auto pi = std::numbers::pi;
    static constexpr std::array RX{
        -pi, -pi, -pi / 2, -pi / 2, pi / 2, pi / 2, pi, pi,
    };
    static constexpr std::array PRX{0.0, pi, 0.0, 2 * pi};
    static constexpr std::array XX{0.0, pi / 2};
    static constexpr std::array ZZ{-pi / 2, pi / 2};
    std::span<const double> domain;
    const auto& provider = architecture->provider;
    const auto& name = operation->name_;
    if (provider == "Rigetti" && name == "rx") {
      domain = RX;
    } else if (provider == "AQT" && name == "prx") {
      domain = PRX;
    } else if (provider == "AQT" && name == "xx") {
      domain = XX;
    } else if (provider == "IonQ" && name == "zz") {
      domain = ZZ;
    } else {
      return QDMI_ERROR_NOTSUPPORTED;
    }
    ADD_LIST_PROPERTY(QDMI_OPERATION_PROPERTY_PARAMETERDOMAIN, double, domain,
                      prop, size, value, sizeRet)
  }

  ADD_STRING_PROPERTY(QDMI_OPERATION_PROPERTY_NAME, operation->name_.c_str(),
                      prop, size, value, sizeRet)
  if (operation->numQubits_.has_value()) {
    ADD_SINGLE_VALUE_PROPERTY(QDMI_OPERATION_PROPERTY_QUBITSNUM, size_t,
                              *operation->numQubits_, prop, size, value,
                              sizeRet)
  }
  if (operation->numParams_.has_value()) {
    ADD_SINGLE_VALUE_PROPERTY(QDMI_OPERATION_PROPERTY_PARAMETERSNUM, size_t,
                              *operation->numParams_, prop, size, value,
                              sizeRet)
  }
  const auto arity = operation->numQubits_;
  if (arity ||
      (architecture->deviceType == Aws::Braket::Model::DeviceType::SIMULATOR &&
       (operation->name_ == "unitary" || operation->name_ == "kraus"))) {
    ADD_SINGLE_VALUE_PROPERTY(QDMI_OPERATION_PROPERTY_ISAPPLICABLEEVERYWHERE,
                              bool, arity != 2 || !architecture->couplingMap,
                              prop, size, value, sizeRet)
  }
  if (arity == 1 && !operation->siteFidelities_.empty()) {
    // All sites remain applicable even when only some report calibration.
    ADD_LIST_PROPERTY(QDMI_OPERATION_PROPERTY_SITES, AMAZON_BRAKET_QDMI_Site,
                      architecture->sitesPtr, prop, size, value, sizeRet)
  }
  if (arity == 2 && prop == QDMI_OPERATION_PROPERTY_SITES) {
    if (architecture->couplingMap) {
      ADD_LIST_PROPERTY(QDMI_OPERATION_PROPERTY_SITES, AMAZON_BRAKET_QDMI_Site,
                        *architecture->couplingMap, prop, size, value, sizeRet)
    }
    if (!operation->siteFidelities_.empty()) {
      // Calibrated snapshots use the complete list to discover overrides.
      return writeCompleteSitePairs(architecture->sitesPtr, size, value,
                                    sizeRet);
    }
  }

  if (sites != nullptr &&
      (numSites != arity || (numSites == 2 && sites[0] == sites[1]))) {
    return QDMI_ERROR_NOTSUPPORTED;
  }
  if (prop == QDMI_OPERATION_PROPERTY_FIDELITY && sites != nullptr) {
    const auto fidelity = operation->siteFidelities_.find(
        {sites[0]->id_, sites[numSites - 1]->id_});
    if (fidelity != operation->siteFidelities_.end()) {
      ADD_SINGLE_VALUE_PROPERTY(QDMI_OPERATION_PROPERTY_FIDELITY, double,
                                fidelity->second, prop, size, value, sizeRet)
    }
  }
  if (operation->fidelity_) {
    ADD_SINGLE_VALUE_PROPERTY(QDMI_OPERATION_PROPERTY_FIDELITY, double,
                              *operation->fidelity_, prop, size, value, sizeRet)
  }
  if (operation->duration_) {
    ADD_SINGLE_VALUE_PROPERTY(QDMI_OPERATION_PROPERTY_DURATION, uint64_t,
                              *operation->duration_, prop, size, value, sizeRet)
  }

  return QDMI_ERROR_NOTSUPPORTED;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::supportsPrograms(
    const QDMI_Program_Format format, const size_t count,
    const size_t shots) const -> QDMI_STATUS {
  if (QDMI_IS_INVALID_ENUM_VALUE(format, QDMI_PROGRAM_FORMAT)) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  if (std::ranges::find(SUPPORTED_PROGRAM_FORMATS, format) ==
      SUPPORTED_PROGRAM_FORMATS.end()) {
    return QDMI_ERROR_NOTSUPPORTED;
  }
  if (count > static_cast<size_t>(std::numeric_limits<int64_t>::max()) ||
      shots >
          static_cast<size_t>(std::numeric_limits<int64_t>::max()) / count) {
    return QDMI_ERROR_NOTSUPPORTED;
  }
  if (const auto result = session_->fetchDeviceArchitecture(false);
      result != QDMI_SUCCESS) {
    return result;
  }
  const std::scoped_lock lock(session_->cachedArchitectureMutex_);
  const auto& architecture = *session_->cachedArchitecture_;
  if (const auto& range = architecture.shotsRange;
      range && (shots < range->first || shots > range->second)) {
    return QDMI_ERROR_NOTSUPPORTED;
  }
  if (count == 1) {
    return QDMI_SUCCESS;
  }
  const auto& limits = architecture.programSetLimits;
  const auto totalShots = shots * count;
  if (!limits || count > limits->maximumExecutables ||
      totalShots < limits->minimumTotalShots ||
      totalShots > limits->maximumTotalShots) {
    return QDMI_ERROR_NOTSUPPORTED;
  }
  return QDMI_SUCCESS;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::setPrograms(
    const QDMI_Program_Format format, const size_t count, const size_t* sizes,
    const void* const* programs) -> QDMI_STATUS try {
  if (count == 0 || (programs != nullptr && sizes == nullptr)) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  const std::scoped_lock lock(jobMutex_);
  if (retrieved_ || submitting_ || status_.load() != QDMI_JOB_STATUS_CREATED) {
    return QDMI_ERROR_BADSTATE;
  }
  if (const auto result = supportsPrograms(format, count, shots_);
      result != QDMI_SUCCESS) {
    return result;
  }
  if (programs == nullptr) {
    return QDMI_SUCCESS;
  }
  std::vector<Program> replacement(count);
  for (size_t i = 0; i < count; ++i) {
    if (programs[i] == nullptr || sizes[i] <= 1) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    const auto* program = static_cast<const char*>(programs[i]);
    if (program[sizes[i] - 1] != '\0' ||
        std::memchr(program, '\0', sizes[i] - 1) != nullptr) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    replacement[i].source.assign(program, sizes[i] - 1);
  }
  programs_ = std::move(replacement);
  format_ = format;
  programSet_ = count > 1;
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::getProgram(const size_t programIndex,
                                                      const size_t size,
                                                      void* data,
                                                      size_t* sizeRet) const
    -> QDMI_STATUS {
  const std::scoped_lock lock(jobMutex_);
  if (programs_.empty()) {
    return QDMI_ERROR_BADSTATE;
  }
  if (programIndex >= programs_.size()) {
    return QDMI_ERROR_OUTOFRANGE;
  }
  if (retrieved_) {
    return QDMI_ERROR_NOTSUPPORTED;
  }
  const auto& program = programs_[programIndex].source;
  return writeJobData(std::span{program.c_str(), program.size() + 1}, size,
                      data, sizeRet);
}

// Job implementation
auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::setParameter(
    const QDMI_Device_Job_Parameter param, const size_t size, const void* value)
    -> QDMI_STATUS try {
  if (QDMI_IS_INVALID_ENUM_VALUE(param, QDMI_DEVICE_JOB_PARAMETER)) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  if (param != QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM &&
      param != QDMI_DEVICE_JOB_PARAMETER_RESERVATIONID &&
      param != AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI) {
    return QDMI_ERROR_NOTSUPPORTED;
  }

  const std::scoped_lock<std::mutex> lock(jobMutex_);
  if (retrieved_ || submitting_ || status_.load() != QDMI_JOB_STATUS_CREATED) {
    return QDMI_ERROR_BADSTATE;
  }
  if (value == nullptr) {
    return QDMI_SUCCESS;
  }
  if (size == 0) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  if (param == QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM) {
    if (size != sizeof(size_t)) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    const auto shots = *static_cast<const size_t*>(value);
    if (!programs_.empty()) {
      if (const auto result =
              supportsPrograms(format_, programs_.size(), shots);
          result != QDMI_SUCCESS) {
        return result;
      }
    }
    shots_ = shots;
    return QDMI_SUCCESS;
  }
  const auto* text = static_cast<const char*>(value);
  if (!isValidString(text, size)) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  const std::string_view parameter{text, size - 1};
  if (param == AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI) {
    std::string bucket;
    std::string prefix;
    if (!parseS3Uri(parameter, bucket, prefix)) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    jobS3Uri_ = parameter;
  } else {
    const Aws::Utils::ARN arn{text};
    if (!arn || arn.GetService() != "braket" ||
        std::string_view{arn.GetRegion()} != session_->getRegion() ||
        arn.GetAccountId().empty() || arn.GetResource().empty()) {
      return QDMI_ERROR_INVALIDARGUMENT;
    }
    reservationArn_ = parameter;
  }
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::getProgramStatus(
    const size_t programIndex, QDMI_Job_Status* status) const -> QDMI_STATUS
    try {
  if (status == nullptr) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  {
    const std::scoped_lock lock(jobMutex_);
    if (programs_.empty()) {
      return QDMI_ERROR_BADSTATE;
    }
    if (programIndex >= programs_.size()) {
      return QDMI_ERROR_OUTOFRANGE;
    }
    if (!programSet_) {
      return QDMI_ERROR_NOTSUPPORTED;
    }
    if (status_.load() == QDMI_JOB_STATUS_CREATED) {
      return QDMI_ERROR_BADSTATE;
    }
  }
  const std::scoped_lock lock(resultsMutex_);
  if (const auto result = fetchResultManifest(); result != QDMI_SUCCESS) {
    return result;
  }
  *status = programStatuses_[programIndex];
  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::queryProperty(
    const QDMI_Device_Job_Property prop, const size_t size, void* value,
    size_t* sizeRet) const -> QDMI_STATUS try {
  if ((value != nullptr && size == 0) ||
      QDMI_IS_INVALID_ENUM_VALUE(prop, QDMI_DEVICE_JOB_PROPERTY)) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }

  if (prop == QDMI_DEVICE_JOB_PROPERTY_ID) {
    if (const auto result = awaitSubmission(); result != QDMI_SUCCESS) {
      return result;
    }
  }

  if (prop == QDMI_DEVICE_JOB_PROPERTY_QUEUEPOSITION) {
    QDMI_Job_Status refreshedStatus = QDMI_JOB_STATUS_CREATED;
    std::optional<size_t> queuePosition;
    if (const auto result = refreshStatus(&refreshedStatus, &queuePosition);
        result != QDMI_SUCCESS) {
      return result;
    }
    if (refreshedStatus != QDMI_JOB_STATUS_QUEUED) {
      return QDMI_ERROR_BADSTATE;
    }
    if (!queuePosition.has_value()) {
      return QDMI_ERROR_NOTSUPPORTED;
    }
    ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_JOB_PROPERTY_QUEUEPOSITION, size_t,
                              *queuePosition, prop, size, value, sizeRet)
  }

  if (prop == AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI) {
    QDMI_Job_Status refreshedStatus = QDMI_JOB_STATUS_CREATED;
    if (const auto result = check(&refreshedStatus); result != QDMI_SUCCESS) {
      return result;
    }

    const std::scoped_lock<std::mutex> lock(jobMutex_);
    if (outputS3Bucket_.empty() || outputS3Directory_.empty()) {
      return QDMI_ERROR_BADSTATE;
    }
    const std::string outputS3Uri =
        "s3://" + outputS3Bucket_ + "/" + outputS3Directory_;
    ADD_STRING_PROPERTY(AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI,
                        outputS3Uri.c_str(), prop, size, value, sizeRet)
  }

  const std::scoped_lock<std::mutex> lock(jobMutex_);
  if (prop == QDMI_DEVICE_JOB_PROPERTY_RESERVATIONID) {
    const auto& reservation = effectiveReservationArn();
    if (reservation.empty()) {
      return retrieved_ ? QDMI_ERROR_NOTSUPPORTED : QDMI_ERROR_BADSTATE;
    }
    ADD_STRING_PROPERTY(QDMI_DEVICE_JOB_PROPERTY_RESERVATIONID,
                        reservation.c_str(), prop, size, value, sizeRet)
  }
  if (!taskArn_.empty()) {
    ADD_STRING_PROPERTY(QDMI_DEVICE_JOB_PROPERTY_ID, taskArn_.c_str(), prop,
                        size, value, sizeRet)
  }
  if (programs_.empty() && (prop == QDMI_DEVICE_JOB_PROPERTY_PROGRAMFORMAT ||
                            prop == QDMI_DEVICE_JOB_PROPERTY_PROGRAMSNUM)) {
    return QDMI_ERROR_BADSTATE;
  }
  ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_JOB_PROPERTY_PROGRAMSNUM, size_t,
                            programs_.size(), prop, size, value, sizeRet)
  if (retrieved_ && !programSet_) {
    ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_JOB_PROPERTY_SHOTSNUM, size_t, shots_,
                              prop, size, value, sizeRet)
    return QDMI_ERROR_NOTSUPPORTED;
  }
  ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_JOB_PROPERTY_PROGRAMFORMAT,
                            QDMI_Program_Format, format_, prop, size, value,
                            sizeRet)
  ADD_SINGLE_VALUE_PROPERTY(QDMI_DEVICE_JOB_PROPERTY_SHOTSNUM, size_t, shots_,
                            prop, size, value, sizeRet)

  return QDMI_ERROR_NOTSUPPORTED;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::effectiveReservationArn() const
    -> const std::string& {
  return reservationArn_.empty() && !retrieved_ ? session_->getReservationArn()
                                                : reservationArn_;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::submit() -> QDMI_STATUS try {
  std::string localS3Uri;
  std::string localReservationArn;
  size_t localShots = 0;
  if (const auto result = session_->fetchDeviceArchitecture(false);
      result != QDMI_SUCCESS) {
    return result;
  }
  std::shared_ptr<amazon::braket::qdmi::DeviceArchitecture> architecture;
  {
    const std::scoped_lock lock(session_->cachedArchitectureMutex_);
    architecture = session_->cachedArchitecture_;
  }
  {
    const std::scoped_lock<std::mutex> lock(jobMutex_);
    if (retrieved_ || submitting_) {
      return QDMI_ERROR_BADSTATE;
    }
    if (status_.load() != QDMI_JOB_STATUS_CREATED) {
      return QDMI_ERROR_BADSTATE;
    }
    if (programs_.empty() || session_->getDeviceArn().empty()) {
      return QDMI_ERROR_BADSTATE;
    }
    // setPrograms rejects replacements once submission starts.
    submitting_ = true;
    localS3Uri = jobS3Uri_;
    localReservationArn = effectiveReservationArn();
    localShots = shots_ * programs_.size();
  }

  // Time adaptation separately and reject non-native programs before dispatch.
  std::vector<std::string> adaptedSources(programs_.size());
  {
    const braket_study_trace::Span adaptTrace{"adapt_programs", session_, this};
    const bool requireVerbatim = amazon::braket::qdmi::detail::getEnvironment(
                                     "QDMI_STUDY_REQUIRE_VERBATIM") == "1";
    for (size_t i = 0; i < programs_.size(); ++i) {
      auto adapted = adaptProgram(programs_[i].source, *architecture, this, i,
                                  requireVerbatim);
      if (!adapted) {
        const std::scoped_lock lock(jobMutex_);
        submitting_ = false;
        return QDMI_ERROR_NOTSUPPORTED;
      }
      adaptedSources[i] = std::move(*adapted);
    }
  }
  braket_study_trace::Span payloadTrace{"serialize_request", session_, this};

  Aws::Braket::Model::CreateQuantumTaskRequest request;
  request.SetDeviceArn(session_->getDeviceArn());
  request.SetShots(static_cast<int64_t>(localShots));

  const auto makeProgram = [this, &adaptedSources](const size_t i) {
    auto& input = programs_[i];
    auto source = std::move(adaptedSources[i]);
    Aws::Utils::Json::JsonValue header;
    header.WithString("name", "braket.ir.openqasm.program")
        .WithString("version", "1");
    Aws::Utils::Json::JsonValue program;
    program.WithObject("braketSchemaHeader", std::move(header))
        .WithString("source", source);
    if (programSet_ && source != input.source) {
      input.adaptedSource = std::move(source);
    }
    return program;
  };
  Aws::Utils::Json::JsonValue actionJson;
  if (!programSet_) {
    actionJson = makeProgram(0);
  } else {
    Aws::Utils::Array<Aws::Utils::Json::JsonValue> programs(programs_.size());
    for (size_t i = 0; i < programs_.size(); ++i) {
      programs[i] = makeProgram(i);
    }
    Aws::Utils::Json::JsonValue header;
    header.WithString("name", "braket.ir.openqasm.program_set")
        .WithString("version", "1");
    actionJson.WithObject("braketSchemaHeader", std::move(header))
        .WithArray("programs", std::move(programs));
  }

  auto serialized = actionJson.View().WriteCompact();
  const auto actionSize = static_cast<int64_t>(serialized.size());
  request.SetAction(std::move(serialized));
  payloadTrace.finish(actionSize);

  AMAZON_BRAKET_QDMI_Device_Session_impl_d::S3Destination destination;
  const auto destinationStatus =
      session_->resolveS3Destination(localS3Uri, destination);
  if (destinationStatus != QDMI_SUCCESS) {
    const std::scoped_lock<std::mutex> lock(jobMutex_);
    submitting_ = false;
    status_.store(QDMI_JOB_STATUS_FAILED);
    return destinationStatus;
  }
  request.SetOutputS3Bucket(destination.bucket);
  request.SetOutputS3KeyPrefix(destination.prefix);

  // Attach reservation ARN when provided (routes task into a reserved window).
  // A job-level reservation overrides the session default.
  if (!localReservationArn.empty()) {
    Aws::Braket::Model::Association reservation;
    reservation.SetArn(localReservationArn);
    reservation.SetType(
        Aws::Braket::Model::AssociationType::RESERVATION_TIME_WINDOW_ARN);
    request.AddAssociations(reservation);
  }

  {
    const std::scoped_lock lock(session_->jobsMutex_);
    if (!session_->pollTimer_.joinable()) {
      session_->pollTimer_ =
          std::jthread([session = session_](const std::stop_token& stop) {
            session->pollPendingJobs(stop);
          });
    }
    if (session_->submissionExecutor_ == nullptr) {
      /// Bound HTTP concurrency, not the number of remote QuantumTasks.
      session_->submissionExecutor_ =
          std::make_unique<Aws::Utils::Threading::PooledThreadExecutor>(8);
    }
  }

  prefetchMutex_ = std::make_shared<std::shared_mutex>();
  const auto submission =
      std::make_shared<std::packaged_task<void(std::int64_t)>>(
          [this, request = std::move(request)](std::int64_t queuedAt) {
            if (queuedAt != 0) {
              const auto dequeuedAt = braket_study_trace::now();
              braket_study_trace::Span{"submission_executor_delay", session_,
                                       this}
                  .finishDelay(queuedAt, dequeuedAt);
            }
            auto result = QDMI_SUCCESS;
            try {
              {
                const std::scoped_lock lock(jobMutex_);
                if (status_.load() == QDMI_JOB_STATUS_CANCELED) {
                  return;
                }
                submissionStarted_ = true;
              }
              if (const auto path =
                      amazon::braket::qdmi::detail::getEnvironment(
                          "QDMI_STUDY_WIRE_PROGRAMS");
                  path && !path->empty()) {
                // Capture the exact action, one complete request per line.
                static std::mutex wireMutex;
                const std::scoped_lock lock(wireMutex);
                std::ofstream output(*path, std::ios::app);
                output.exceptions(std::ios::failbit | std::ios::badbit);
                output << request.GetAction() << '\n';
                output.close();
              }
              const auto outcome = [&] {
                const braket_study_trace::Span requestTrace{
                    "braket.CreateQuantumTask", session_, this};
                return session_->getClient()->CreateQuantumTask(request);
              }();
              if (!outcome.IsSuccess()) {
                result = mapBraketServiceError(outcome.GetError(),
                                               "Braket CreateQuantumTask");
              } else {
                {
                  const std::scoped_lock lock(jobMutex_);
                  taskArn_ = outcome.GetResult().GetQuantumTaskArn();
                }
                braket_study_trace::accepted(session_, this, taskArn_);
                startPrefetch();
              }
            } catch (...) {
              result = statusFromCurrentException();
            }
            const std::scoped_lock lock(jobMutex_);
            submissionError_.store(result);
            if (result != QDMI_SUCCESS) {
              status_.store(QDMI_JOB_STATUS_FAILED);
            }
            submitting_ = false;
          });
  {
    const std::scoped_lock lock(jobMutex_);
    jobHandle_ = submission->get_future().share();
    status_.store(QDMI_JOB_STATUS_SUBMITTED);
    const auto queuedAt =
        braket_study_trace::stream() != nullptr ? braket_study_trace::now() : 0;
    if (!session_->submissionExecutor_->Submit([submission, queuedAt] {
          (*submission)(queuedAt);
          // The submission is complete, so no caller waits for this write.
          braket_study_trace::flush();
        })) {
      jobHandle_ = {};
      submitting_ = false;
      submissionError_.store(QDMI_ERROR_FATAL);
      status_.store(QDMI_JOB_STATUS_FAILED);
      return QDMI_ERROR_FATAL;
    }
  }
  return QDMI_SUCCESS;
} catch (...) {
  const auto result = statusFromCurrentException();
  const std::scoped_lock lock(jobMutex_);
  submitting_ = false;
  submissionError_.store(result);
  status_.store(QDMI_JOB_STATUS_FAILED);
  return result;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::cancel() -> QDMI_STATUS try {
  {
    const std::scoped_lock lock(jobMutex_);
    if (submitting_ && !submissionStarted_ &&
        status_.load() == QDMI_JOB_STATUS_SUBMITTED) {
      status_.store(QDMI_JOB_STATUS_CANCELED);
      submitting_ = false;
      return QDMI_SUCCESS;
    }
  }
  /// An in-flight CreateQuantumTask must yield its ARN before remote cancel.
  if (const auto result = awaitSubmission(); result != QDMI_SUCCESS) {
    return result;
  }
  QDMI_Job_Status currentStatus = QDMI_JOB_STATUS_CREATED;
  {
    const std::scoped_lock<std::mutex> lock(jobMutex_);
    if (submitting_) {
      return QDMI_ERROR_BADSTATE;
    }
    currentStatus = status_.load();

    if (currentStatus == QDMI_JOB_STATUS_CREATED) {
      status_.store(QDMI_JOB_STATUS_CANCELED);
      return QDMI_SUCCESS;
    }
  }

  if (currentStatus != QDMI_JOB_STATUS_SUBMITTED &&
      currentStatus != QDMI_JOB_STATUS_QUEUED &&
      currentStatus != QDMI_JOB_STATUS_RUNNING) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }

  // Amazon Braket CancelQuantumTask API Call

  //
  // AWS SDK Usage:
  // 1. Create CancelQuantumTaskRequest with taskArn
  // 2. Call BraketClient::CancelQuantumTask()
  // 3. Task transitions to CANCELLING (transitional state)
  // 4. Task eventually reaches terminal state: CANCELLED, COMPLETED, or FAILED
  //
  // Important Notes:
  // - AWS accepts cancellation while a task is CREATED, QUEUED, or RUNNING
  // - Remote AWS CREATED maps to QDMI SUBMITTED because the task is no longer
  //   locally configurable
  // - Cannot cancel COMPLETED or FAILED tasks
  // - After successful cancel request, task enters CANCELLING state
  // - Final outcome depends on race conditions:
  //   * CANCELLED: Cancellation succeeded (standard path)
  //   * COMPLETED: Task finished before cancellation took effect
  //   * FAILED: Task failed while cancellation was in flight
  // - Some devices may not support mid-execution cancellation
  //
  // After cancellation request:
  // - Call check() repeatedly; it returns the last known status while
  //   CANCELLING and updates to the terminal state once AWS resolves it

  std::string localTaskArn;
  {
    const std::scoped_lock<std::mutex> lock(jobMutex_);
    localTaskArn = taskArn_;
  }
  if (localTaskArn.empty()) {
    return QDMI_ERROR_BADSTATE;
  }

  Aws::Braket::Model::CancelQuantumTaskRequest request;
  request.SetQuantumTaskArn(localTaskArn);

  braket_study_trace::Span requestTrace{"braket.CancelQuantumTask", session_,
                                        this};
  const auto outcome = session_->getClient()->CancelQuantumTask(request);
  requestTrace.finish();
  if (!outcome.IsSuccess()) {
    return mapBraketServiceError(outcome.GetError(),
                                 "Braket CancelQuantumTask");
  }

  // Cancellation request succeeded - task is now in CANCELLING state.
  // Do NOT set status to CANCELED here; check() will report the last known
  // status while CANCELLING and update to the terminal state once resolved.

  return QDMI_SUCCESS;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::updateFromTask(
    const Aws::Braket::Model::GetQuantumTaskResult& task,
    QDMI_Job_Status* status, std::optional<size_t>* queuePosition) const
    -> QDMI_STATUS {
  const std::scoped_lock<std::mutex> lock(jobMutex_);
  if (!task.GetOutputS3Bucket().empty() &&
      !task.GetOutputS3Directory().empty()) {
    outputS3Bucket_ = task.GetOutputS3Bucket();
    outputS3Directory_ = task.GetOutputS3Directory();
  }
  switch (task.GetStatus()) {
  case Aws::Braket::Model::QuantumTaskStatus::CREATED:
    *status = QDMI_JOB_STATUS_SUBMITTED;
    break;
  case Aws::Braket::Model::QuantumTaskStatus::QUEUED:
    *status = QDMI_JOB_STATUS_QUEUED;
    if (const auto& queueInfo = task.GetQueueInfo();
        queuePosition != nullptr && queueInfo.PositionHasBeenSet()) {
      *queuePosition = amazon::braket::qdmi::detail::parseQueueValue(
          queueInfo.GetPosition());
    }
    break;
  case Aws::Braket::Model::QuantumTaskStatus::RUNNING:
    *status = QDMI_JOB_STATUS_RUNNING;
    break;
  case Aws::Braket::Model::QuantumTaskStatus::COMPLETED:
    *status = QDMI_JOB_STATUS_DONE;
    break;
  case Aws::Braket::Model::QuantumTaskStatus::FAILED:
    *status = QDMI_JOB_STATUS_FAILED;
    break;
  case Aws::Braket::Model::QuantumTaskStatus::CANCELLED:
    *status = QDMI_JOB_STATUS_CANCELED;
    break;
  case Aws::Braket::Model::QuantumTaskStatus::CANCELLING:
    *status = status_.load();
    return QDMI_SUCCESS;
  case Aws::Braket::Model::QuantumTaskStatus::NOT_SET:
  default:
    return QDMI_ERROR_FATAL;
  }
  if (*status == QDMI_JOB_STATUS_DONE || *status == QDMI_JOB_STATUS_FAILED ||
      *status == QDMI_JOB_STATUS_CANCELED) {
    braket_study_trace::terminal(taskArn_, task);
  }
  status_.store(*status);
  return QDMI_SUCCESS;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::check(QDMI_Job_Status* status) const
    -> QDMI_STATUS {
  return refreshStatus(status, nullptr);
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::refreshStatus(
    QDMI_Job_Status* status, std::optional<size_t>* queuePosition,
    const WaitClock::time_point deadline, const Poll poll) const -> QDMI_STATUS
    try {
  // Flush after the span and both locks.
  const braket_study_trace::FlushScope flushScope;
  const braket_study_trace::Span trace(
      "refresh_status", session_, this, -1,
      {
          {"queuePosition", queuePosition != nullptr},
      });
  if (status == nullptr) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  if (const auto result = submissionError_.load(); result != QDMI_SUCCESS) {
    *status = status_.load();
    return result;
  }

  // Serialize polls with prefetch without letting it extend a finite wait.
  const bool timed = deadline != WaitClock::time_point::max();
  const bool prefetch = poll == Poll::PREFETCH;
  std::unique_lock statusLock(statusMutex_, std::defer_lock);
  if (prefetch) {
    // Leave status requests to an active foreground waiter.
    constexpr auto noWait = std::chrono::seconds::zero();
    if (!statusLock.try_lock() || WaitClock::now() < nextPoll_ ||
        (pendingPoll_.valid() &&
         pendingPoll_.wait_for(noWait) != std::future_status::ready)) {
      pollAgain_.store(true);
      *status = status_.load();
      return QDMI_SUCCESS;
    }
  } else if (!timed) {
    statusLock.lock();
  } else if (!statusLock.try_lock_until(deadline) ||
             WaitClock::now() >= deadline) {
    return QDMI_ERROR_TIMEOUT;
  }
  const auto current = status_.load();
  if (current == QDMI_JOB_STATUS_DONE || current == QDMI_JOB_STATUS_FAILED ||
      current == QDMI_JOB_STATUS_CANCELED) {
    *status = current;
    return submissionError_.load();
  }
  std::string localTaskArn;
  {
    const std::scoped_lock lock(jobMutex_);
    localTaskArn = taskArn_;
  }
  if (localTaskArn.empty()) {
    *status = status_.load();
    return submissionError_.load();
  }

  Aws::Braket::Model::GetQuantumTaskRequest request;
  request.SetQuantumTaskArn(localTaskArn);
  if (queuePosition != nullptr) {
    request.AddAdditionalAttributeNames(
        Aws::Braket::Model::QuantumTaskAdditionalAttributeName::QueueInfo);
  }

  // With a deadline this covers the wait for a read that is already in flight.
  braket_study_trace::Span requestTrace{
      "braket.GetQuantumTask",
      session_,
      this,
      -1,
      {{"wait", poll == Poll::WAIT}, {"prefetch", prefetch}}};
  // A timed-out wait leaves one read in flight. Join it before polling again.
  const auto* client = session_->getClient();
  if (timed && !pendingPoll_.valid()) {
    pendingPoll_ = client->GetQuantumTaskCallable(request);
  }
  if (timed && pendingPoll_.wait_until(deadline) != std::future_status::ready) {
    return QDMI_ERROR_TIMEOUT;
  }
  if (queuePosition != nullptr && pendingPoll_.valid()) {
    // A previous wait did not request queue information.
    pendingPoll_.get();
  }
  auto outcome = pendingPoll_.valid() ? pendingPoll_.get()
                                      : client->GetQuantumTask(request);
  requestTrace.finish(0, outcome.IsSuccess()
                             ? outcome.GetResult().GetStatus()
                             : Aws::Braket::Model::QuantumTaskStatus::NOT_SET);
  if (!outcome.IsSuccess()) {
    return mapBraketServiceError(outcome.GetError(), "Braket GetQuantumTask");
  }

  const auto result =
      updateFromTask(outcome.GetResult(), status, queuePosition);
  if (result == QDMI_SUCCESS) {
    // Leave polls to an active waiter. Without one, skip the next timer
    // tick while a ProgramSet is queued and has no results to prefetch.
    const bool backoff =
        (poll == Poll::WAIT && !timed) ||
        (prefetch && programSet_ && *status == QDMI_JOB_STATUS_QUEUED);
    nextPoll_ =
        WaitClock::now() + (backoff ? BACKGROUND_INTERVAL : POLL_INTERVAL);
    if (prefetch) {
      pollAgain_.store(*status == QDMI_JOB_STATUS_QUEUED ||
                       *status == QDMI_JOB_STATUS_RUNNING ||
                       *status == QDMI_JOB_STATUS_SUBMITTED);
    } else if (*status == QDMI_JOB_STATUS_RUNNING && current != *status &&
               programSet_ && pollAgain_.load()) {
      // Start the first scan now and leave the timer armed for later results.
      enqueue([this] { scanResults(false); });
    } else if (*status == QDMI_JOB_STATUS_DONE && pollAgain_.exchange(false)) {
      startPrefetch(0);
    }
  }
  return result;
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::wait(const size_t timeout) const
    -> QDMI_STATUS try {
  struct WaitContext {
    const AMAZON_BRAKET_QDMI_Device_Job_impl_d* job;
    std::unique_lock<std::timed_mutex> fastWait;
  } context{
      .job = this,
      .fastWait = std::unique_lock(session_->fastWait_, std::defer_lock),
  };
  const amazon::braket::qdmi::detail::JobWaitFunctions functions{
      .context = &context,
      .checkStatus =
          [](void* rawContext, QDMI_Job_Status* status,
             const WaitClock::time_point deadline) {
            const auto* waitContext =
                static_cast<const WaitContext*>(rawContext);
            return waitContext->job->refreshStatus(status, nullptr, deadline,
                                                   Poll::WAIT);
          },
      .now = [](void*) { return std::chrono::steady_clock::now(); },
      .waitForTurn =
          [](void* rawContext, const WaitClock::time_point until) {
            // Wake a waiting poller as soon as the fast slot is free.
            auto& fastWait = static_cast<WaitContext*>(rawContext)->fastWait;
            if (!fastWait) {
              static_cast<void>(fastWait.try_lock_until(until));
            }
          },
      .sleepFor =
          [](void* rawContext,
             const std::chrono::steady_clock::duration duration) {
            const auto* job = static_cast<const WaitContext*>(rawContext)->job;
            const braket_study_trace::Span sleepTrace{"poll_sleep",
                                                      job->session_, job};
            std::this_thread::sleep_for(duration);
          },
  };
  return wait(timeout, functions);
} catch (...) {
  return statusFromCurrentException();
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::scanResults(
    const bool final) const noexcept -> void try {
  Aws::S3::Model::ListObjectsV2Request request;
  {
    const std::scoped_lock lock(jobMutex_);
    if (final) {
      std::erase_if(earlyResults_, [](const auto& entry) {
        return entry.second.GetETag().empty();
      });
    } else if (status_.load() != QDMI_JOB_STATUS_RUNNING) {
      return;
    }
    if (listFailed_ || outputS3Bucket_.empty() || outputS3Directory_.empty() ||
        (final ? earlyResults_.empty()
               : earlyResults_.size() == 2 * programs_.size())) {
      return;
    }
    request.SetBucket(outputS3Bucket_);
    request.SetPrefix(outputS3Directory_ + "/programs/");
  }
  const auto epoch = session_->prefetchEpoch_.load();
  auto outcome = [&] {
    const braket_study_trace::Span requestTrace{"s3.ListObjectsV2", session_,
                                                this};
    return session_->getS3Client()->ListObjectsV2(request);
  }();
  const std::scoped_lock lock(jobMutex_);
  if (!outcome.IsSuccess() ||
      (!earlyBucket_.empty() && earlyBucket_ != request.GetBucket())) {
    listFailed_ = true;
    earlyResults_.clear();
    return;
  }
  earlyBucket_ = request.GetBucket();
  const auto& objects = outcome.GetResult().GetContents();
  if (final) {
    // Only reuse objects whose contents still match after completion.
    std::erase_if(earlyResults_, [&objects](const auto& entry) {
      return std::ranges::none_of(objects, [&entry](const auto& object) {
        return object.GetKey() == entry.first &&
               object.GetETag() == entry.second.GetETag();
      });
    });
    return;
  }
  if (status_.load() != QDMI_JOB_STATUS_RUNNING ||
      epoch != session_->prefetchEpoch_.load()) {
    return;
  }
  // The layout is a hint. The final manifest selects the actual keys.
  for (const auto& object : objects) {
    if (earlyResults_.size() >= 2 * programs_.size()) {
      break;
    }
    const auto& key = object.GetKey();
    if ((!key.ends_with("/results.json") &&
         !key.ends_with("/executables/0.json")) ||
        !earlyResults_.try_emplace(key).second) {
      continue;
    }
    enqueue([this, key, epoch, bucket = request.GetBucket()] {
      if (epoch != session_->prefetchEpoch_.load()) {
        const std::scoped_lock guard(jobMutex_);
        earlyResults_.erase(key);
        return;
      }
      if (status_.load() != QDMI_JOB_STATUS_RUNNING) {
        return;
      }
      Aws::S3::Model::GetObjectRequest get;
      get.SetBucket(bucket);
      get.SetKey(key);
      auto result = [&] {
        const braket_study_trace::Span requestTrace{
            "s3.GetObject.early",
            session_,
            this,
            -1,
            {{"object", braket_study_trace::objectId(key)}}};
        return session_->getS3Client()->GetObject(get);
      }();
      if (result.IsSuccess()) {
        const std::scoped_lock guard(jobMutex_);
        if (!listFailed_ && status_.load() == QDMI_JOB_STATUS_RUNNING) {
          earlyResults_.at(key) = result.GetResultWithOwnership();
        }
      }
    });
  }
} catch (...) {
  const std::scoped_lock lock(jobMutex_);
  listFailed_ = true;
  earlyResults_.clear();
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::readResultJson(
    const std::string& relativePath, Aws::Utils::Json::JsonValue& json,
    bool* missingKey, std::ptrdiff_t programIndex) const -> QDMI_STATUS {
  Aws::S3::Model::GetObjectRequest request;
  {
    const std::scoped_lock lock(jobMutex_);
    if (outputS3Bucket_.empty() || outputS3Directory_.empty()) {
      return QDMI_ERROR_BADSTATE;
    }
    request.SetBucket(outputS3Bucket_);
    request.SetKey(outputS3Directory_ + "/" + relativePath);
  }
  if (resultManifest_ && resultManifest_->View().ValueExists("s3Location")) {
    const auto location = resultManifest_->View().GetArray("s3Location");
    if (location.GetLength() != 2 || !location[0].IsString() ||
        !location[1].IsString()) {
      return QDMI_ERROR_FATAL;
    }
    request.SetBucket(location[0].AsString());
    request.SetKey(location[1].AsString() + "/" + relativePath);
  }
  auto outcome = [&]() -> Aws::S3::Model::GetObjectOutcome {
    if (programSet_) {
      const std::scoped_lock lock(jobMutex_);
      if (request.GetBucket() == earlyBucket_) {
        if (const auto entry = earlyResults_.extract(request.GetKey());
            !entry.empty()) {
          // A result read while the task was running; no request is made now.
          braket_study_trace::Span{
              "early_result_reused",
              session_,
              this,
              programIndex,
              {{"object", braket_study_trace::objectId(request.GetKey())}}}
              .finish();
          return std::move(entry.mapped());
        }
      }
    }
    const braket_study_trace::Span requestTrace{"s3.GetObject", session_, this,
                                                programIndex};
    return session_->getS3Client()->GetObject(request);
  }();
  if (!outcome.IsSuccess()) {
    if (missingKey != nullptr &&
        outcome.GetError().GetErrorType() == Aws::S3::S3Errors::NO_SUCH_KEY) {
      *missingKey = true;
      return QDMI_ERROR_NOTFOUND;
    }
    return mapS3ServiceError(outcome.GetError(), "S3 GetObject");
  }
  const braket_study_trace::Span decodeTrace{"parse_result_json", session_,
                                             this, programIndex};
  json = Aws::Utils::Json::JsonValue(outcome.GetResult().GetBody());
  return json.WasParseSuccessful() && json.View().IsObject() ? QDMI_SUCCESS
                                                             : QDMI_ERROR_FATAL;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::resolveResultJson(
    Aws::Utils::Json::JsonView& value, Aws::Utils::Json::JsonValue& json,
    const std::string& directory, std::ptrdiff_t programIndex) const
    -> QDMI_STATUS {
  if (value.IsString()) {
    if (const auto result = readResultJson(directory + value.AsString(), json,
                                           nullptr, programIndex);
        result != QDMI_SUCCESS) {
      return result;
    }
    value = json.View();
  }
  return value.IsObject() ? QDMI_SUCCESS : QDMI_ERROR_FATAL;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::fetchResultManifest() const
    -> QDMI_STATUS {
  const auto status = status_.load();
  if (status != QDMI_JOB_STATUS_DONE &&
      (!programSet_ || (status != QDMI_JOB_STATUS_FAILED &&
                        status != QDMI_JOB_STATUS_CANCELED))) {
    return QDMI_ERROR_BADSTATE;
  }
  if (status == QDMI_JOB_STATUS_CANCELED) {
    const std::scoped_lock lock(jobMutex_);
    if (!retrieved_ && !submissionStarted_) {
      programStatuses_.assign(programs_.size(), QDMI_JOB_STATUS_CANCELED);
      return QDMI_SUCCESS;
    }
  }
  if (!resultManifest_) {
    const braket_study_trace::Span trace{"fetch_result_manifest", session_,
                                         this};
    if (programSet_) {
      scanResults(true);
    }
    Aws::Utils::Json::JsonValue manifest;
    bool missingKey = false;
    if (const auto result = readResultJson(
            "results.json", manifest,
            status == QDMI_JOB_STATUS_CANCELED ? &missingKey : nullptr);
        result != QDMI_SUCCESS) {
      if (missingKey) {
        programStatuses_.assign(programs_.size(), QDMI_JOB_STATUS_CANCELED);
        return QDMI_SUCCESS;
      }
      return result;
    }
    resultManifest_ = std::move(manifest);
    if (status == QDMI_JOB_STATUS_CANCELED) {
      programStatuses_.clear();
    }
  }
  if (!programSet_ || !programStatuses_.empty()) {
    return QDMI_SUCCESS;
  }
  const auto root = resultManifest_->View();
  if (!root.ValueExists("taskMetadata") ||
      !root.ValueExists("programResults") ||
      !root.GetObject("programResults").IsListType()) {
    return QDMI_ERROR_FATAL;
  }
  const auto references = root.GetArray("programResults");
  if (references.GetLength() != programs_.size()) {
    return QDMI_ERROR_FATAL;
  }
  Aws::Utils::Json::JsonValue metadataFile;
  auto metadata = root.GetObject("taskMetadata");
  if (const auto result = resolveResultJson(metadata, metadataFile);
      result != QDMI_SUCCESS) {
    return result;
  }
  if (!metadata.ValueExists("programMetadata") ||
      !metadata.GetObject("programMetadata").IsListType()) {
    return QDMI_ERROR_FATAL;
  }
  const auto programs = metadata.GetArray("programMetadata");
  if (programs.GetLength() != programs_.size()) {
    return QDMI_ERROR_FATAL;
  }
  std::vector<QDMI_Job_Status> statuses;
  statuses.reserve(programs_.size());
  for (size_t i = 0; i < programs.GetLength(); ++i) {
    if (!programs[i].ValueExists("executables") ||
        !programs[i].GetObject("executables").IsListType()) {
      return QDMI_ERROR_FATAL;
    }
    const auto executables = programs[i].GetArray("executables");
    if (executables.GetLength() != 1 || !executables[0].IsObject()) {
      return QDMI_ERROR_FATAL;
    }
    programs_[i].reference = references[i];
    const auto executable = executables[0];
    if (executable.ValueExists("failureReason")) {
      statuses.push_back(QDMI_JOB_STATUS_FAILED);
    } else if (executable.ValueExists("status") &&
               executable.GetString("status") == "CANCELLED") {
      statuses.push_back(QDMI_JOB_STATUS_CANCELED);
    } else if (executable.GetAllObjects().empty()) {
      statuses.push_back(QDMI_JOB_STATUS_DONE);
    } else {
      return QDMI_ERROR_FATAL;
    }
  }
  programStatuses_ = std::move(statuses);
  return QDMI_SUCCESS;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::fetchMeasurements(
    const size_t programIndex) const -> QDMI_STATUS {
  const braket_study_trace::Span trace{
      "materialize_result", session_, this,
      static_cast<std::ptrdiff_t>(programIndex)};
  {
    const std::scoped_lock lock(resultsMutex_);
    if (const auto result = fetchResultManifest(); result != QDMI_SUCCESS) {
      return result;
    }
    if (programSet_ && !prefetchStarted_) {
      prefetchStarted_ = true;
      // Work back toward callers reading programs in input order.
      for (size_t i = programStatuses_.size(); i-- > 0;) {
        if (i != programIndex && programStatuses_[i] == QDMI_JOB_STATUS_DONE) {
          startPrefetch(i);
        }
      }
    }
    if (programSet_ && programStatuses_[programIndex] != QDMI_JOB_STATUS_DONE) {
      return QDMI_ERROR_BADSTATE;
    }
  }
  auto& cached = programs_[programIndex];
  auto root = resultManifest_->View();
  Aws::Utils::Json::JsonValue programFile;
  Aws::Utils::Json::JsonValue executableFile;
  std::string returnedSource;
  std::string_view source;
  if (programSet_) {
    const auto indexInSet = static_cast<std::ptrdiff_t>(programIndex);
    auto program = cached.reference;
    std::string directory;
    if (program.IsString()) {
      const auto path = program.AsString();
      if (const auto slash = path.rfind('/'); slash != std::string::npos) {
        directory = path.substr(0, slash + 1);
      }
    }
    if (const auto result =
            resolveResultJson(program, programFile, {}, indexInSet);
        result != QDMI_SUCCESS) {
      return result;
    }
    if (!program.ValueExists("executableResults") ||
        !program.GetObject("executableResults").IsListType()) {
      return QDMI_ERROR_FATAL;
    }
    const auto executables = program.GetArray("executableResults");
    if (executables.GetLength() != 1) {
      return QDMI_ERROR_NOTSUPPORTED;
    }
    root = executables[0];
    if (const auto result =
            resolveResultJson(root, executableFile, directory, indexInSet);
        result != QDMI_SUCCESS) {
      return result;
    }
    auto sourceRef = program.GetObject("source");
    if (sourceRef.IsString() && !retrieved_) {
      source =
          cached.adaptedSource.empty() ? cached.source : cached.adaptedSource;
    } else if (program.ValueExists("source")) {
      Aws::Utils::Json::JsonValue action;
      if (const auto result =
              resolveResultJson(sourceRef, action, directory, indexInSet);
          result != QDMI_SUCCESS) {
        return result;
      }
      if (!sourceRef.ValueExists("source") ||
          !sourceRef.GetObject("source").IsString()) {
        return QDMI_ERROR_FATAL;
      }
      returnedSource = sourceRef.GetString("source");
      source = returnedSource;
    }
    const auto index = root.GetObject("inputsIndex");
    if (!index.IsIntegerType() || index.AsInt64() != 0) {
      return QDMI_ERROR_NOTSUPPORTED;
    }
  }
  if (!root.ValueExists("measurements")) {
    return root.ValueExists("measurementProbabilities")
               ? QDMI_ERROR_NOTSUPPORTED
               : QDMI_ERROR_FATAL;
  }
  cached.measurements =
      amazon::braket::qdmi::parseMeasurementResults(root, source);
  cached.adaptedSource = std::string{};
  return QDMI_SUCCESS;
}

auto AMAZON_BRAKET_QDMI_Device_Job_impl_d::getResults(
    const size_t programIndex, const QDMI_Job_Result result, const size_t size,
    void* data, size_t* sizeRet) const -> QDMI_STATUS try {
  if ((data != nullptr && size == 0) ||
      QDMI_IS_INVALID_ENUM_VALUE(result, QDMI_JOB_RESULT)) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  if (result != QDMI_JOB_RESULT_SHOTS && result != QDMI_JOB_RESULT_HIST_KEYS &&
      result != QDMI_JOB_RESULT_HIST_VALUES) {
    if (sizeRet != nullptr) {
      *sizeRet = 0;
    }
    return QDMI_ERROR_NOTSUPPORTED;
  }

  {
    const std::scoped_lock lock(jobMutex_);
    if (programIndex >= programs_.size()) {
      return QDMI_ERROR_OUTOFRANGE;
    }
    if (status_.load() == QDMI_JOB_STATUS_CREATED) {
      return QDMI_ERROR_BADSTATE;
    }
  }

  auto& cached = programs_[programIndex];
  {
    const std::scoped_lock lock(cached.mutex);
    if (!cached.measurements) {
      if (const auto status = fetchMeasurements(programIndex);
          status != QDMI_SUCCESS) {
        return status;
      }
    }
    if (result != QDMI_JOB_RESULT_SHOTS && !cached.histogram) {
      cached.histogram = cached.measurements->histogram();
    }
  }
  if (result == QDMI_JOB_RESULT_HIST_VALUES) {
    return writeJobData(std::span{cached.histogram->counts}, size, data,
                        sizeRet);
  }
  const auto& text = result == QDMI_JOB_RESULT_SHOTS
                         ? cached.measurements->shots
                         : cached.histogram->keys;
  return writeJobData(std::span{text.c_str(), text.size() + 1}, size, data,
                      sizeRet);
} catch (...) {
  return statusFromCurrentException();
}

// ============================================================================
// C API Implementation
// ============================================================================
// These functions provide the C interface required by QDMI specification.
// They wrap the C++ implementation classes above.

// Global SDK state - must be in same translation unit for safe init/shutdown
// NOLINTBEGIN(cppcoreguidelines-avoid-non-const-global-variables)
namespace {
Aws::SDKOptions gAWSOptions;
bool gAWSInitialized = false;
std::mutex gAWSInitMutex;

// NOLINTEND(cppcoreguidelines-avoid-non-const-global-variables)
} // namespace

/**
 * Initialize the QDMI device library.
 *
 * Must be called once at program startup before any other QDMI functions.
 * Initializes the AWS SDK and sets up the Braket device singleton.
 *
 * Thread-safe: Can be called multiple times, only first call initializes.
 *
 * @return QDMI_SUCCESS on successful initialization
 */
int AMAZON_BRAKET_QDMI_device_initialize() try {
  const braket_study_trace::Span trace{"device_initialize"};
  const std::scoped_lock lock(gAWSInitMutex);
  if (!gAWSInitialized) {
    using Aws::Utils::Logging::LogLevel;
    auto logLevel = LogLevel::Off;
    if (const auto value = amazon::braket::qdmi::detail::getEnvironment(
            AMAZON_BRAKET_QDMI_DEVICE_ENV_LOG_LEVEL);
        value.has_value() && !value->empty()) {
      constexpr std::array levels{
          std::pair{"off", LogLevel::Off},
          std::pair{"fatal", LogLevel::Fatal},
          std::pair{"error", LogLevel::Error},
          std::pair{"warn", LogLevel::Warn},
          std::pair{"info", LogLevel::Info},
          std::pair{"debug", LogLevel::Debug},
          std::pair{"trace", LogLevel::Trace},
      };
      /// NOLINTNEXTLINE(readability-qualified-auto): Portable iterator type.
      const auto match =
          std::ranges::find_if(levels, [&value](const auto& level) {
            return Aws::Utils::StringUtils::CaselessCompare(value->c_str(),
                                                            level.first);
          });
      if (match == levels.end()) {
        std::fputs("Invalid AMAZON_BRAKET_QDMI_LOG_LEVEL; expected off, fatal, "
                   "error, warn, info, debug, or trace.\n",
                   stderr);
        return QDMI_ERROR_INVALIDARGUMENT;
      }
      logLevel = match->second;
    }
    gAWSOptions.loggingOptions.logLevel = logLevel;
    Aws::InitAPI(gAWSOptions);
    gAWSInitialized = true;
  }
  std::ignore = amazon::braket::qdmi::Device::get();
  return QDMI_SUCCESS;
} catch (const std::bad_alloc&) {
  return QDMI_ERROR_OUTOFMEM;
} catch (...) {
  return QDMI_ERROR_FATAL;
}

/**
 * Finalize the QDMI device.
 *
 * Should be called once at program exit after all QDMI resources are freed.
 * Shuts down the AWS SDK and releases global resources.
 *
 * Thread-safe: Can be called multiple times, only first call shuts down.
 *
 * WARNING: After calling finalize(), no other AWS SDK calls should be made.
 * Any sessions or jobs should be freed BEFORE calling this function.
 *
 * @return QDMI_SUCCESS on successful finalization
 */
int AMAZON_BRAKET_QDMI_device_finalize() try {
  const braket_study_trace::FlushScope flushScope{true};
  const braket_study_trace::Span trace{"device_finalize"};
  const std::scoped_lock lock(gAWSInitMutex);
  if (gAWSInitialized) {
    amazon::braket::qdmi::Device::get().clear();
    Aws::ShutdownAPI(gAWSOptions);
    gAWSInitialized = false;
  }
  return QDMI_SUCCESS;
} catch (...) {
  return QDMI_ERROR_FATAL;
}

/**
 * Allocate a new device session.
 *
 * Creates a new session object that can be used to interact with an Amazon
 * Braket device. The session must be initialized with
 * AMAZON_BRAKET_QDMI_device_session_init() before use.
 *
 * @param session Pointer to receive the allocated session handle
 * @return QDMI_SUCCESS on successful allocation, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_session_alloc(
    AMAZON_BRAKET_QDMI_Device_Session* session) {
  const braket_study_trace::Span trace{"session_alloc"};
  return amazon::braket::qdmi::Device::get().sessionAlloc(session);
}

/**
 * Initialize a device session.
 *
 * Configures the Amazon Braket client. Device properties are fetched lazily on
 * the first property query or job submission. The session must be configured
 * with a device ARN using
 * AMAZON_BRAKET_QDMI_device_session_set_parameter() before initialization.
 *
 * @param session The session handle to initialize
 * @return QDMI_SUCCESS on successful initialization, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_session_init(
    AMAZON_BRAKET_QDMI_Device_Session session) {
  const braket_study_trace::Span trace{"session_init", session};
  return session == nullptr ? QDMI_ERROR_INVALIDARGUMENT : session->init();
}

/**
 * Free a device session.
 *
 * Releases local resources associated with the session (memory, BraketClient).
 * All jobs created from this session should be freed before freeing the
 * session.
 *
 * AWS Braket Note: This only frees local C++ objects. AWS SDK clients and
 * their auth connections are cleaned up, but no AWS infrastructure cleanup
 * is needed (Braket is fully managed/serverless).
 *
 * @param session The session handle to free
 */
void AMAZON_BRAKET_QDMI_device_session_free(
    AMAZON_BRAKET_QDMI_Device_Session session) {
  const braket_study_trace::FlushScope flushScope{true};
  const braket_study_trace::Span trace{"session_free", session};
  amazon::braket::qdmi::Device::get().sessionFree(session);
}

/**
 * Set a session parameter.
 *
 * Configures session-level parameters before initialization. All parameters
 * must be set BEFORE calling AMAZON_BRAKET_QDMI_device_session_init().
 *
 * Required Parameters:
 * - QDMI_DEVICE_SESSION_PARAMETER_BACKEND: Device ARN (string)
 *   **REQUIRED**
 *   Format: `arn:aws:braket:{region}::device/{type}/{provider}/{device-name}`
 *   Example: "arn:aws:braket:::device/quantum-simulator/amazon/<sim-name>"
 *            "arn:aws:braket:eu-north-1::device/qpu/<vendor>/<device-name>"
 *
 * AWS authentication is resolved by the AWS SDK default credential provider
 * chain. Generic QDMI credential parameters are not supported.
 *
 * Optional Parameters:
 * - QDMI_DEVICE_SESSION_PARAMETER_REQUESTTIMEOUT: Positive uint64_t
 * milliseconds
 * - AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION: AWS region override
 *   (string)
 *   If not set, region is extracted from ARN. Example: "us-east-1",
 * "eu-north-1"
 *
 * Unsupported QDMI authentication parameters:
 * - QDMI_DEVICE_SESSION_PARAMETER_AUTHFILE
 * - QDMI_DEVICE_SESSION_PARAMETER_AUTHURL
 * - QDMI_DEVICE_SESSION_PARAMETER_USERNAME
 * - QDMI_DEVICE_SESSION_PARAMETER_PASSWORD
 * - QDMI_DEVICE_SESSION_PARAMETER_TOKEN
 *
 * @param session The session handle
 * @param param The parameter to set
 * @param size Size of the value in bytes (must include null terminator for
 * strings)
 * @param value Pointer to the parameter value (must be null-terminated for
 * strings), or NULL with size 0 to query parameter support
 * @return QDMI_SUCCESS on success or when a supported parameter is queried with
 * value NULL and size 0
 * @return QDMI_ERROR_INVALIDARGUMENT if value and size are inconsistent or a
 * string is not terminated exactly at size - 1
 * @return QDMI_ERROR_BADSTATE if session is already initialized
 * @return QDMI_ERROR_NOTSUPPORTED if parameter is not supported
 */
int AMAZON_BRAKET_QDMI_device_session_set_parameter(
    AMAZON_BRAKET_QDMI_Device_Session session,
    QDMI_Device_Session_Parameter param, const size_t size, const void* value) {
  const braket_study_trace::Span trace("session_set_parameter", session,
                                       nullptr, -1,
                                       {{"param", param}, {"size", size}});
  return session == nullptr ? QDMI_ERROR_INVALIDARGUMENT
                            : session->setParameter(param, size, value);
}

/**
 * Query a device property.
 *
 * Retrieves device-level properties such as qubit count, connectivity,
 * available gates, and device name. The session must be initialized before
 * querying properties.
 *
 * The first architecture query fetches device capabilities from Amazon Braket.
 * Status and queue queries refresh mutable values. Local and unsupported
 * properties do not require a request.
 *
 * @param session The session handle
 * @param prop The property to query
 * @param size Size of the output buffer in bytes
 * @param value Pointer to output buffer (can be NULL to query size)
 * @param sizeRet Pointer to receive required size (can be NULL)
 * @return QDMI_SUCCESS on success, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_session_query_device_property(
    AMAZON_BRAKET_QDMI_Device_Session session, const QDMI_Device_Property prop,
    const size_t size, void* value, size_t* sizeRet) {
  const braket_study_trace::Span trace("session_query_device_property", session,
                                       nullptr, -1,
                                       {
                                           {"prop", prop},
                                           {"size", size},
                                           {"sizeOnly", value == nullptr},
                                       });
  return session == nullptr
             ? QDMI_ERROR_INVALIDARGUMENT
             : session->queryDeviceProperty(prop, size, value, sizeRet);
}

/**
 * Create a new device job.
 *
 * Allocates a new job object that can be configured with quantum circuit
 * and execution parameters before submission to Amazon Braket.
 *
 * Device availability is validated by Amazon Braket during task submission.
 *
 * @param session The session handle
 * @param job Pointer to receive the allocated job handle
 * @return QDMI_SUCCESS on successful creation, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_session_create_device_job(
    AMAZON_BRAKET_QDMI_Device_Session session,
    AMAZON_BRAKET_QDMI_Device_Job* job) {
  const braket_study_trace::Span trace{"session_create_device_job", session};
  return session == nullptr ? QDMI_ERROR_INVALIDARGUMENT
                            : session->createDeviceJob(job);
}

int AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id(
    AMAZON_BRAKET_QDMI_Device_Session session, const char* jobId,
    AMAZON_BRAKET_QDMI_Device_Job* job) {
  const braket_study_trace::FlushScope flushScope;
  const braket_study_trace::Span trace{"session_retrieve_device_job_by_id",
                                       session};
  return session == nullptr ? QDMI_ERROR_INVALIDARGUMENT
                            : session->openDeviceJob(jobId, job);
}

/**
 * Free a device job.
 *
 * Releases local resources associated with the job (memory, cached results).
 *
 * AWS Braket Note: This only frees local C++ objects. AWS automatically
 * releases compute resources when the quantum task completes. Task metadata
 * remains in AWS history and cannot be manually deleted.
 *
 * To stop a running task, call AMAZON_BRAKET_QDMI_device_job_cancel() before
 * freeing.
 *
 * @param job The job handle to free
 */
void AMAZON_BRAKET_QDMI_device_job_free(AMAZON_BRAKET_QDMI_Device_Job job) {
  const braket_study_trace::FlushScope flushScope{true};
  const braket_study_trace::Span trace{"job_free", nullptr, job};
  if (job != nullptr) {
    job->getSession()->freeDeviceJob(job);
  }
}

/**
 * Set a job parameter.
 *
 * Configures job-level parameters.
 *
 * Optional parameters:
 * - QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM: Number of measurement shots (default:
 * 100)
 * - AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI: Complete S3 result
 *   destination, for example "s3://my-bucket/my-prefix". If omitted, the
 *   provider uses AMZN_BRAKET_TASK_RESULTS_S3_URI and then the standard Braket
 *   regional result bucket with the "tasks" prefix.
 *
 * @param job The job handle
 * @param param The parameter to set
 * @param size Size of the value in bytes (must include the null terminator for
 * string parameters)
 * @param value Pointer to the parameter value, or NULL with size 0 to query
 * parameter support
 * @return QDMI_SUCCESS on success or when a supported parameter is queried with
 * value NULL and size 0
 * @return QDMI_ERROR_INVALIDARGUMENT if value and size are inconsistent or a
 * string is not terminated exactly at size - 1
 * @return QDMI_ERROR_BADSTATE if the job can no longer be configured
 * @return QDMI_ERROR_NOTSUPPORTED if the parameter or value is not supported
 */
int AMAZON_BRAKET_QDMI_device_job_set_parameter(
    AMAZON_BRAKET_QDMI_Device_Job job, const QDMI_Device_Job_Parameter param,
    const size_t size, const void* value) {
  const braket_study_trace::Span trace("job_set_parameter", nullptr, job, -1,
                                       {{"param", param}, {"size", size}});
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT
                        : job->setParameter(param, size, value);
}

int AMAZON_BRAKET_QDMI_device_job_set_programs(
    AMAZON_BRAKET_QDMI_Device_Job job, const QDMI_Program_Format format,
    const size_t count, const size_t* sizes, const void* const* programs) {
  const braket_study_trace::Span trace("job_set_programs", nullptr, job, -1,
                                       {
                                           {"format", format},
                                           {"count", count},
                                       });
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT
                        : job->setPrograms(format, count, sizes, programs);
}

int AMAZON_BRAKET_QDMI_device_job_get_program(AMAZON_BRAKET_QDMI_Device_Job job,
                                              const size_t programIndex,
                                              const size_t size, void* data,
                                              size_t* sizeRet) {
  const braket_study_trace::Span trace("job_get_program", nullptr, job, -1,
                                       {
                                           {"programIndex", programIndex},
                                           {"size", size},
                                           {"sizeOnly", data == nullptr},
                                       });
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT
                        : job->getProgram(programIndex, size, data, sizeRet);
}

int AMAZON_BRAKET_QDMI_device_job_get_program_status(
    AMAZON_BRAKET_QDMI_Device_Job job, const size_t programIndex,
    QDMI_Job_Status* status) {
  const braket_study_trace::Span trace{
      "job_get_program_status", nullptr, job,
      static_cast<std::ptrdiff_t>(programIndex)};
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT
                        : job->getProgramStatus(programIndex, status);
}

int AMAZON_BRAKET_QDMI_device_job_query_property(
    AMAZON_BRAKET_QDMI_Device_Job job, const QDMI_Device_Job_Property prop,
    const size_t size, void* value, size_t* sizeRet) {
  const braket_study_trace::Span trace("job_query_property", nullptr, job, -1,
                                       {
                                           {"prop", prop},
                                           {"size", size},
                                           {"sizeOnly", value == nullptr},
                                       });
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT
                        : job->queryProperty(prop, size, value, sizeRet);
}

/**
 * Submit a QDMI job to Amazon Braket.
 *
 * Creates and submits a quantum task to Amazon
 * Braket. The QDMI job must have all required parameters set before submission.
 *
 * Note: This submits a QuantumTask, not a hybrid Job. Amazon Braket "Jobs"
 * (hybrid classical-quantum workflows) are not supported by this library.
 *
 * @param job The QDMI job handle to submit
 * @return QDMI_SUCCESS on successful submission, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_job_submit(AMAZON_BRAKET_QDMI_Device_Job job) {
  const braket_study_trace::Span trace{"job_submit", nullptr, job};
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT : job->submit();
}

/**
 * Cancel a submitted QDMI job.
 *
 * Attempts to cancel the underlying quantum task on Amazon Braket.
 * Quantum tasks that have already completed cannot be cancelled.
 *
 * @param job The QDMI job handle to cancel
 * @return QDMI_SUCCESS on successful cancellation, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_job_cancel(AMAZON_BRAKET_QDMI_Device_Job job) {
  const braket_study_trace::Span trace{"job_cancel", nullptr, job};
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT : job->cancel();
}

/**
 * Check the status of a QDMI job.
 *
 * Queries Amazon Braket for the current quantum task status.
 * QDMI status values include CREATED, SUBMITTED, QUEUED, RUNNING, DONE,
 * FAILED, and CANCELED. Amazon Braket CREATED maps to QDMI SUBMITTED because
 * the remote task has already been accepted.
 *
 * @param job The QDMI job handle
 * @param status Pointer to receive the current job status
 * @return QDMI_SUCCESS on successful check, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_job_check(AMAZON_BRAKET_QDMI_Device_Job job,
                                        QDMI_Job_Status* status) {
  const braket_study_trace::FlushScope flushScope;
  const braket_study_trace::Span trace{"job_check_entry", nullptr, job};
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT : job->check(status);
}

/**
 * Wait for a QDMI job to complete.
 *
 * Blocks until the underlying quantum task completes or the timeout expires.
 * Polls the quantum task status periodically. The AWS SDK retries failed calls.
 *
 * @param job The QDMI job handle
 * @param timeout Maximum time to wait in seconds (0 = infinite)
 * @return QDMI_SUCCESS when quantum task completes, QDMI_ERROR_TIMEOUT on
 * timeout
 */
int AMAZON_BRAKET_QDMI_device_job_wait(AMAZON_BRAKET_QDMI_Device_Job job,
                                       const size_t timeout) {
  const braket_study_trace::FlushScope flushScope;
  const braket_study_trace::Span trace("job_wait", nullptr, job, -1,
                                       {{"timeout", timeout}});
  return job == nullptr ? QDMI_ERROR_INVALIDARGUMENT : job->wait(timeout);
}

/**
 * Retrieve results from a completed QDMI job.
 *
 * Downloads quantum task results from S3 and returns them in the requested
 * format. Result types:
 * - QDMI_JOB_RESULT_SHOTS: Comma-separated bitstrings
 * - QDMI_JOB_RESULT_HIST_KEYS: Unique measurement outcomes
 * - QDMI_JOB_RESULT_HIST_VALUES: Counts for each outcome
 *
 * @param job The QDMI job handle
 * @param result The type of result to retrieve
 * @param size Size of the output buffer in bytes
 * @param data Pointer to output buffer (can be NULL to query size)
 * @param sizeRet Pointer to receive required size (can be NULL)
 * @return QDMI_SUCCESS on success, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_job_get_results(AMAZON_BRAKET_QDMI_Device_Job job,
                                              const size_t programIndex,
                                              QDMI_Job_Result result,
                                              const size_t size, void* data,
                                              size_t* sizeRet) {
  const braket_study_trace::Span trace("job_get_results", nullptr, job, -1,
                                       {
                                           {"programIndex", programIndex},
                                           {"result", result},
                                           {"size", size},
                                           {"sizeOnly", data == nullptr},
                                       });
  return job == nullptr
             ? QDMI_ERROR_INVALIDARGUMENT
             : job->getResults(programIndex, result, size, data, sizeRet);
}

/**
 * Query properties of a device site (qubit).
 *
 * Retrieves site-specific properties such as qubit index, connectivity,
 * and calibration data.
 *
 * @param session The session handle
 * @param site The site handle
 * @param prop The property to query
 * @param size Size of the output buffer in bytes
 * @param value Pointer to output buffer (can be NULL to query size)
 * @param sizeRet Pointer to receive required size (can be NULL)
 * @return QDMI_SUCCESS on success, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_session_query_site_property(
    AMAZON_BRAKET_QDMI_Device_Session session, AMAZON_BRAKET_QDMI_Site site,
    QDMI_Site_Property prop, const size_t size, void* value, size_t* sizeRet) {
  const braket_study_trace::Span trace("session_query_site_property", session,
                                       nullptr, -1,
                                       {
                                           {"prop", prop},
                                           {"size", size},
                                           {"sizeOnly", value == nullptr},
                                       });
  if (session == nullptr) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  return session // NOLINT(readability-static-accessed-through-instance)
      ->querySiteProperty(site, prop, size, value, sizeRet);
}

/**
 * Query properties of a quantum operation (gate).
 *
 * Retrieves operation-specific properties such as gate name, qubit count,
 * parameter count, and fidelity for a specific instantiation on given sites.
 *
 * @param session The session handle
 * @param operation The operation handle
 * @param numSites Number of sites (qubits) the operation acts on
 * @param sites Array of site handles
 * @param numParams Number of gate parameters
 * @param params Array of gate parameter values
 * @param prop The property to query
 * @param size Size of the output buffer in bytes
 * @param value Pointer to output buffer (can be NULL to query size)
 * @param sizeRet Pointer to receive required size (can be NULL)
 * @return QDMI_SUCCESS on success, error code otherwise
 */
int AMAZON_BRAKET_QDMI_device_session_query_operation_property(
    AMAZON_BRAKET_QDMI_Device_Session session,
    AMAZON_BRAKET_QDMI_Operation operation, size_t numSites,
    const AMAZON_BRAKET_QDMI_Site* sites, size_t numParams,
    const double* params, QDMI_Operation_Property prop, size_t size,
    void* value, size_t* sizeRet) {
  const braket_study_trace::Span trace("session_query_operation_property",
                                       session, nullptr, -1,
                                       {
                                           {"prop", prop},
                                           {"numSites", numSites},
                                           {"numParams", numParams},
                                           {"size", size},
                                           {"sizeOnly", value == nullptr},
                                       });
  if (session == nullptr) {
    return QDMI_ERROR_INVALIDARGUMENT;
  }
  return session // NOLINT(readability-static-accessed-through-instance)
      ->queryOperationProperty(
          operation, numSites,
          reinterpret_cast<const AMAZON_BRAKET_QDMI_Site_impl_d* const*>(sites),
          numParams, params, prop, size, value, sizeRet);
}
