# Supported QDMI interface

The Amazon Braket implementation exposes the standard QDMI lifecycle, session,
site, operation, job, and result interfaces. Standard values not listed on this
page return `QDMI_ERROR_NOTSUPPORTED`.

## Device status

The current UTC time must be inside a public execution window for an online
device to be reported as idle. When the session has
`AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN` set, public
execution windows are ignored because the session targets a reserved window.

| Amazon Braket status                         | QDMI status                      | Meaning                                                  |
| -------------------------------------------- | -------------------------------- | -------------------------------------------------------- |
| `ONLINE`, in window, queue below 5           | `QDMI_DEVICE_STATUS_IDLE`        | Device is available for submission                       |
| `ONLINE`, outside window or queue at least 5 | `QDMI_DEVICE_STATUS_BUSY`        | Device accepts queued work but is not idle               |
| `ONLINE`, reservation set, queue below 5     | `QDMI_DEVICE_STATUS_IDLE`        | Reserved access is treated as available                  |
| `PAUSED`                                     | `QDMI_DEVICE_STATUS_BUSY`        | Device accepts submissions and queues them until online  |
| `OFFLINE`                                    | `QDMI_DEVICE_STATUS_MAINTENANCE` | Device is temporarily unavailable                        |
| `RETIRED`                                    | `QDMI_DEVICE_STATUS_OFFLINE`     | Device is permanently unavailable; submission is blocked |

```cpp
QDMI_Device_Status status;
AMAZON_BRAKET_QDMI_device_session_query_device_property(
    session, QDMI_DEVICE_PROPERTY_STATUS, sizeof(status), &status, nullptr);
```

## Device properties

| Property                                | Meaning                                    |
| --------------------------------------- | ------------------------------------------ |
| `QDMI_DEVICE_PROPERTY_NAME`             | Amazon Braket device name                  |
| `QDMI_DEVICE_PROPERTY_VERSION`          | Device-library version                     |
| `QDMI_DEVICE_PROPERTY_STATUS`           | Current mapped device status               |
| `QDMI_DEVICE_PROPERTY_LIBRARYVERSION`   | QDMI version                               |
| `QDMI_DEVICE_PROPERTY_QUBITSNUM`        | Number of exposed QDMI sites               |
| `QDMI_DEVICE_PROPERTY_STATUSSNAPSHOT`   | Status and queue length in one response    |
| `QDMI_DEVICE_PROPERTY_QUEUELENGTH`      | Current queued-task count                  |
| `QDMI_DEVICE_PROPERTY_SITES`            | Qubit handles                              |
| `QDMI_DEVICE_PROPERTY_OPERATIONS`       | Native gate handles                        |
| `QDMI_DEVICE_PROPERTY_COUPLINGMAP`      | Flat source-target site pairs              |
| `QDMI_DEVICE_PROPERTY_ISFULLYCONNECTED` | Whether every ordered site pair is coupled |

A fully connected device omits the coupling map. On a device with restricted
connectivity, the coupling map lists its ordered pairs.

## Site properties

| Property                   | Meaning                                         |
| -------------------------- | ----------------------------------------------- |
| `QDMI_SITE_PROPERTY_INDEX` | Site index                                      |
| `QDMI_SITE_PROPERTY_NAME`  | Site name                                       |
| `QDMI_SITE_PROPERTY_T1`    | Relaxation time, when reported by Amazon Braket |
| `QDMI_SITE_PROPERTY_T2`    | Dephasing time, when reported by Amazon Braket  |

## Operation properties

Query `QDMI_OPERATION_PROPERTY_PARAMETERDOMAIN` for the angles a native gate
supports. Rigetti RX supports four angles (−π, −π/2, π/2, and π radians). IonQ
ZZ supports angles from −π/2 to π/2 radians, and AQT XX from 0 to π/2. AQT PRX
supports a rotation angle from 0 to π and a phase from 0 to 2π. All ranges
include their bounds. For other operations, the query returns
`QDMI_ERROR_NOTSUPPORTED` and clients treat their numeric parameters as
unrestricted.

| Property                                         | Meaning                                                 |
| ------------------------------------------------ | ------------------------------------------------------- |
| `QDMI_OPERATION_PROPERTY_NAME`                   | Operation accepted by the device's OpenQASM action      |
| `QDMI_OPERATION_PROPERTY_QUBITSNUM`              | Fixed gate arity, when known                            |
| `QDMI_OPERATION_PROPERTY_PARAMETERSNUM`          | Number of scalar OpenQASM arguments, when representable |
| `QDMI_OPERATION_PROPERTY_SITES`                  | Ordered placements for restricted or calibrated gates   |
| `QDMI_OPERATION_PROPERTY_ISAPPLICABLEEVERYWHERE` | Whether a local gate supports every ordered site tuple  |
| `QDMI_OPERATION_PROPERTY_FIDELITY`               | Gate or readout fidelity, when reported                 |
| `QDMI_OPERATION_PROPERTY_DURATION`               | Gate or readout duration, when reported                 |

