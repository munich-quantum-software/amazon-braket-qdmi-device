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
existing [result destination](configuration.md#s3-result-destination), pass its
URI as a job parameter. Your AWS identity needs access to that location.

```python
from amazon.braket.qdmi import job_parameters

parameters = job_parameters(output_s3_uri="s3://my-bucket/my-prefix")
set_target("amazon.braket.sv1", job_parameters=parameters)
```

## Use a reservation

With the standard wheel, [open a session](configuration.md#reuse-a-session) for
the reserved QPU. Use its catalogue ID and the reservation ARN for that device
and Region.

```python
from amazon.braket.qdmi import open_device

device = open_device(device_id, reservation_arn=reservation_arn)
set_target(device)
```

Jobs submitted through this session inherit the reservation. To also override
the S3 destination, use `set_target(device, job_parameters=parameters)`.

## Set a request timeout

With the standard wheel, set `request_timeout_ms` when you
[open the device](configuration.md#reuse-a-session) or pass it in
[`session_parameters`](https://mqt.readthedocs.io/projects/core/latest/qdmi/cudaq.html#set-session-and-job-parameters)
when selecting a device by ID. The native target reads the timeout from the
device manifest.
