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
#include <span>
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
    auto& current = state();
    ++current.depth;
    current.requested = current.requested || flushAtEnd;
  }
  FlushScope(const FlushScope&) = delete;
  auto operator=(const FlushScope&) -> FlushScope& = delete;
  ~FlushScope() {
    if (auto& current = state(); --current.depth == 0 && current.requested) {
      current.requested = false;
      flush();
    }
  }

  /// Flush now, or when the outermost scope on this thread ends.
  static void request() noexcept {
    if (auto& current = state(); current.depth == 0) {
      flush();
    } else {
      current.requested = true;
    }
  }

private:
  struct State {
    int depth = 0;
    bool requested = false;
  };
  static auto state() noexcept -> State& {
    thread_local State current;
    return current;
  }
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

// Fixed names and integral values only. Keep the list alive alongside its span.
using Field = std::pair<std::string_view, std::uint64_t>;
using Arguments = std::initializer_list<Field>;

class Span {
public:
  explicit Span(std::string_view event, const void* session = nullptr,
                const void* job = nullptr, std::ptrdiff_t programIndex = -1,
                std::span<const Field> arguments = {}) noexcept
      : output_(stream()), event_(event), session_(handle(session)),
        job_(handle(job)), programIndex_(programIndex), arguments_(arguments),
        start_(output_ != nullptr ? now() : 0) {}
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

  void finishDelay(std::int64_t queuedAt) noexcept {
    if (output_ != nullptr) {
      write(queuedAt, start_, start_ - queuedAt, Status::NOT_SET);
    }
  }

private:
  // Format outside the FILE lock. One write keeps concurrent records intact.
  void write(std::int64_t start, std::int64_t end, std::int64_t value,
             Status status) noexcept try {
    auto* out = std::exchange(output_, nullptr);
    thread_local std::string line;
    line = R"({"event":")";
    line += event_;
    line += '"';
    const auto number = [](std::string_view key, auto n) {
      if (line.back() != '{') {
        line += ',';
      }
      line += '"';
      line += key;
      line += "\":";
      std::array<char, 24> digits{};
      const auto result =
          std::to_chars(digits.data(), digits.data() + digits.size(), n);
      line.append(digits.data(), result.ptr);
    };
    number("start_ns", start);
    number("end_ns", end);
    number("thread", std::hash<std::thread::id>{}(std::this_thread::get_id()));
    number("session", session_);
    number("job", job_);
    number("program_index", programIndex_);
    number("value", value);
    if (status != Status::NOT_SET) {
      line += R"(,"status":)";
      line += Aws::Utils::Json::JsonValue{}
                  .AsString(Aws::Braket::Model::QuantumTaskStatusMapper::
                                GetNameForQuantumTaskStatus(status))
                  .View()
                  .WriteCompact();
    }
    if (!arguments_.empty()) {
      line += R"(,"arguments":{)";
      for (const auto& [key, val] : arguments_) {
        number(key, val);
      }
      line += '}';
    }
    line += "}\n";
    std::fwrite(line.data(), 1, line.size(), out);
  } catch (...) {
    std::fputs("Could not format Braket timing.\n", stderr);
  }

  std::FILE* output_;
  std::string_view event_;
  std::uintptr_t session_;
  std::uintptr_t job_;
  std::ptrdiff_t programIndex_;
  std::span<const Field> arguments_;
  std::int64_t start_;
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
