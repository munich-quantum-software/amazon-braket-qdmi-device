# Native job execution

Use
[MQT Core's QDMI client](https://mqt.readthedocs.io/projects/core/latest/qdmi/driver.html)
for device discovery, submission, and result retrieval. This page describes the
Amazon Braket execution model; {doc}`configuration` covers AWS credentials and
session settings, and {doc}`api` lists the supported native interfaces.

The device accepts OpenQASM 2 and 3 within
[Amazon Braket’s supported language subset](https://docs.aws.amazon.com/braket/latest/developerguide/braket-openqasm-supported-features.html).
QPU submissions must already use the device's native gates and physical sites.

## Execution architecture

```text
QDMI application
    |
    v
Amazon Braket QDMI Device
    device_session_init()       -> construct AWS clients
    first property query        -> BraketClient::GetDevice()
    device_job_submit()         -> queue CreateQuantumTask() on AWS worker pool
    device_job_check()          -> GetQuantumTask()
    device_job_get_results()    -> S3Client::GetObject()
    |
    v
Amazon Braket gate-model QPU or simulator
```

The device schema returned by `GetDevice` determines the QDMI sites,
connectivity, operations, and calibration data. Static properties are cached for
the session; open a new session to refresh them. Explicit device status and
queue-length queries each call `GetDevice`. To read both values from a single
response, use `QDMI_DEVICE_PROPERTY_STATUSSNAPSHOT`. An explicit count of zero
indicates an empty queue. If Braket supplies no queue entries, the count is
unknown and an online device conservatively reports busy. Cached properties and
submissions can proceed while a refresh is in flight. Results use the S3
location returned by Amazon Braket.

### Concurrent submission

`device_job_submit()` queues the request and returns before AWS acceptance.
Submit the whole batch before waiting for results. Each session uses separate
eight-worker pools for submission and result prefetch; these limit local HTTP
requests, not remote running tasks. Foreground reads use prefetched results when
available and can fetch results without waiting for the prefetch queue.

An unbounded `device_job_wait(job, 0)` polls every 160 ms for the first two
seconds of queueing or execution. After that, queued ProgramSets poll every 500
ms. Other tasks share one fast polling slot per session. Its holder checks every
160 ms, and the others check every 500 ms until the slot becomes available.
Timed waits keep the 160 ms interval. Explicit status checks query Braket
directly.

When a background check returns `QUEUED` for a ProgramSet, the worker waits at
least 500 ms before checking its status again. If a ProgramSet finishes between
checks without the device observing `RUNNING`, it may take longer to detect
completion.

For submitted ProgramSets, the device can start downloading results while Braket
reports `RUNNING`. This uses S3 listing requests when the caller has
`s3:ListBucket` permission. Results remain unavailable until the task reaches a
terminal state. The device checks the final manifest and object ETags and falls
back to normal downloads if it cannot verify an early result.

Submitted jobs are immutable and report `SUBMITTED` while AWS acceptance is
pending. Submission failures appear through `device_job_check()` and
`device_job_wait()` with status `FAILED`. Job IDs remain AWS QuantumTask ARNs,
so ID queries wait for pending acceptance. Avoid querying each ID immediately
after submission, which serializes the batch.

To stop unwanted work, call `device_job_cancel()` before freeing the job.
Requests still waiting locally are canceled immediately without creating a
QuantumTask. If `CreateQuantumTask` has already started, cancellation waits for
its ARN and sends a cancellation request to Braket. Check the job status to
confirm the outcome: a remote task can finish before cancellation takes effect.

Freeing a job or session stops background polling and drains pending worker
callbacks and HTTP requests. It does not wait for remote execution or cancel the
QuantumTask.

## Multiple circuits

Each QDMI job is one QuantumTask. A job with several programs becomes one
OpenQASM 3 ProgramSet. Each program uses the configured shot count; the
request's total shots are the program count multiplied by that value.

The device declines a program group with `QDMI_ERROR_NOTSUPPORTED` before
submission when any of these checks fails:

- The format is OpenQASM 2 or OpenQASM 3.
- The shot count lies within the device's advertised `shotsRange`. This check
  also applies to a single program.
- For several programs, the device advertises ProgramSets. SV1 and DM1 do not.
- For several programs, the count does not exceed `maximumExecutables`, and the
  total shots lie between `minimumTotalShots` and `maximumTotalShots`.

When you submit several circuits with [Qiskit](qiskit.md) or
[PennyLane](pennylane.md), MQT Core checks whether the group fits and splits it
into smaller jobs when needed. Different shot counts or formats require separate
jobs. The [CUDA-Q example](cudaq.md#sample-a-kernel) samples one kernel per
call, so each call submits a separate QuantumTask.

For direct QDMI use, pass the ordered program pointers and sizes to
`AMAZON_BRAKET_QDMI_device_job_set_programs`. A null program-pointer array
probes the format and count against the current shot count without storing
programs. Setting `QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM` after storing programs
repeats the checks and keeps the previous value when they fail. The default shot
count is 100. The implementation supports one fully bound OpenQASM 3 executable
per program; parameter sweeps are not supported.

Program and result indices follow input order. Use
`AMAZON_BRAKET_QDMI_device_job_get_program` to read a stored program; historical
task payloads may be unavailable. ProgramSets expose
`AMAZON_BRAKET_QDMI_device_job_get_program_status` after the task finishes,
allowing completed circuits to retain their results when another circuit fails
or is cancelled. MQT Core can retry failed circuits without repeating successful
ones. While the task is active, the status query returns `QDMI_ERROR_BADSTATE`;
ordinary single-circuit tasks return `QDMI_ERROR_NOTSUPPORTED`. Result-download
errors remain errors and do not trigger another execution.

A retrieved ProgramSet preserves its program count and indexed outcomes. Foreign
ProgramSets that expand programs into multiple executables cannot be reopened.
See
[AWS ProgramSets](https://docs.aws.amazon.com/braket/latest/developerguide/braket-batching-tasks.html)
for the service model and device capabilities.