Single-qubit gates and fixed three-qubit gates support every ordered tuple of
distinct sites of their arity. Two-qubit gates follow the device's connectivity.
Gates available everywhere omit their site tuples unless the list is needed to
query site-dependent fidelity. Global phase supports the empty placement.
Simulators report universal applicability for their variable-width unitary and
Kraus operations. Operations with unknown applicability return
`QDMI_ERROR_NOTSUPPORTED`.

Fidelities, durations, and coherence times come from the `standardized` part of
the Amazon Braket device capabilities:

| Provider | Native single-qubit gates          | Two-qubit gates | `measure` | Durations | T1 and T2 |
| -------- | ---------------------------------- | --------------- | --------- | --------- | --------- |
| AQT      | Per site for `prx`, or the average | Average         | Average   | Yes       | One value |
| IonQ     | Average for `gpi` and `gpi2`       | Average         | Average   | Yes       | One value |
| IQM      | Per site for `prx`                 | Per site pair   | Per site  | No        | Per site  |
| Rigetti  | Per site for `rx`                  | Per site pair   | Per site  | No        | Per site  |

Single-qubit fidelities are randomized benchmarking results and serve as an
estimate for all rotation angles. If a device reports both kinds, the driver
uses the simultaneous result. Query an average with or without sites. `rz` is a
virtual gate and has no calibration data. A missing or invalid value returns
`QDMI_ERROR_NOTSUPPORTED`.

## Job properties

QPU programs must be compiled to the device's native gates and physical site
indices before submission. The device wraps flat OpenQASM 3 gate statements in
`#pragma braket verbatim` and leaves terminal measurements outside the box. This
applies to individual programs and ProgramSets. Before sending any program, the
device removes `include "stdgates.inc";`: Braket supplies its native gates but
rejects this standard declaration. Stored source is unchanged. Existing verbatim
and simulator programs are otherwise forwarded unchanged.

Automatic wrapping accepts an OpenQASM 3 header, one optional bit array with an
optional binary-string initializer, native gate calls on physical qubits, and
terminal measurement assignments. Register names, whitespace, and comments do
not affect recognition. Barriers remain in the gate sequence. Bare global phases
are omitted because they do not affect sampled results. Programs with other
includes, gate definitions, virtual qubits, or control flow are forwarded
without automatic wrapping.

