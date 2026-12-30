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
 * @file DeviceParser.cpp
 * @brief Implementation of the common gate-model capability parser.
 *
 * The common Amazon Braket paradigm and OpenQASM schemas define sites,
 * connectivity, native operations, and executable operations. The standardized
 * schema adds calibration data for all providers.
 */

#include "amazon-braket-qdmi-device/DeviceParser.hpp"

#include "amazon-braket-qdmi-device/OpenQasm.hpp"
#include "amazon_braket_qdmi/device.h"

#include "aws/braket/model/DeviceType.h"
#include "aws/core/utils/json/JsonSerializer.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <ranges>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_set>
#include <utility>
#include <vector>

// ============================================================================
// Helper Functions (Common to All Parsers)
// ============================================================================

namespace {

struct Readout {
  std::string initial;
  std::vector<std::optional<int64_t>> sites;
};

auto sourceReadout(std::string_view source) -> std::optional<Readout> {
  amazon::braket::qdmi::detail::OpenQasmTokens tokens(source);
  tokens.expect("OPENQASM");
  if (tokens.next() != "3") {
    return std::nullopt;
  }
  auto version = tokens.next();
  if (version == ".") {
    tokens.number();
    version = tokens.next();
  }
  if (version != ";") {
    throw std::runtime_error("Invalid OpenQASM version");
  }
  Readout readout;
  std::string_view classical;
  std::string_view quantum;
  size_t qubits = 0;
  bool measured = false;
  for (auto token = tokens.next(); !token.empty(); token = tokens.next()) {
    if (token == "bit" || token == "qubit") {
      if (measured || tokens.next() != "[") {
        return std::nullopt;
      }
      const auto width = tokens.number();
      tokens.expect("]");
      const auto name = tokens.next();
      tokens.expect(";");
      auto& reg = token == "bit" ? classical : quantum;
      if (!reg.empty()) {
        return std::nullopt;
      }
      if (name.empty() || width == 0) {
        throw std::runtime_error("Invalid OpenQASM register declaration");
      }
      reg = name;
      if (token == "bit") {
        readout.initial.assign(width, '0');
        readout.sites.resize(width);
      } else {
        qubits = width;
      }
    } else if (!classical.empty() && token == classical) {
      const auto next = tokens.next();
      if (next == "=") {
        const auto value = tokens.next();
        if (!value.starts_with('"')) {
          return std::nullopt;
        }
        if (measured || value.size() != readout.initial.size() + 2 ||
            !value.starts_with('"') || !value.ends_with('"') ||
            !std::ranges::all_of(
                value.substr(1, value.size() - 2),
                [](char bit) { return bit == '0' || bit == '1'; })) {
          throw std::runtime_error("Unsupported OpenQASM register initializer");
        }
        readout.initial = value.substr(1, value.size() - 2);
      } else {
        if (next != "[") {
          return std::nullopt;
        }
        const auto slot = tokens.number();
        tokens.expect("]");
        tokens.expect("=");
        if (tokens.next() != "measure") {
          return std::nullopt;
        }
        const auto ref = tokens.next();
        size_t site = 0;
        if (ref == "$") {
          site = tokens.number();
        } else if (!quantum.empty() && ref == quantum) {
          tokens.expect("[");
          site = tokens.number();
          tokens.expect("]");
          if (site >= qubits) {
            throw std::runtime_error("OpenQASM qubit index outside register");
          }
        } else {
          throw std::runtime_error(
              "Unsupported OpenQASM measurement reference");
        }
        if (slot >= readout.sites.size() || !std::in_range<int64_t>(site)) {
          throw std::runtime_error("OpenQASM readout index outside range");
        }
        readout.sites[slot] = static_cast<int64_t>(site);
        measured = true;
      }
      tokens.expect(";");
    } else if (token == "measure") {
      // Supplemental measurements satisfy device constraints without outputs.
      while ((token = tokens.next()) != ";") {
        if (token.empty()) {
          throw std::runtime_error("Unterminated OpenQASM measurement");
        }
      }
      measured = true;
    } else if (token == "if" || token == "for" || token == "while" ||
               token == "switch" || token == "gate" || token == "def" ||
               token == "defcal" || token == "reset" || measured) {
      return std::nullopt;
    }
  }
  return readout;
}

} // namespace

