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

#pragma once

#include "aws/braket/model/GetQuantumTaskResult.h"
#include "aws/braket/model/QuantumTaskStatus.h"
#include "aws/core/utils/json/JsonSerializer.h"

#include <array>
#include <charconv>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <initializer_list>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace braket_study_trace {

inline auto stream() noexcept -> std::FILE* {
  static auto* output = []() -> std::FILE* {
    const auto* path = std::getenv("QDMI_STUDY_TRACE");
    return path != nullptr && *path != '\0' ? std::fopen(path, "a") : nullptr;
  }();
  return output;
}

/// Correlate an early read with its eventual program index without logging S3
/// paths.
inline auto objectId(std::string_view key) noexcept -> std::size_t {
  return stream() != nullptr ? std::hash<std::string_view>{}(key) : 0;
}

/// Hand buffered records to the operating system so that they survive a killed
/// process. Does nothing when tracing is off.
inline void flush() noexcept {
  if (auto* output = stream(); output != nullptr) {
    std::fflush(output);
  }
}

/// Postpones the flushes requested on this thread until the outermost scope
/// ends. Declared before the spans of a call, it writes after their records,
/// outside their timed regions.
class FlushScope {
public:
  explicit FlushScope(const bool flushAtEnd = false) noexcept {
    ++depth;
    requested = requested || flushAtEnd;
  }
  FlushScope(const FlushScope&) = delete;
  auto operator=(const FlushScope&) -> FlushScope& = delete;
  ~FlushScope() {
    if (--depth == 0 && std::exchange(requested, false)) {
      flush();
    }
  }

  static void request() noexcept {
    if (depth == 0) {
      flush();
    } else {
      requested = true;
    }
  }

private:
  inline static thread_local int depth = 0;
  inline static thread_local bool requested = false;
};

inline auto now() noexcept -> std::int64_t {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

inline auto handle(const void* pointer) noexcept -> std::uintptr_t {
  return reinterpret_cast<std::uintptr_t>(pointer);
}

inline auto providerTiming(const char* remoteId,
                           const Aws::Braket::Model::GetQuantumTaskResult& task)
    -> Aws::Utils::Json::JsonValue {
  Aws::Utils::Json::JsonValue record;
  record.WithString("event", "provider_timing")
      .WithInt64("start_ns", now())
      .WithString("remote_id", remoteId)
      .WithString("status", Aws::Braket::Model::QuantumTaskStatusMapper::
                                GetNameForQuantumTaskStatus(task.GetStatus()));
  const auto& created = task.GetCreatedAt();
  const auto& ended = task.GetEndedAt();
  if (created.WasParseSuccessful() && created.Millis() > 0) {
    record.WithInt64("created_at_unix_ms", created.Millis());
  }
  if (ended.WasParseSuccessful() && ended.Millis() > 0) {
    record.WithInt64("ended_at_unix_ms", ended.Millis());
  }
  if (!task.GetRequestId().empty()) {
    record.WithString("request_id", task.GetRequestId());
  }
  return record;
}

class Span {
  using Field = std::pair<std::string_view, std::uint64_t>;

public:
  explicit Span(std::string_view event, const void* session = nullptr,
                const void* job = nullptr, std::ptrdiff_t programIndex = -1,
                std::initializer_list<Field> arguments = {}) noexcept {
    if (output_ == nullptr) {
      return;
    }
    try {
      // Only fixed field names and integral values enter the record directly.
      line_.reserve(320);
      line_ = R"({"event":")";
      line_ += event;
      line_ += '"';
      thread_local const auto THREAD_ID =
          std::hash<std::thread::id>{}(std::this_thread::get_id());
      number("thread", THREAD_ID);
      number("session", handle(session));
      number("job", handle(job));
      number("program_index", programIndex);
      if (arguments.size() != 0) {
        line_ += R"(,"arguments":{)";
        for (const auto& [key, val] : arguments) {
          number(key, val);
        }
        line_ += '}';
      }
      start_ = now();
    } catch (...) {
      output_ = nullptr;
      std::fputs("Could not format Braket timing.\n", stderr);
    }
  }
  Span(const Span&) = delete;
  auto operator=(const Span&) -> Span& = delete;
  ~Span() { finish(); }

  using Status = Aws::Braket::Model::QuantumTaskStatus;
  void finish(std::int64_t value = 0,
              Status status = Status::NOT_SET) noexcept {
    if (output_ != nullptr) {
      write(start_, now(), value, status);
    }
  }

  void finishDelay(std::int64_t start, std::int64_t end) noexcept {
    if (output_ != nullptr) {
      write(start, end, end - start, Status::NOT_SET);
    }
  }

private:
  void number(std::string_view key, auto n) {
    if (line_.back() != '{') {
      line_ += ',';
    }
    line_ += '"';
    line_ += key;
    line_ += "\":";
    std::array<char, 24> digits{};
    const auto result =
        std::to_chars(digits.data(), digits.data() + digits.size(), n);
    line_.append(digits.data(), result.ptr);
  }

  void write(std::int64_t start, std::int64_t end, std::int64_t value,
             Status status) noexcept try {
    auto* out = std::exchange(output_, nullptr);
    number("start_ns", start);
    number("end_ns", end);
    number("value", value);
    if (status != Status::NOT_SET) {
      line_ += R"(,"status":)";
      line_ += Aws::Utils::Json::JsonValue{}
                   .AsString(Aws::Braket::Model::QuantumTaskStatusMapper::
                                 GetNameForQuantumTaskStatus(status))
                   .View()
                   .WriteCompact();
    }
    line_ += "}\n";
    std::fwrite(line_.data(), 1, line_.size(), out);
  } catch (...) {
    std::fputs("Could not format Braket timing.\n", stderr);
  }

  std::FILE* output_ = stream();
  std::string line_;
  std::int64_t start_ = 0;
};

inline void accepted(const void* session, const void* job,
                     const std::string& remoteId) noexcept try {
  if (auto* output = stream(); output != nullptr && !remoteId.empty()) {
    Aws::Utils::Json::JsonValue record;
    record.WithString("event", "accepted")
        .WithInt64("start_ns", now())
        .WithInt64("session", static_cast<std::int64_t>(handle(session)))
        .WithInt64("job", static_cast<std::int64_t>(handle(job)))
        .WithString("remote_id", remoteId);
    std::fputs((record.View().WriteCompact() + "\n").c_str(), output);
  }
} catch (...) {
  std::fputs("Could not trace accepted Braket task.\n", stderr);
}

inline void
terminal(const std::string& remoteId,
         const Aws::Braket::Model::GetQuantumTaskResult& task) noexcept try {
  if (auto* output = stream(); output != nullptr) {
    const auto record = providerTiming(remoteId.c_str(), task);
    std::fputs((record.View().WriteCompact() + "\n").c_str(), output);
    FlushScope::request();
  }
} catch (...) {
  std::fputs("Could not trace terminal Braket status.\n", stderr);
}

} // namespace braket_study_trace
