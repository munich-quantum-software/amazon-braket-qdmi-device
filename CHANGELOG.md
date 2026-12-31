<!-- Entries in each category are sorted by merge time, with the latest PRs appearing first. -->

# Changelog

All notable changes to this project will be documented in this file.

The format is based on a mixture of [Keep a Changelog] and [Common Changelog].
This project adheres to [Semantic Versioning], with the exception that minor
releases may include breaking changes.

## [Unreleased]

### Added

- ✨ Read device status and queue length with one Braket `GetDevice` request
  ([#406]) ([**@burgholzer**])
- ✨ Expose fidelities and coherence times for AQT, IonQ, and Rigetti devices,
  and gate and readout durations for AQT and IonQ ([#403]) ([**@burgholzer**])

### Changed

- ⚡ Keep cached device properties and submissions available while a device
  status or queue query is in flight ([#405]) ([**@burgholzer**])
- ⚡ Reduce status requests for queued Braket ProgramSets while waiting for
  results ([#404]) ([**@burgholzer**])
- ⚡ Reduce `GetQuantumTask` requests when waiting for several long-running
  tasks in one session ([#402]) ([**@burgholzer**])
- ⚡ Prefetch ProgramSet results as Braket publishes them to S3 ([#387])
  ([**@burgholzer**])

### Fixed

- 🐛 Report that ZZ on IonQ devices also supports angles from −π/2 to 0.
  Compiled programs with negative angles need fewer gates ([#403])
  ([**@burgholzer**])
- 🐛 Report the angles that PRX and XX support on AQT devices. Compiled programs
  could contain angles that Amazon Braket rejects ([#403]) ([**@burgholzer**])
- ⚡ Start prefetching ProgramSet results when a foreground status check
  observes `RUNNING` between background polls ([#401]) ([**@burgholzer**])
- 🐛 Expose IQM readout fidelities and PRX fidelity estimates for each
  calibrated site ([#399]) ([**@burgholzer**])

## [1.5.0] - 2026-12-23

### Added

- ✨ Reuse an open QDMI device in PennyLane with `device=` ([#378])
  ([**@burgholzer**])
- 📦 Add the `cudaq` extra for CUDA-Q and the `mqt-core` extra for direct QDMI
  access ([#378]) ([**@burgholzer**])
- ✨ Set HTTP request timeouts in milliseconds. Use
  `QDMI_DEVICE_SESSION_PARAMETER_REQUESTTIMEOUT` with a `uint64_t` in C or
  `request_timeout_ms` in Python. The timeout applies to Braket, S3, and STS
  requests ([#375]) ([**@burgholzer**])
- ✨ Support PennyLane 2 alongside PennyLane Classic ([#368])
  ([**@burgholzer**])
- ✨ Expose typed aliases for custom QDMI values in Python. Use `open_device`
  and `job_parameters` to configure sessions and jobs. Override the S3 result
  destination per Qiskit job ([#355]) ([**@marcelwa**])
- 📦 Ship installable C++ archives for Linux, macOS, and Windows with GitHub
  Releases ([#342]) ([**@marcelwa**], [**@denialhaag**])
- ✨ Report full connectivity and operation applicability through standard QDMI
  properties ([#353]) ([**@burgholzer**])
- 🧪 Run the shared QDMI device conformance tests with an offline fixture
  ([#280]) ([**@marcelwa**], [**@burgholzer**])
- 📦 Provide wheels for Windows ARM64 ([#336]) ([**@burgholzer**])

### Changed

- ⚡ Fetch results in parallel when reading a reopened ProgramSet ([#384])
  ([**@burgholzer**])
- ⚡ Fetch ProgramSet results in parallel, reuse submitted OpenQASM and compute
  histograms once on demand ([#380]) ([**@flowerthrower**], [**@burgholzer**])
- 💥 Use `AmazonBraketDevice("amazon.braket.sv1", wires=2)` or
  `qp.device("amazon.braket.sv1", wires=2)` in place of the per-device PennyLane
  classes. Pass an explicit ARN with `device_arn=` ([#378]) ([**@burgholzer**])
- 💥 Set the PennyLane result destination with
  `output_s3_uri="s3://my-bucket/tasks"` instead of
  `s3_destination_folder=("my-bucket", "tasks")`. Keep the ARN and destination
  in your application if you need to inspect the supplied overrides ([#378])
  ([**@burgholzer**])
- 💥 Reject conflicting device IDs and session settings when reusing an open
  device in Qiskit or PennyLane. Pass only `device=` to keep its settings
  ([#378]) ([**@burgholzer**])
- 💥 Use the standard QDMI job reservation ID to select and inspect Braket
  reservations ([#365]) ([**@burgholzer**])
- 💥 Select the backend with the standard QDMI `BACKEND` session parameter. Pass
  the device ARN to `BACKEND` instead of `BASEURL` ([#356]) ([**@marcelwa**],
  [**@burgholzer**])
- ⬆️ Require MQT Core 4.3.0 or later for the Python integrations ([#347])
  ([**@burgholzer**])
- 💥 Replace operation `CUSTOM2` with `QDMI_OPERATION_PROPERTY_PARAMETERDOMAIN`
  for native Rigetti RX and IonQ ZZ angles ([#347]) ([**@burgholzer**])
- ⬆️ Update [munich-quantum-toolkit/workflows] to `v3.1.1` ([#338], [#382])
  ([**@denialhaag**])

### Fixed

- 🐛 Keep Braket result workers available between status polls ([#385])
  ([**@burgholzer**])
- 🐛 Let the driver resolve the ARN for `amazon.braket.default` from the
  catalogue or `AMAZON_BRAKET_DEVICE_ARN` in Python ([#378]) ([**@burgholzer**])
- 🐛 Open a Qiskit backend with `AmazonBraketBackend.from_device_id()` ([#378])
  ([**@burgholzer**])
- 🐛 Ignore the size argument when probing session and job parameter support
  with a null value ([#280]) ([**@marcelwa**], [**@burgholzer**])
- 🐛 Return `QDMI_ERROR_BADSTATE` when submitting a job without a program or
  querying its unset program format ([#280]) ([**@marcelwa**],
  [**@burgholzer**])
- 🐛 Build Linux wheels with OpenSSL 3 for both libcurl and the AWS SDK, so the
  device loads in applications that already use OpenSSL 3 ([#344])
  ([**@burgholzer**])

## [1.4.3] - 2026-11-24

### Changed

- ⬆️ Update the AWS SDK for C++ to 1.11.936 ([#330])
- ⚡️ Request QuantumTask queue information only when querying a task's queue
  position ([#326]) ([**@kshitijc**], [**@burgholzer**])
- ⬆️ Require CMake 3.28 or newer for source builds. Native tests use GoogleTest
  1.18.0 or newer ([#324], [#328]) ([**@burgholzer**])
- 🔧 Fetch the pinned QDMI source by default and check its exported CMake target
  version ([#322]) ([**@burgholzer**])

### Fixed

- 🐛 Report the number of qubits in the exposed topology. This lets clients
  compile for devices such as IQM Garnet when the connectivity graph contains
  fewer sites than the advertised qubit count ([#327]) ([**@burgholzer**])

## [1.4.2] - 2026-11-23

### Changed

- ⬆️ Update the AWS SDK for C++ to 1.11.935. Users who set
  `AWS_NEW_RETRIES_2026=false` can select legacy retries with
  `AWS_RETRY_MODE=legacy` ([#320]) ([**@burgholzer**])

### Fixed

- 🐛 Keep paused Amazon Braket devices queryable and report their status as busy
  ([#320]) ([**@burgholzer**])

## [1.4.1] - 2026-11-15

### Changed

- ⬆️ Update MQT Core to 4.2.1 ([#312]) ([**@marcelwa**], [**@burgholzer**])
- ⬆️ Require Python 3.11.5 or newer ([#312]) ([**@burgholzer**])

### Fixed

- 🐛 Find and link an installed AWS SDK on case-sensitive file systems instead
  of always downloading and building one ([#314]) ([**@burgholzer**])
- 🐛 Decline single programs outside the device's advertised shot range before
  submission, so clients can split or adjust jobs early ([#310])
  ([**@burgholzer**])

## [1.4.0] - 2026-11-10

### Added

- ✨ Expose operation parameter constraints through
  `AMAZON_BRAKET_QDMI_OPERATION_PROPERTY_MQT_PARAMETERS` ([#288])
  ([**@burgholzer**])

### Changed

- ⬆️ Update MQT Core to 4.2.0 ([#302]) ([**@denialhaag**])
- ♻️ Use MQSC Orchestrator for Slurm deployment and monitoring, and remove
  duplicated application examples ([#288], [#302]) ([**@burgholzer**],
  [**@denialhaag**])
- ♻️ Report fully connected devices through
  `mqt.compiler-target.v1:all-to-all-homogeneous` in device CUSTOM2; their
  coupling map and operation site lists return `QDMI_ERROR_NOTSUPPORTED`
  ([#288]) ([**@burgholzer**])

### Fixed

- 🐛 Report native IonQ GPI/GPI2/ZZ capabilities and the ZZ angle range for
  native compilation and verbatim submission ([#288]) ([**@burgholzer**])
- 🐛 Accept the standard OpenQASM library include and remove it only from the
  Braket request, preserving stored source ([#288]) ([**@burgholzer**])
- 🐛 Preserve Qiskit classical readout and PennyLane measurement order through
  MQT Core's shared compiler, native serializer, and result layout, including
  permuted destinations and unused classical bits ([#288]) ([**@burgholzer**])
- 🐛 Package native OpenQASM programs for simulator execution or QPU verbatim
  submission ([#288]) ([**@burgholzer**])
- 🐛 Recover classical outputs from the submitted program, including unused bits
  and empty outputs, for fresh and reopened tasks and ProgramSets ([#288])
  ([**@burgholzer**])

## [1.3.1] - 2026-10-16

### Fixed

- 🐛 Use Braket's `measuredQubits` metadata to order shots and histogram keys
  consistently across devices, including Rigetti, and reject malformed
  measurement results ([#270]) ([**@burgholzer**])

## [1.3.0] - 2026-10-14

### Added

- 🧪 Run authenticated eight-shot SV1 jobs through Qiskit and PennyLane in the
  shared Slurm cluster ([#237]) ([**@flowerthrower**], [**@burgholzer**])
- ✨ Publish an installed QDMI manifest so MQT Core can discover
  `amazon.braket.default` without loading the provider library ([#239])
  ([**@burgholzer**])
- ✨ Submit compatible circuits in one native Braket ProgramSet, using separate
  tasks on devices without ProgramSets ([#245]) ([**@burgholzer**])
- ✨ Query indexed program payloads, retain results after partial failure, and
  report canceled programs without a result manifest ([#245])
  ([**@burgholzer**])
- ✨ Enable optional AWS SDK logging through `AMAZON_BRAKET_QDMI_LOG_LEVEL` to
  diagnose service errors and retries ([#243]) ([**@burgholzer**])

### Changed

- ⬆️ Update MQT Core to 4.1.1 ([#263], [#268]) ([**@burgholzer**],
  [**@denialhaag**])
- ⬆️ Update QDMI to 1.4.0 ([#263]) ([**@burgholzer**])
- ♻️ Use MQT Core's shared Slurm deployment and device-wheel discovery in one
  environment ([#237]) ([**@flowerthrower**], [**@burgholzer**])
- 👷 Run GitHub Actions, documentation, and Slurm fixture builds on Ubuntu 26.04
  with Slurm 25.11, shared OpenSSL on Linux, and OpenSSL 3 in macOS C++ CI
  ([#233]) ([**@denialhaag**], [**@burgholzer**])
- ✨ Open Braket devices in independent MQT Core driver sessions while retaining
  stable-ID SDK entry points ([#239]) ([**@burgholzer**])
- 👷 Enable testing on Python 3.15 ([#258]) ([**@denialhaag**])
- 💥 Adopt QDMI 1.4 headers and remove the calibration advisory property while
  preserving the remaining enum values for binary compatibility with existing
  QDMI clients ([#236]) ([**@burgholzer**])
- ⬆️ Update the AWS SDK for C++ to 1.11.908 ([#241]) ([#233])
  ([**@burgholzer**])
- 🛡️ Enable the SDK's 2026 retry behavior unless explicitly configured, and
  default to 10 request attempts while honoring AWS retry settings ([#241])
  ([**@burgholzer**])

### Removed

- 🗑️ Remove the device-specific SPANK plugin and its duplicated Slurm cluster
  configuration ([#237]) ([**@flowerthrower**], [**@burgholzer**])

### Fixed

- 🐛 Report authentication failures in live CI tests. Executable documentation
  reports missing Amazon Braket permissions without failing the build ([#237],
  [#267]) ([**@flowerthrower**], [**@burgholzer**], [**@denialhaag**])
- 🐛 Accept live device connectivity graphs that omit unavailable qubits while
  retaining the advertised qubit count ([#236]) ([**@burgholzer**])
- 🐛 Cancel queued submissions locally without creating unwanted QuantumTasks
  ([#244]) ([**@burgholzer**])
- 🐛 Retry temporary Braket service-quota errors during task submission through
  the AWS SDK ([#241]) ([**@burgholzer**])

## [1.2.0] - 2026-09-12

### Changed

- ⬆️ Update MQT Core to 4.0.0 in the Qiskit and PennyLane extras ([#203],
  [#219]) ([**@burgholzer**], [**@denialhaag**])
- 🧪 Let explicitly enabled local PennyLane SV1 tests use the standard AWS
  credential provider chain while retaining CI-only cost controls ([#203])
  ([**@burgholzer**])
- ⚡ Overlap QuantumTask submission and result retrieval, and cache device
  metadata ([#205]) ([**@burgholzer**])
- 💥 Drop support for x86 macOS and stop publishing the respective wheels
  ([#194]) ([**@denialhaag**])
- ⬆️ Raise the macOS deployment target to 13.3 ([#194]) ([**@denialhaag**])

### Fixed

- ⚡ Keep local and unsupported device-property queries offline while preserving
  fresh status and queue queries ([#217]) ([**@burgholzer**])

## [1.1.1] - 2026-08-26

### Changed

- 📝 Clarify the roles and installation boundaries of the native Runtime,
  optional SPANK plugin, Python adapters, and MQT Core on Slurm clusters
  ([#193]) ([**@burgholzer**])

### Fixed

- 🐛 Make repaired Linux wheels use the host CA trust store for AWS requests and
  include actionable AWS error messages in diagnostics ([#193])
  ([**@burgholzer**])

## [1.1.0] - 2026-08-25

### Added

- ✨ Add a Qiskit backend with Amazon Braket operation mappings, barriers, and
  self-contained OpenQASM 3 ([#192]) ([**@burgholzer**])
- 📝 Document Slurm and SPANK deployment, license-selected workloads, and live
  SV1 execution ([#192]) ([**@burgholzer**])
- ✨ Add PennyLane support for `amazon.braket.default` and every concrete device
  in the installed catalogue ([#168]) ([**@burgholzer**])
- 📝 Add Sphinx and MyST documentation for installation, configuration,
  capabilities, usage, and a standalone native API generated with Doxygen
  without Breathe ([#176]) ([**@burgholzer**])
- ✨ Install a relocatable catalogue containing `amazon.braket.default` and
  convenient definitions for supported backends, and expose each device's
  broader OpenQASM operation set, including measurement, through a custom QDMI
  property ([#171]) ([**@burgholzer**])
- ✨ Retrieve existing Amazon Braket QuantumTasks by their QDMI job IDs ([#160])
  ([**@burgholzer**])
- ✨ Expose current device queue length and queued job position through QDMI,
  refreshing Amazon Braket task status for every position query ([#167])
  ([**@burgholzer**])
- ✨ Expose AWS QuantumTask ARNs as QDMI job IDs ([#157]) ([**@burgholzer**])
- ✨ Add an optional GPL-licensed Slurm SPANK plugin for validating Amazon
  Braket devices and injecting QDMI session configuration, including the
  distinct plugin and core library license texts ([#134]) ([**@flowerthrower**],
  [**@burgholzer**])
- ✨ Export the stable Amazon Braket device ID and symbol prefix for MQT Core
  configuration and runtime packaging ([#147]) ([**@burgholzer**])
- ✨ Use the AWS SDK default credential provider chain when no explicit session
  credentials are configured ([#150]) ([**@burgholzer**])

### Changed

- ⬆️ Update QDMI to 1.3.3, the AWS SDK for C++ to 1.11.876, and MQT Core to
  3.9.1 ([#192]) ([**@burgholzer**])
- 💥 Require Python 3.11, advertise Python 3.15, and update scikit-build-core
  and cibuildwheel configuration ([#192]) ([**@burgholzer**])
- ♻️ Make the optional Slurm SPANK plugin inject the installed catalogue and AWS
  configuration references, with MQT Core performing device preflight ([#173])
  ([**@burgholzer**])
- ♻️ Use the AWS SDK default credential provider chain for all AWS clients and
  automatic regional result bucket, with optional process and per-job overrides
  ([#172]) ([**@burgholzer**])
- ♻️ Parse all gate-model capability documents through one schema-driven
  pipeline while preserving provider-specific calibration enrichment ([#171])
  ([**@burgholzer**])
- 💥 Prefix Amazon Braket-specific QDMI parameter aliases with the
  `AMAZON_BRAKET_` vendor namespace and add a semantic device-ARN alias that
  retains the existing `BASEURL` mapping ([#149]) ([**@burgholzer**])
- ⬆️ Update QDMI to version 1.3.2 ([#130]) ([**@denialhaag**])

### Fixed

- 🐛 Reject malformed or oversized SPANK job environment values instead of
  treating them as absent ([#173]) ([**@burgholzer**])
- 🐛 Make parameter capability probes side-effect free, preserve AWS permission
  errors, and keep all live AWS tests out of the default CTest suite ([#172])
  ([**@burgholzer**])
- 🐛 Preserve numeric site ordering, expose coherence times through QDMI's
  integer duration ABI, keep retired-device status queryable, and prevent C++
  exceptions from crossing the C API boundary ([#171]) ([**@burgholzer**])
- 🐛 Convert Amazon Braket measurement rows to QDMI basis-state order ([#175])
  ([**@burgholzer**])
- 🐛 Validate that QDMI site and operation query handles belong to an
  initialized device session before dereferencing them ([#166])
  ([**@burgholzer**])
- 🐛 Report exact Braket operation signatures, sites, and available fidelities
  through QDMI ([#158]) ([**@burgholzer**])
- 🐛 Interpret QDMI job wait timeouts in seconds ([#156]) ([**@burgholzer**])
- 🐛 Normalize histogram keys as a comma-separated QDMI string ([#159])
  ([**@burgholzer**])

## [1.0.1] - 2026-06-26

### Fixed

- 👷 Fix deployment to PyPI by configuring job to use `ubuntu-latest` instead of
  `ubuntu-slim` ([#117]) ([**@denialhaag**])

## [1.0.0] - 2026-06-26

_This is the initial release of the `amazon-braket-qdmi-device` project._

### Added

- ✨ Add initial version of the Amazon Braket QDMI Device ([**@flowerthrower**],
  [**@burgholzer**])

<!-- Version links -->

[unreleased]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.5.0...HEAD
[1.5.0]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.4.3...v1.5.0
[1.4.3]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.4.2...v1.4.3
[1.4.2]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.4.1...v1.4.2
[1.4.1]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.4.0...v1.4.1
[1.4.0]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.3.1...v1.4.0
[1.3.1]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.3.0...v1.3.1
[1.3.0]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.2.0...v1.3.0
[1.2.0]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.1.1...v1.2.0
[1.1.1]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.1.0...v1.1.1
[1.1.0]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/compare/v1.0.1...v1.1.0
[1.0.1]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/releases/tag/v1.0.1
[1.0.0]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/releases/tag/v1.0.0

<!-- PR links (sorted by PR number in descending order) -->

[#406]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/406
[#405]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/405
[#404]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/404
[#403]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/403
[#402]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/402
[#401]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/401
[#399]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/399
[#387]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/387
[#385]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/385
[#384]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/384
[#382]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/382
[#380]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/380
[#378]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/378
[#375]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/375
[#368]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/368
[#365]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/365
[#356]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/356
[#355]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/355
[#353]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/353
[#347]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/347
[#344]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/344
[#342]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/342
[#338]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/338
[#336]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/336
[#330]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/330
[#328]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/328
[#327]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/327
[#326]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/326
[#324]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/324
[#322]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/322
[#320]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/320
[#314]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/314
[#312]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/312
[#310]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/310
[#302]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/302
[#288]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/288
[#280]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/280
[#270]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/270
[#268]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/268
[#267]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/267
[#263]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/263
[#258]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/258
[#245]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/245
[#244]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/244
[#243]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/243
[#241]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/241
[#239]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/239
[#237]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/237
[#236]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/236
[#233]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/233
[#219]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/219
[#217]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/217
[#205]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/205
[#203]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/203
[#194]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/194
[#193]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/193
[#192]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/192
[#176]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/176
[#175]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/175
[#173]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/173
[#172]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/172
[#171]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/171
[#168]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/168
[#167]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/167
[#166]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/166
[#160]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/160
[#159]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/159
[#158]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/158
[#157]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/157
[#156]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/156
[#150]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/150
[#149]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/149
[#147]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/147
[#134]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/134
[#130]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/130
[#117]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/pull/117

<!-- Contributor -->

[**@flowerthrower**]: https://github.com/flowerthrower
[**@marcelwa**]: https://github.com/marcelwa
[**@burgholzer**]: https://github.com/burgholzer
[**@denialhaag**]: https://github.com/denialhaag
[**@kshitijc**]: https://github.com/kshitijc

<!-- General links -->

[Keep a Changelog]: https://keepachangelog.com/en/1.1.0/
[Common Changelog]: https://common-changelog.org
[Semantic Versioning]: https://semver.org/spec/v2.0.0.html
[munich-quantum-toolkit/workflows]: https://github.com/munich-quantum-toolkit/workflows