auto amazon::braket::qdmi::parseMeasurementResults(
    const Aws::Utils::Json::JsonView& result, std::string_view source)
    -> Measurements {
  if (!result.IsObject() || !result.ValueExists("measuredQubits") ||
      !result.GetObject("measuredQubits").IsListType() ||
      !result.ValueExists("measurements") ||
      !result.GetObject("measurements").IsListType()) {
    throw std::runtime_error("Missing measurement arrays");
  }
  std::string metadataSource;
  if (source.empty() && result.ValueExists("additionalMetadata")) {
    const auto metadata = result.GetObject("additionalMetadata");
    if (metadata.ValueExists("action")) {
      const auto action = metadata.GetObject("action");
      if (action.ValueExists("source") &&
          action.GetObject("source").IsString()) {
        metadataSource = action.GetString("source");
        source = metadataSource;
      }
    }
  }
  const auto readout =
      source.empty() ? std::optional<Readout>{} : sourceReadout(source);
  std::map<int64_t, size_t, std::greater<>> positions;
  const auto qubits = result.GetArray("measuredQubits");
  for (size_t i = 0; i < qubits.GetLength(); ++i) {
    if (!qubits[i].IsIntegerType() || qubits[i].AsInt64() < 0 ||
        !positions.emplace(qubits[i].AsInt64(), i).second) {
      throw std::runtime_error("Invalid measuredQubits metadata");
    }
  }
  std::string bits =
      readout ? readout->initial : std::string(positions.size(), '0');
  std::vector<std::pair<size_t, size_t>> projection;
  projection.reserve(bits.size());
  if (readout) {
    for (size_t slot = 0; slot < bits.size(); ++slot) {
      if (const auto site = readout->sites[slot]) {
        const auto column = positions.find(*site);
        if (column == positions.end()) {
          throw std::runtime_error("Missing requested measured qubit");
        }
        projection.emplace_back(bits.size() - 1 - slot, column->second);
      }
    }
  } else {
    for (const auto& [site, column] : positions) {
      projection.emplace_back(projection.size(), column);
    }
  }
  const auto measurements = result.GetArray("measurements");
  Measurements results{.shots = {}, .count = measurements.GetLength()};
  results.shots.reserve((bits.size() + 1) * results.count);
  std::string columns(qubits.GetLength(), '0');
  for (size_t i = 0; i < measurements.GetLength(); ++i) {
    if (!measurements[i].IsListType()) {
      throw std::runtime_error("Invalid shot measurement array");
    }
    const auto shot = measurements[i].AsArray();
    if (shot.GetLength() != qubits.GetLength()) {
      throw std::runtime_error(
          "Measurement width does not match measuredQubits");
    }
    for (size_t column = 0; column < shot.GetLength(); ++column) {
      const auto bit =
          shot[column].IsIntegerType() ? shot[column].AsInt64() : -1;
      if (bit != 0 && bit != 1) {
        throw std::runtime_error("Nonbinary measurement outcome");
      }
      columns[column] = bit == 0 ? '0' : '1';
    }
    for (const auto& [slot, column] : projection) {
      bits[slot] = columns[column];
    }
    if (i != 0) {
      results.shots += ',';
    }
    results.shots += bits;
  }
  return results;
}

auto amazon::braket::qdmi::Measurements::histogram() const -> Histogram {
  Histogram result;
  if (count == 0) {
    return result;
  }
  // Each shot has the same width, including empty classical outputs.
  const auto stride = (shots.size() + 1) / count;
  std::map<std::string_view, size_t> frequencies;
  for (size_t i = 0; i < count; ++i) {
    ++frequencies[std::string_view{shots}.substr(i * stride, stride - 1)];
  }
  result.counts.reserve(frequencies.size());
  for (const auto& [key, frequency] : frequencies) {
    if (!result.counts.empty()) {
      result.keys += ',';
    }
    result.keys += key;
    result.counts.push_back(frequency);
  }
  return result;
}