For simulators without physical-qubit support, the same flat programs use dense
virtual indices and measure all addressed qubits when required by device
metadata. For ProgramSets, the device reuses the submitted OpenQASM when a
result references a source file. Reopened tasks fetch the file from S3. See
[Job results](#job-results) for output ordering. The device does not compile or
route circuits.

| Property                                             | Meaning                              |
| ---------------------------------------------------- | ------------------------------------ |
| `QDMI_DEVICE_JOB_PROPERTY_ID`                        | QuantumTask ARN after submission     |
| `QDMI_DEVICE_JOB_PROPERTY_PROGRAMFORMAT`             | Current program format               |
| `QDMI_DEVICE_JOB_PROPERTY_PROGRAMSNUM`               | Number of programs in input order    |
| `QDMI_DEVICE_JOB_PROPERTY_SHOTSNUM`                  | Current shot count                   |
| `QDMI_DEVICE_JOB_PROPERTY_QUEUEPOSITION`             | Jobs ahead while the task is queued  |
| `AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI` | Resolved S3 result directory         |

`AMAZON_BRAKET_QDMI_device_job_get_program_status` queries a ProgramSet outcome
by input index.

Querying `QDMI_DEVICE_JOB_PROPERTY_QUEUEPOSITION` performs a fresh
`GetQuantumTask` request with the `QueueInfo` additional attribute. The query
returns `QDMI_ERROR_BADSTATE` unless the refreshed task status is `QUEUED`, and
`QDMI_ERROR_NOTSUPPORTED` if AWS does not provide a trustworthy position.

Querying `AMAZON_BRAKET_QDMI_DEVICE_JOB_PROPERTY_OUTPUTS3URI` refreshes the task
metadata and lets external tooling find its recorded `s3://bucket/directory`,
including for the automatic standard regional bucket. It returns
`QDMI_ERROR_BADSTATE` until Amazon Braket provides the result location.

An existing QuantumTask can be opened from its ARN. The opened handle exposes
the ARN and shot count, can be checked, waited for, canceled, and used to
retrieve results, but cannot be reconfigured or submitted again.

## Job status

| Event or Amazon Braket status             | QDMI job status             |
| ----------------------------------------- | --------------------------- |
| Local configurable job                    | `QDMI_JOB_STATUS_CREATED`   |
| Local submission pending or AWS `CREATED` | `QDMI_JOB_STATUS_SUBMITTED` |
| AWS `QUEUED`                              | `QDMI_JOB_STATUS_QUEUED`    |
| AWS `RUNNING`                             | `QDMI_JOB_STATUS_RUNNING`   |
| AWS `COMPLETED`                           | `QDMI_JOB_STATUS_DONE`      |
| AWS `FAILED`                              | `QDMI_JOB_STATUS_FAILED`    |
| Local cancellation or AWS `CANCELLED`     | `QDMI_JOB_STATUS_CANCELED`  |

The job becomes `SUBMITTED` when its request is queued locally, before AWS
acceptance. Reconfiguration and repeated submission return
`QDMI_ERROR_BADSTATE`. See
[Concurrent submission](usage.md#concurrent-submission) for cancellation and
job-lifetime behavior.

## Job results

| Result                        | Representation                              |
| ----------------------------- | ------------------------------------------- |
| `QDMI_JOB_RESULT_SHOTS`       | Comma-separated shot bitstrings             |
| `QDMI_JOB_RESULT_HIST_KEYS`   | Comma-separated histogram keys              |
| `QDMI_JOB_RESULT_HIST_VALUES` | `size_t` counts matching the histogram keys |

Shot strings and histogram keys place the highest classical bit index first.
Static readout supports one bit register, an optional binary-string initializer,
and indexed terminal assignments from physical qubits or one virtual register.
Unused bits retain their initial value, which defaults to zero. A program
without classical outputs returns empty bitstrings; Braket's implicit qubit
measurements do not add outputs. Each shot must contain one binary measurement
outcome for every qubit in Braket’s `measuredQubits` list, including qubits
absent from the classical output.

Source forms outside this static subset, such as control flow or multiple
registers, retain legacy descending measured-qubit order, with the lowest site
ID on the right. The same fallback applies when source metadata is unavailable;
it cannot recover classical outputs. The [Qiskit backend](qiskit.md) retains MQT
Core's result layout to restore the requested output positions from the
compiler's compact classical register.

## Lifecycle functions

| Function                                 | AWS SDK counterpart  | Purpose                        |
| ---------------------------------------- | -------------------- | ------------------------------ |
| `AMAZON_BRAKET_QDMI_device_initialize()` | `Aws::InitAPI()`     | Initialize the library once    |
| `AMAZON_BRAKET_QDMI_device_finalize()`   | `Aws::ShutdownAPI()` | Release library resources once |

## Session functions

| Function                                                       | AWS SDK counterpart         | Purpose                           |
| -------------------------------------------------------------- | --------------------------- | --------------------------------- |
| `AMAZON_BRAKET_QDMI_device_session_alloc()`                    | Internal allocation         | Allocate a session                |
| `AMAZON_BRAKET_QDMI_device_session_set_parameter()`            | Store session configuration | Set ARN, Region, and reservation  |
| `AMAZON_BRAKET_QDMI_device_session_init()`                     | AWS client construction     | Initialize the session            |
| `AMAZON_BRAKET_QDMI_device_session_free()`                     | Client destruction          | Release session resources         |
| `AMAZON_BRAKET_QDMI_device_session_query_device_property()`    | Lazy `GetDevice` schema     | Fetch and query device properties |
| `AMAZON_BRAKET_QDMI_device_session_query_site_property()`      | Cached `GetDevice` schema   | Query site properties             |
| `AMAZON_BRAKET_QDMI_device_session_query_operation_property()` | Cached `GetDevice` schema   | Query operation properties        |

## Job functions

| Function                                                        | AWS SDK counterpart             | Purpose                                     |
| --------------------------------------------------------------- | ------------------------------- | ------------------------------------------- |
| `AMAZON_BRAKET_QDMI_device_session_create_device_job()`         | Internal allocation             | Create a new QDMI job                       |
| `AMAZON_BRAKET_QDMI_device_session_retrieve_device_job_by_id()` | `GetQuantumTask()`              | Open an existing task by ARN                |
| `AMAZON_BRAKET_QDMI_device_job_set_parameter()`                 | Store job configuration         | Set shots and Braket options                |
| `AMAZON_BRAKET_QDMI_device_job_query_property()`                | Stored values or refreshed task | Query job properties                        |
| `AMAZON_BRAKET_QDMI_device_job_set_programs()`                  | Local configuration             | Set an ordered list of program payloads     |
| `AMAZON_BRAKET_QDMI_device_job_get_program()`                   | Stored values                   | Read one program payload by input index     |
| `AMAZON_BRAKET_QDMI_device_job_submit()`                        | `CreateQuantumTask()`           | Submit a QuantumTask                        |
| `AMAZON_BRAKET_QDMI_device_job_check()`                         | `GetQuantumTask()`              | Refresh task status                         |
| `AMAZON_BRAKET_QDMI_device_job_wait()`                          | Poll `GetQuantumTask()`         | Wait for completion                         |
| `AMAZON_BRAKET_QDMI_device_job_get_results()`                   | `S3Client::GetObject()`         | Retrieve results from S3                    |
| `AMAZON_BRAKET_QDMI_device_job_cancel()`                        | `CancelQuantumTask()`           | Cancel a task                               |
| `AMAZON_BRAKET_QDMI_device_job_free()`                          | Internal cleanup                | Release job resources                       |
