# AWS and job configuration

## Authentication

The device uses the
[AWS SDK for C++ default credential provider chain](https://docs.aws.amazon.com/sdk-for-cpp/v1/developer-guide/credproviders.html)
for Amazon Braket, S3, and STS. The chain supports environment credentials,
shared AWS profiles, `credential_process`, web identity, container credentials,
and instance roles. It also refreshes temporary credentials.

Select the required AWS profile or another credential source before starting the
process. For example:

```console
export AWS_PROFILE=hpc-quantum
```

Do not store access keys or session tokens in a QDMI device definition. The
generic QDMI `AUTHFILE`, `USERNAME`, `PASSWORD`, and `TOKEN` session parameters
return `QDMI_ERROR_NOTSUPPORTED`.

Linux wheels contain their HTTP and TLS libraries but use the host's CA trust
store. The provider discovers the standard system CA bundle automatically. Set
`AWS_CA_BUNDLE` to an explicit PEM bundle when the host uses a private CA or a
nonstandard location. `SSL_CERT_FILE` is also supported when `AWS_CA_BUNDLE` is
not set. An invalid explicit path is reported by the AWS client; certificate
verification is never disabled.

## Retries and quotas

The device uses AWS SDK retries, defaulting to `standard` mode and up to
**10 total attempts** per request. Configure retries through AWS environment
variables or your AWS profile before initialization. For example:

```console
export AWS_MAX_ATTEMPTS=15
```

See the [AWS retry reference] for `AWS_RETRY_MODE`, attempt limits, profile
settings, and retry behavior.

Set `AWS_RETRY_MODE=legacy` to select the SDK's legacy retry behavior.

Task submissions also retry `ServiceQuotaExceededException`. Retries are
bounded: persistent quota exhaustion can still fail a submission. Increase
`AWS_MAX_ATTEMPTS`, reduce concurrent work, or request an adjustable
[Amazon Braket quota] increase when needed.

[AWS retry reference]: https://docs.aws.amazon.com/sdkref/latest/guide/feature-retry-behavior.html
[Amazon Braket quota]: https://docs.aws.amazon.com/braket/latest/developerguide/braket-quotas.html

## Diagnostics

To see AWS service errors and SDK retry delays, enable logging before starting
the application:

```console
export AMAZON_BRAKET_QDMI_LOG_LEVEL=warn
```

The setting accepts `off` (the default), `fatal`, `error`, `warn`, `info`,
`debug`, and `trace`, ignoring case. An unset or empty value disables logging;
an invalid value makes device initialization fail. The SDK writes
`aws_sdk_*.log` files in the working directory. Higher verbosity can include
request and response details; use `warn` for routine retry diagnosis.

Logging is process-wide and configured when the SDK first initializes. If your
application initializes the SDK before the device, configure logging there. See
the
[AWS SDK logging guide](https://docs.aws.amazon.com/sdk-for-cpp/v1/developer-guide/logging.html)
for log levels and output behavior.

For structured request-attempt metrics, the SDK also supports Client Side
Monitoring (CSM), independently of logging. Set `AWS_CSM_ENABLED=true`,
`AWS_CSM_HOST=127.0.0.1`, and `AWS_CSM_PORT=31000` before initialization and
start a local UDP JSON receiver on that port. Count `ApiCallAttempt` events by
`Api` and `AwsException` to distinguish submission retries from polling errors.
These count HTTP attempts, not distinct failed QuantumTasks.

## Device session

Choose a [named device](device_catalog.md) to use its ARN and AWS Region. For
`amazon.braket.default`, pass `device_arn` or set `AMAZON_BRAKET_DEVICE_ARN`.

Explicit session settings override catalogue values. If you change a named
device's ARN to one in another Region, pass the matching `region` too.

For a missing Region or reservation, the device checks `AWS_REGION` and
`AMAZON_BRAKET_RESERVATION_ARN`, respectively. If the Region is still unset, the
device uses the Region from the ARN or `us-east-1` for a global ARN.

### Reuse a session

To use an existing [S3 destination](#s3-result-destination), replace the URI
below with one your AWS identity can write to.

```python
from amazon.braket.qdmi import job_parameters, open_device

device = open_device("amazon.braket.sv1", request_timeout_ms=30_000)
parameters = job_parameters(output_s3_uri="s3://my-bucket/my-prefix")
```

With
[MQT Core's status snapshot API](https://github.com/munich-quantum-toolkit/core/pull/4226),
one `GetDevice` request supplies both observations. A missing field is `None`. A
queue length of zero means the queue is empty.

```python
snapshot = device.status_snapshot()
print(snapshot.status, snapshot.queue_length)
```

To get counts in program order for a gate circuit or
[a supported QIR program](https://mqt.readthedocs.io/projects/core/latest/mlir/mqt_compiler_collection.html#compile-a-qir-program),
call
[`sample(circuit, target=device, custom_parameters=parameters)`](https://mqt.readthedocs.io/projects/core/latest/mlir/target_compilation.html#python)
from `mqt.core.mlir`. You can also
[reuse `device` and `parameters`](https://mqt.readthedocs.io/projects/core/latest/qdmi/driver.html#reuse-a-device-across-sdks)
with MQT Core's generic Qiskit and PennyLane adapters and the standard CUDA-Q
wheel. For direct submission, pass `custom_parameters=parameters` to
`device.submit_job`. Omit the override to use the standard regional bucket.

### Request timeout

The Amazon Braket adapters accept `request_timeout_ms` directly. When you select
a device by ID in a generic adapter, use
[MQT Core's session settings](https://mqt.readthedocs.io/projects/core/latest/qdmi/driver.html#set-session-parameters).
Use a positive integer up to 2,147,483,647. The timeout applies to Braket, S3,
and STS. Each retry gets its own timeout. The AWS SDK uses a transfer deadline
with curl and socket timeouts with WinHTTP. Omit the setting to use the AWS SDK
defaults. A shorter job wait can still expire while a status request is in
flight. You can wait again without resubmitting the task.

### Native session parameters

For direct MQT Core calls, `amazon.braket.qdmi.constants` exposes enum aliases.
Use `SessionParameter.REGION` and `SessionParameter.RESERVATION_ARN` as
`custom_parameters` keys when opening a session. Use
`JobParameter.OUTPUT_S3_URI` for a job. Query `JobProperty.OUTPUT_S3_URI` for
the resolved destination.

To set the ARN explicitly in a native QDMI session, use the backend parameter.

```cpp
#include <amazon-braket-qdmi-device/constants.hpp>

const char* deviceArn = "arn:aws:braket:eu-north-1::device/qpu/iqm/Garnet";
AMAZON_BRAKET_QDMI_device_session_set_parameter(
    session, QDMI_DEVICE_SESSION_PARAMETER_BACKEND,
    strlen(deviceArn) + 1, deviceArn);
```

| Parameter                                                     | Value                                                                     |
| ------------------------------------------------------------- | ------------------------------------------------------------------------- |
| `QDMI_DEVICE_SESSION_PARAMETER_BACKEND`                       | Device ARN (`char*`) unless the catalogue or environment supplies it      |
| `QDMI_DEVICE_SESSION_PARAMETER_REQUESTTIMEOUT`                | Positive timeout in milliseconds (`uint64_t`)                             |
| `AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_REGION`          | AWS Region override (`char*`)                                             |
| `AMAZON_BRAKET_QDMI_DEVICE_SESSION_PARAMETER_RESERVATION_ARN` | Reservation ARN (`char*`) used for status reporting and inherited by jobs |

## S3 result destination

Amazon Braket requires an S3 destination for every QuantumTask. By default, the
device uses `amazon-braket-<region>-<account-id>` with the prefix `tasks`. It
resolves the account with STS and creates and secures this standard bucket when
needed. This work starts only when the first job is submitted; opening a device
and querying properties do not require STS or S3 permissions.

An explicit destination overrides the automatic one in this order:

1. `AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI` on the job.
2. `AMZN_BRAKET_TASK_RESULTS_S3_URI` in the process environment.

Both forms contain a complete URI such as `s3://my-results/experiments/run-42`.
The bucket must be in the device session's AWS Region; cross-region result
retrieval is not supported. These overrides do not call STS or an S3 bucket
management API.

```cpp
#include <amazon-braket-qdmi-device/constants.hpp>

AMAZON_BRAKET_QDMI_Device_Job job = nullptr;
AMAZON_BRAKET_QDMI_device_session_create_device_job(session, &job);

const char* s3Uri = "s3://my-braket-results/experiments/run-42";
AMAZON_BRAKET_QDMI_device_job_set_parameter(
    job, AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI,
    strlen(s3Uri) + 1, s3Uri);
```

For a restricted HPC role, provision the bucket in advance and set the job URI
or `AMZN_BRAKET_TASK_RESULTS_S3_URI`. This path needs object access but does not
need STS, `CreateBucket`, or `PutPublicAccessBlock`.

## Job parameters

Set the ordered circuit payloads with
`AMAZON_BRAKET_QDMI_device_job_set_programs`. All programs in one job share
these optional parameters.

| Parameter                                             | Value                                                |
| ----------------------------------------------------- | ---------------------------------------------------- |
| `QDMI_DEVICE_JOB_PARAMETER_SHOTSNUM`                  | Shots per program (`size_t`), defaulting to 100      |
| `AMAZON_BRAKET_QDMI_DEVICE_JOB_PARAMETER_OUTPUTS3URI` | Complete S3 URI for QuantumTask results (`char*`)    |
| `QDMI_DEVICE_JOB_PARAMETER_RESERVATIONID`             | Reservation ARN for a reserved time window (`char*`) |

The job reservation ID is an AWS reservation ARN for the device's region. In MQT
Core, pass it as `reservation_id` when submitting the job and read it from
`job.reservation_id`. An explicit job reservation overrides the session default.
Probing support with `NULL` leaves the selected reservation unchanged. The
native `QDMI_DEVICE_JOB_PROPERTY_RESERVATIONID` reports the associated ARN,
including for reopened tasks when AWS supplies the association.