namespace {
using OperationSignature =
    std::pair<std::optional<size_t>, std::optional<size_t>>;

auto isDecimalSiteName(const std::string_view name) -> bool {
  return !name.empty() &&
         std::ranges::all_of(name, [](const unsigned char character) {
           return std::isdigit(character) != 0;
         });
}

auto decimalSiteIndex(const std::string_view name) -> std::optional<size_t> {
  if (!isDecimalSiteName(name)) {
    return std::nullopt;
  }
  size_t index = 0;
  const auto [end, error] =
      std::from_chars(name.data(), name.data() + name.size(), index);
  if (error != std::errc{} || end != name.data() + name.size()) {
    return std::nullopt;
  }
  return index;
}

struct SiteNameLess {
  auto operator()(const std::string& left, const std::string& right) const
      -> bool {
    const auto leftIndex = decimalSiteIndex(left);
    const auto rightIndex = decimalSiteIndex(right);
    if (leftIndex.has_value() && rightIndex.has_value() &&
        *leftIndex != *rightIndex) {
      return *leftIndex < *rightIndex;
    }
    if (leftIndex.has_value() != rightIndex.has_value()) {
      return leftIndex.has_value();
    }
    return left < right;
  }
};

auto isNumber(const Aws::Utils::Json::JsonView& field) -> bool {
  return field.IsFloatingPointType() || field.IsIntegerType();
}

/// Read a positive `{"value": ..., "unit": ...}` duration.
auto readNanoseconds(const Aws::Utils::Json::JsonView& object, const char* key)
    -> std::optional<uint64_t> {
  if (!object.ValueExists(key)) {
    return std::nullopt;
  }
  const auto field = object.GetObject(key);
  if (!field.ValueExists("value") || !isNumber(field.GetObject("value")) ||
      !field.ValueExists("unit")) {
    return std::nullopt;
  }
  const auto unit = field.GetString("unit");
  double scale = 0.0;
  if (unit == "s" || unit == "S") {
    scale = 1e9;
  } else if (unit == "us") {
    scale = 1e3;
  }
  const double nanoseconds = field.GetDouble("value") * scale;
  if (!std::isfinite(nanoseconds) || nanoseconds <= 0.0 ||
      nanoseconds > static_cast<double>(std::numeric_limits<uint64_t>::max())) {
    return std::nullopt;
  }
  return static_cast<uint64_t>(std::llround(nanoseconds));
}

auto readFidelity(const Aws::Utils::Json::JsonView& entry)
    -> std::optional<double> {
  if (!entry.ValueExists("fidelity") ||
      !isNumber(entry.GetObject("fidelity"))) {
    return std::nullopt;
  }
  const auto value = entry.GetDouble("fidelity");
  return value >= 0.0 && value <= 1.0 ? std::optional{value} : std::nullopt;
}

auto getOperationSignature(const std::string& operationName)
    -> OperationSignature {
  using namespace std::string_view_literals;
  static constexpr std::array SIGNATURES{
      std::pair{"cc_prx"sv, OperationSignature{1, std::nullopt}},
      std::pair{"ccnot"sv, OperationSignature{3, 0}},
      std::pair{"cnot"sv, OperationSignature{2, 0}},
      std::pair{"cphaseshift"sv, OperationSignature{2, 1}},
      std::pair{"cphaseshift00"sv, OperationSignature{2, 1}},
      std::pair{"cphaseshift01"sv, OperationSignature{2, 1}},
      std::pair{"cphaseshift10"sv, OperationSignature{2, 1}},
      std::pair{"cswap"sv, OperationSignature{3, 0}},
      std::pair{"cv"sv, OperationSignature{2, 0}},
      std::pair{"cy"sv, OperationSignature{2, 0}},
      std::pair{"cz"sv, OperationSignature{2, 0}},
      std::pair{"ecr"sv, OperationSignature{2, 0}},
      std::pair{"gphase"sv, OperationSignature{0, 1}},
      std::pair{"gpi"sv, OperationSignature{1, 1}},
      std::pair{"gpi2"sv, OperationSignature{1, 1}},
      std::pair{"h"sv, OperationSignature{1, 0}},
      std::pair{"i"sv, OperationSignature{1, 0}},
      std::pair{"iswap"sv, OperationSignature{2, 0}},
      std::pair{"measure"sv, OperationSignature{1, 0}},
      std::pair{"measure_ff"sv, OperationSignature{1, std::nullopt}},
      std::pair{"ms"sv, OperationSignature{2, 3}},
      std::pair{"phaseshift"sv, OperationSignature{1, 1}},
      std::pair{"prx"sv, OperationSignature{1, 2}},
      std::pair{"pswap"sv, OperationSignature{2, 1}},
      std::pair{"rx"sv, OperationSignature{1, 1}},
      std::pair{"ry"sv, OperationSignature{1, 1}},
      std::pair{"rz"sv, OperationSignature{1, 1}},
      std::pair{"s"sv, OperationSignature{1, 0}},
      std::pair{"si"sv, OperationSignature{1, 0}},
      std::pair{"swap"sv, OperationSignature{2, 0}},
      std::pair{"t"sv, OperationSignature{1, 0}},
      std::pair{"ti"sv, OperationSignature{1, 0}},
      std::pair{"U"sv, OperationSignature{1, 3}},
      std::pair{"unitary"sv, OperationSignature{std::nullopt, std::nullopt}},
      std::pair{"v"sv, OperationSignature{1, 0}},
      std::pair{"vi"sv, OperationSignature{1, 0}},
      std::pair{"x"sv, OperationSignature{1, 0}},
      std::pair{"xx"sv, OperationSignature{2, 1}},
      std::pair{"xy"sv, OperationSignature{2, 1}},
      std::pair{"y"sv, OperationSignature{1, 0}},
      std::pair{"yy"sv, OperationSignature{2, 1}},
      std::pair{"z"sv, OperationSignature{1, 0}},
      std::pair{"zz"sv, OperationSignature{2, 1}},
  };

  const auto* const signature =
      std::find_if(SIGNATURES.data(), SIGNATURES.data() + SIGNATURES.size(),
                   [&operationName](const auto& entry) {
                     return entry.first == operationName;
                   });
  if (signature == SIGNATURES.data() + SIGNATURES.size()) {
    return {};
  }
  return signature->second;
}
} // namespace

