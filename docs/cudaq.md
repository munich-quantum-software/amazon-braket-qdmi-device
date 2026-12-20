# CUDA-Q

Use `set_target("amazon.braket.sv1")` from MQT Core 4.3 to select the SV1
simulator on Amazon Braket. Then call `cudaq.sample` to run your kernel.

## Install

Check
[CUDA-Q platform support](https://mqt.readthedocs.io/projects/core/latest/qdmi/cudaq.html#install)
before installing the extra.

```console
uv pip install "amazon-braket-qdmi[cudaq]"
```

[Configure AWS credentials and S3 access](configuration.md) before selecting a
device. The [catalogue](device_catalog.md) supplies the device ARN and AWS
Region for each named simulator or QPU.

## Sample a kernel

This example submits one 100-shot QuantumTask to SV1. AWS charges apply. The
kernel flips one qubit and measures it. On an ideal simulator, all 100 shots
give `1`.

```python
import cudaq
from mqt.core.plugins.cudaq import set_target


@cudaq.kernel
def flip():
    q = cudaq.qubit()
    x(q)
    mz(q)


set_target("amazon.braket.sv1")
counts = cudaq.sample(flip, shots_count=100)
print(dict(counts.items()))
```

## Configure the job

To run on a QPU, replace `amazon.braket.sv1` with its catalogue ID. Check the
device's availability and pricing first.

Braket writes results to the standard regional S3 bucket by default. To use an
existing [result destination](configuration.md#s3-result-destination), pass
`job_custom1="s3://my-bucket/my-prefix"` to `set_target`. The AWS identity that
runs the job needs access to that location.

## Use a reservation

With the standard CUDA-Q wheel, pass your reservation ARN when you select the
reserved QPU. Replace `device_id` with its catalogue ID and `reservation_arn`
with the ARN for that device and Region.

```python
from amazon.braket.qdmi.constants import SessionParameter

set_target(
    device_id,
    session_parameters={
        "custom_parameters": {SessionParameter.RESERVATION_ARN: reservation_arn},
    },
)
```

Jobs submitted through this session inherit the reservation.

## Set a request timeout

With the standard CUDA-Q wheel, you can limit each request to 30 seconds.

```python
set_target("amazon.braket.sv1", session_parameters={"request_timeout_ms": 30_000})
```

With the native QDMI target, set the timeout in the device manifest. See
[CUDA-Q in MQT Core](https://mqt.readthedocs.io/projects/core/latest/qdmi/cudaq.html#set-session-and-job-parameters)
for session and job parameters.
