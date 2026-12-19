# CUDA-Q

Use `set_target("amazon.braket.sv1")` from MQT Core 4.3 to select the SV1
simulator on Amazon Braket. Then call `cudaq.sample` to run your kernel.

## Install

```console
uv pip install amazon-braket-qdmi "mqt-core[cudaq]>=4.3"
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

For a per-request timeout, use MQT Core's
[session settings](https://mqt.readthedocs.io/projects/core/latest/qdmi/driver.html#set-session-parameters).
See
[CUDA-Q in MQT Core](https://mqt.readthedocs.io/projects/core/latest/qdmi/cudaq.html)
for supported platforms, measurement order, and the native QDMI target.