auto GateModelCapabilityParser::parseQubitCount(
    const Aws::Utils::Json::JsonView& propertiesJson, size_t& qubitCount)
    -> int {
  if (!propertiesJson.ValueExists("paradigm")) {
    std::cerr << "Missing 'paradigm' field in device properties\n";
    return QDMI_ERROR_FATAL;
  }

  const auto paradigm = propertiesJson.GetObject("paradigm");
  if (!paradigm.ValueExists("qubitCount")) {
    std::cerr << "Missing 'qubitCount' in paradigm\n";
    return QDMI_ERROR_FATAL;
  }

  const auto count = paradigm.GetInteger("qubitCount");
  if (count <= 0) {
    std::cerr << "Invalid 'qubitCount' in paradigm\n";
    return QDMI_ERROR_FATAL;
  }
  qubitCount = static_cast<size_t>(count);
  return QDMI_SUCCESS;
}

auto GateModelCapabilityParser::parseSitesAndConnectivity(
    const Aws::Braket::Model::DeviceType deviceType,
    const Aws::Utils::Json::JsonView& propertiesJson,
    ParsedDeviceProperties& properties) -> int {
  const auto paradigm = propertiesJson.GetObject("paradigm");
  const bool simulator =
      deviceType == Aws::Braket::Model::DeviceType::SIMULATOR;
  bool fullyConnected = simulator;
  if (paradigm.ValueExists("connectivity")) {
    const auto connectivity = paradigm.GetObject("connectivity");
    if (connectivity.ValueExists("fullyConnected")) {
      fullyConnected = connectivity.GetBool("fullyConnected");
    }
  } else if (!simulator) {
    std::cerr << "Missing 'connectivity' in gate-model QPU paradigm\n";
    return QDMI_ERROR_FATAL;
  }

  properties.sites.reserve(properties.qubitCount);
  properties.sitesPtr.reserve(properties.qubitCount);
  const auto addSite = [&properties](const std::string& name,
                                     const size_t index) {
    auto site = std::make_unique<AMAZON_BRAKET_QDMI_Site_impl_d>();
    site->name_ = name;
    site->id_ = index;
    properties.sitesPtr.push_back(site.get());
    properties.sitesMap.emplace(name, site.get());
    properties.sites.push_back(std::move(site));
  };

  if (fullyConnected) {
    for (size_t index = 0; index < properties.qubitCount; ++index) {
      addSite(std::to_string(index), index);
    }
    return QDMI_SUCCESS;
  }

  const auto connectivity = paradigm.GetObject("connectivity");
  if (!connectivity.ValueExists("connectivityGraph")) {
    std::cerr << "Missing 'connectivityGraph' in gate-model paradigm\n";
    return QDMI_ERROR_FATAL;
  }
  const auto graph = connectivity.GetObject("connectivityGraph");

  std::set<std::string, SiteNameLess> siteNames;
  std::map<std::string, std::vector<std::string>> edges;
  for (const auto& [source, targetsView] : graph.GetAllObjects()) {
    const std::string sourceName = source;
    siteNames.insert(sourceName);
    auto& targets = edges[sourceName];
    const auto targetsJson = targetsView.AsArray();
    targets.reserve(targetsJson.GetLength());
    for (size_t index = 0; index < targetsJson.GetLength(); ++index) {
      auto target = std::string{targetsJson.GetItem(index).AsString()};
      siteNames.insert(target);
      targets.push_back(std::move(target));
    }
  }

  if (siteNames.size() > properties.qubitCount) {
    std::cerr << "Connectivity graph contains " << siteNames.size()
              << " sites, exceeding paradigm.qubitCount "
              << properties.qubitCount << "\n";
    return QDMI_ERROR_FATAL;
  }
  // Decimal provider labels are the physical indices used in programs. Reserve
  // all of them first so that nonnumeric labels can receive deterministic,
  // collision-free fallback indices. Numeric aliases such as "1" and "01"
  // would otherwise identify the same program site and are rejected.
  std::set<size_t> assignedIndices;
  for (const auto& name : siteNames) {
    const auto index = decimalSiteIndex(name);
    if (isDecimalSiteName(name) && !index.has_value()) {
      std::cerr << "Numeric site label is outside the size_t range: " << name
                << "\n";
      return QDMI_ERROR_FATAL;
    }
    if (index.has_value() && !assignedIndices.insert(*index).second) {
      std::cerr << "Connectivity graph contains duplicate numeric site index "
                << *index << "\n";
      return QDMI_ERROR_FATAL;
    }
  }

  size_t fallbackIndex = 0;
  for (const auto& name : siteNames) {
    auto index = decimalSiteIndex(name);
    if (!index.has_value()) {
      while (assignedIndices.contains(fallbackIndex)) {
        if (fallbackIndex == std::numeric_limits<size_t>::max()) {
          std::cerr << "No unused site index is available\n";
          return QDMI_ERROR_FATAL;
        }
        ++fallbackIndex;
      }
      index = fallbackIndex;
      assignedIndices.insert(fallbackIndex);
    }
    addSite(name, *index);
  }

  std::vector<AMAZON_BRAKET_QDMI_Site> couplingMap;
  for (const auto& [source, targets] : edges) {
    auto* const sourceSite = properties.sitesMap.at(source);
    std::unordered_set<AMAZON_BRAKET_QDMI_Site> neighbors;
    for (const auto& target : targets) {
      auto* const targetSite = properties.sitesMap.at(target);
      if (targetSite != sourceSite && neighbors.insert(targetSite).second) {
        couplingMap.insert(couplingMap.end(), {sourceSite, targetSite});
      }
    }
  }
  const auto sites = properties.sitesPtr.size();
  const auto pairs = couplingMap.size() / 2;
  const bool complete =
      sites < 2 || (pairs % sites == 0 && pairs / sites == sites - 1);
  if (!complete) {
    properties.couplingMap = std::move(couplingMap);
  }
  return QDMI_SUCCESS;
}

auto GateModelCapabilityParser::parseOperations(
    const Aws::Braket::Model::DeviceType deviceType,
    const Aws::Utils::Json::JsonView& propertiesJson,
    ParsedDeviceProperties& properties) -> int {
  if (!propertiesJson.ValueExists("action")) {
    std::cerr << "Missing 'action' field in device properties\n";
    return QDMI_ERROR_FATAL;
  }
  const auto action = propertiesJson.GetObject("action");
  if (!action.ValueExists("braket.ir.openqasm.program")) {
    std::cerr << "Missing 'braket.ir.openqasm.program' in action\n";
    return QDMI_ERROR_FATAL;
  }
  const auto openqasm = action.GetObject("braket.ir.openqasm.program");
  if (!openqasm.ValueExists("supportedOperations")) {
    std::cerr << "Missing 'supportedOperations' in OpenQASM program\n";
    return QDMI_ERROR_FATAL;
  }

  const auto readOperationNames = [](const auto& array) {
    std::vector<std::string> names;
    names.reserve(array.GetLength());
    for (size_t index = 0; index < array.GetLength(); ++index) {
      auto name = std::string{array.GetItem(index).AsString()};
      // IonQ's nativeGateSet uses capitals; OpenQASM gate names are lowercase.
      if (name == "GPI") {
        name = "gpi";
      } else if (name == "GPI2") {
        name = "gpi2";
      } else if (name == "ZZ") {
        name = "zz";
      }
      names.emplace_back(std::move(name));
    }
    return names;
  };

  auto supportedNames =
      readOperationNames(openqasm.GetArray("supportedOperations"));
  if (std::ranges::find(supportedNames, "measure") == supportedNames.end()) {
    supportedNames.emplace_back("measure");
  }
  std::vector<std::string> nativeNames;
  if (deviceType == Aws::Braket::Model::DeviceType::QPU) {
    const auto paradigm = propertiesJson.GetObject("paradigm");
    if (!paradigm.ValueExists("nativeGateSet")) {
      std::cerr << "Missing 'nativeGateSet' in gate-model QPU paradigm\n";
      return QDMI_ERROR_FATAL;
    }
    nativeNames = readOperationNames(paradigm.GetArray("nativeGateSet"));
    if (std::ranges::find(nativeNames, "measure") == nativeNames.end()) {
      nativeNames.emplace_back("measure");
    }
  } else {
    nativeNames = supportedNames;
  }

  properties.operations.reserve(nativeNames.size() + supportedNames.size());
  properties.allOperationsPtr.reserve(nativeNames.size() +
                                      supportedNames.size());
  auto operationForName = [&properties](const std::string& name) {
    if (const auto existing = properties.operationsMap.find(name);
        existing != properties.operationsMap.end()) {
      return existing->second;
    }
    auto operation = std::make_unique<AMAZON_BRAKET_QDMI_Operation_impl_d>();
    operation->name_ = name;
    const auto [numQubits, numParams] = getOperationSignature(name);
    operation->numQubits_ = numQubits;
    operation->numParams_ = numParams;
    auto* const handle = operation.get();
    properties.operationsMap.emplace(name, handle);
    properties.allOperationsPtr.push_back(handle);
    properties.operations.push_back(std::move(operation));
    return handle;
  };
  const auto appendView =
      [&operationForName](
          const std::vector<std::string>& names,
          std::vector<AMAZON_BRAKET_QDMI_Operation_impl_d*>& view) {
        view.reserve(names.size());
        for (const auto& name : names) {
          auto* const operation = operationForName(name);
          if (std::ranges::find(view, operation) == view.end()) {
            view.push_back(operation);
          }
        }
      };
  appendView(nativeNames, properties.operationsPtr);
  appendView(supportedNames, properties.supportedOperationsPtr);

  parseCalibration(propertiesJson, properties);
  return QDMI_SUCCESS;
}

auto GateModelCapabilityParser::parseProperties(
    const Aws::Braket::Model::DeviceType deviceType,
    const std::string& propertiesJsonStr, ParsedDeviceProperties& properties)
    -> int {
  if (deviceType != Aws::Braket::Model::DeviceType::QPU &&
      deviceType != Aws::Braket::Model::DeviceType::SIMULATOR) {
    std::cerr << "Unsupported non-gate-model Braket device type\n";
    return QDMI_ERROR_NOTSUPPORTED;
  }
  const Aws::Utils::Json::JsonValue jsonValue(propertiesJsonStr);
  if (!jsonValue.WasParseSuccessful()) {
    std::cerr << "Failed to parse device properties JSON\n";
    return QDMI_ERROR_FATAL;
  }

  properties = {};
  const auto propertiesJson = jsonValue.View();
  if (const auto status =
          parseQubitCount(propertiesJson, properties.qubitCount);
      status != QDMI_SUCCESS) {
    return status;
  }
  if (const auto status =
          parseSitesAndConnectivity(deviceType, propertiesJson, properties);
      status != QDMI_SUCCESS) {
    return status;
  }
  if (const auto status =
          parseOperations(deviceType, propertiesJson, properties);
      status != QDMI_SUCCESS) {
    return status;
  }
  const auto actions = propertiesJson.GetObject("action");
  const auto openqasm = actions.GetObject("braket.ir.openqasm.program");
  const auto flag = [&](const char* key) {
    return openqasm.ValueExists(key) && openqasm.GetObject(key).IsBool() &&
           openqasm.GetBool(key);
  };
  properties.supportPhysicalQubits = flag("supportPhysicalQubits");
  properties.requiresAllQubitsMeasurement =
      flag("requiresAllQubitsMeasurement");
  if (openqasm.ValueExists("supportedPragmas") &&
      openqasm.GetObject("supportedPragmas").IsListType()) {
    const auto pragmas = openqasm.GetArray("supportedPragmas");
    properties.supportVerbatim = std::ranges::any_of(
        std::span{pragmas.GetUnderlyingData(), pragmas.GetLength()},
        [](const auto& pragma) {
          return pragma.IsString() && pragma.AsString() == "verbatim";
        });
  }
  if (propertiesJson.ValueExists("service")) {
    const auto service = propertiesJson.GetObject("service");
    if (service.ValueExists("shotsRange")) {
      if (!service.GetObject("shotsRange").IsListType()) {
        return QDMI_ERROR_FATAL;
      }
      const auto range = service.GetArray("shotsRange");
      if (range.GetLength() != 2 || !range[0].IsIntegerType() ||
          !range[1].IsIntegerType() ||
          !std::in_range<size_t>(range[0].AsInt64()) ||
          !std::in_range<size_t>(range[1].AsInt64()) ||
          range[0].AsInt64() > range[1].AsInt64()) {
        return QDMI_ERROR_FATAL;
      }
      properties.shotsRange =
          std::pair{static_cast<size_t>(range[0].AsInt64()),
                    static_cast<size_t>(range[1].AsInt64())};
    }
  }
  constexpr auto programSetAction = "braket.ir.openqasm.program_set";
  if (actions.ValueExists(programSetAction)) {
    const auto action = actions.GetObject(programSetAction);
    if (!action.ValueExists("version") ||
        !action.GetObject("version").IsListType() ||
        !action.ValueExists("maximumExecutables") ||
        !action.GetObject("maximumExecutables").IsIntegerType() ||
        !action.ValueExists("maximumTotalShots") ||
        !action.GetObject("maximumTotalShots").IsIntegerType()) {
      return QDMI_ERROR_FATAL;
    }
    const auto versions = action.GetArray("version");
    bool supportedVersion = false;
    for (size_t i = 0; i < versions.GetLength(); ++i) {
      supportedVersion |= versions[i].AsString() == "1";
    }
    if (supportedVersion) {
      const auto maximumExecutables = action.GetInt64("maximumExecutables");
      const auto maximumTotalShots = action.GetInt64("maximumTotalShots");
      const auto minimumTotalShots = action.ValueExists("minimumTotalShots")
                                         ? action.GetInt64("minimumTotalShots")
                                         : 0;
      if (!std::in_range<size_t>(maximumExecutables) ||
          !std::in_range<size_t>(maximumTotalShots) ||
          !std::in_range<size_t>(minimumTotalShots)) {
        return QDMI_ERROR_FATAL;
      }
      properties.programSetLimits = ProgramSetLimits{
          .maximumExecutables = static_cast<size_t>(maximumExecutables),
          .minimumTotalShots = static_cast<size_t>(minimumTotalShots),
          .maximumTotalShots = static_cast<size_t>(maximumTotalShots),
      };
    }
  }
  return QDMI_SUCCESS;
}

auto GateModelCapabilityParser::parseCalibration(
    const Aws::Utils::Json::JsonView& propertiesJson,
    ParsedDeviceProperties& properties) -> void {
  if (!propertiesJson.ValueExists("standardized")) {
    return;
  }
  const auto standardized = propertiesJson.GetObject("standardized");

  // Providers report one value for all single-qubit gates. It applies to the
  // native pulses. RZ is virtual, and conditional gates have their own errors.
  auto* const measure = properties.operationsMap.at("measure");
  std::vector<AMAZON_BRAKET_QDMI_Operation_impl_d*> pulses;
  std::vector<AMAZON_BRAKET_QDMI_Operation_impl_d*> entanglers;
  for (auto* const operation : properties.operationsPtr) {
    const auto& name = operation->name_;
    if (name == "rx" || name == "prx" || name == "gpi" || name == "gpi2") {
      pulses.push_back(operation);
    } else if (operation->numQubits_ == 2) {
      entanglers.push_back(operation);
    }
  }

  // Trapped-ion devices report averages over the whole device.
  const auto setAverages = [&standardized](const auto& operations,
                                           const char* fidelityKey,
                                           const char* durationKey) {
    std::optional<double> fidelity;
    if (standardized.ValueExists(fidelityKey)) {
      const auto entries = standardized.GetArray(fidelityKey);
      if (entries.GetLength() == 1) {
        fidelity = readFidelity(entries[0]);
      }
    }
    const auto duration = readNanoseconds(standardized, durationKey);
    for (auto* const operation : operations) {
      operation->fidelity_ = fidelity;
      operation->duration_ = duration;
    }
  };
  setAverages(pulses, "singleQubitFidelity", "singleQubitGateDuration");
  setAverages(entanglers, "twoQubitGateFidelity", "twoQubitGateDuration");
  setAverages(std::array{measure}, "readoutFidelity", "readoutDuration");
  const auto t1 = readNanoseconds(standardized, "T1");
  const auto t2 = readNanoseconds(standardized, "T2");
  for (auto* const site : properties.sitesPtr) {
    site->t1_ = t1;
    site->t2_ = t2;
  }

  if (standardized.ValueExists("oneQubitProperties")) {
    const auto oneQubitProperties =
        standardized.GetObject("oneQubitProperties");
    for (const auto& [name, siteData] : oneQubitProperties.GetAllObjects()) {
      const auto found = properties.sitesMap.find(name);
      if (found == properties.sitesMap.end()) {
        continue;
      }
      auto* const site = found->second;
      if (siteData.ValueExists("T1")) {
        site->t1_ = readNanoseconds(siteData, "T1");
      }
      if (siteData.ValueExists("T2")) {
        site->t2_ = readNanoseconds(siteData, "T2");
      }
      if (!siteData.ValueExists("oneQubitFidelity")) {
        continue;
      }
      std::map<std::string, double> fidelities;
      const auto entries = siteData.GetArray("oneQubitFidelity");
      for (size_t i = 0; i < entries.GetLength(); ++i) {
        const auto fidelity = readFidelity(entries[i]);
        if (fidelity && entries[i].ValueExists("fidelityType")) {
          fidelities.emplace(
              entries[i].GetObject("fidelityType").GetString("name"),
              *fidelity);
        }
      }
      if (const auto readout = fidelities.find("READOUT");
          readout != fidelities.end()) {
        measure->siteFidelities_.push_back(
            {.sites = {site}, .value = readout->second});
      }
      // Circuits drive qubits in parallel, so prefer the simultaneous result.
      auto gate = fidelities.find("SIMULTANEOUS_RANDOMIZED_BENCHMARKING");
      if (gate == fidelities.end()) {
        gate = fidelities.find("RANDOMIZED_BENCHMARKING");
      }
      if (gate != fidelities.end()) {
        for (auto* const operation : pulses) {
          operation->siteFidelities_.push_back(
              {.sites = {site}, .value = gate->second});
        }
      }
    }
  }

  if (!standardized.ValueExists("twoQubitProperties")) {
    return;
  }

  const auto twoQubitProperties = standardized.GetObject("twoQubitProperties");
  for (const auto& [sitePair, siteData] : twoQubitProperties.GetAllObjects()) {
    if (!siteData.ValueExists("twoQubitGateFidelity")) {
      continue;
    }
    const std::string sitePairString = sitePair;
    const auto separator = sitePairString.find('-');
    if (separator == std::string::npos) {
      continue;
    }
    const auto defaultFirst = sitePairString.substr(0, separator);
    const auto defaultSecond = sitePairString.substr(separator + 1);
    const auto fidelities = siteData.GetArray("twoQubitGateFidelity");
    for (size_t i = 0; i < fidelities.GetLength(); ++i) {
      const auto fidelity = fidelities[i].AsObject();
      const auto value = readFidelity(fidelity);
      if (!fidelity.ValueExists("gateName") || !value) {
        continue;
      }
      std::string gateName = fidelity.GetString("gateName");
      std::ranges::transform(gateName, gateName.begin(), [](const char value) {
        return static_cast<char>(
            std::tolower(static_cast<unsigned char>(value)));
      });
      const auto operation = properties.operationsMap.find(gateName);
      if (operation == properties.operationsMap.end()) {
        continue;
      }

      auto first = defaultFirst;
      auto second = defaultSecond;
      const bool directed = fidelity.ValueExists("direction");
      if (directed) {
        const auto direction = fidelity.GetObject("direction");
        if (!direction.ValueExists("control") ||
            !direction.ValueExists("target")) {
          continue;
        }
        first = std::to_string(direction.GetInteger("control"));
        second = std::to_string(direction.GetInteger("target"));
      }

      const auto firstSite = properties.sitesMap.find(first);
      const auto secondSite = properties.sitesMap.find(second);
      if (firstSite == properties.sitesMap.end() ||
          secondSite == properties.sitesMap.end()) {
        continue;
      }

      operation->second->siteFidelities_.push_back(
          {.sites = {firstSite->second, secondSite->second}, .value = *value});
      if (!directed && firstSite->second != secondSite->second) {
        operation->second->siteFidelities_.push_back({
            .sites = {secondSite->second, firstSite->second},
            .value = *value,
        });
      }
    }
  }
}
