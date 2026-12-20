---
file_format: mystnb
kernelspec:
  name: python3
language_info:
  name: python
---

# PennyLane

Use the [catalogue ID](device_catalog.md) as the PennyLane device name. The
Amazon Braket plugin supplies the device ARN and AWS Region.

## Install

For PennyLane 2, use CPython 3.12–3.14 without free threading. Check
[platform support](https://mqt.readthedocs.io/projects/core/latest/qdmi/pennylane_device.html#supported-platforms-and-pennylane-classic)
before installing the extra.

```console
uv pip install "amazon-braket-qdmi[pennylane2]"
```

For PennyLane Classic, install `amazon-braket-qdmi[pennylane]` and use
`import pennylane as qp`. Both versions use the same device names.

## Configure a device

[Configure AWS credentials and S3 access](configuration.md) before opening SV1.

```{code-cell} ipython3
import pennylane2 as qp
```

```{code-cell} ipython3
:tags: [skip-execution]

device = qp.device("amazon.braket.sv1", wires=2)
```

You can also select SV1 by its ARN. Use the same approach for a device that is
missing from the catalogue.

```{code-cell} ipython3
:tags: [skip-execution]

device = qp.device(
    "amazon.braket.default",
    device_arn="arn:aws:braket:::device/quantum-simulator/amazon/sv1",
    region="us-east-1",
    wires=2,
)
```

Both forms accept `device_arn`, `region`, and `reservation_arn`. To use an
existing [S3 destination](configuration.md#s3-result-destination), pass
`s3_destination_folder=("bucket", "prefix")`.

To [reuse an open device](configuration.md#reuse-a-session), pass it to
`qp.device("amazon.braket.default", device=opened_device, wires=2)`. Omit the
connection settings. To share the same job parameters across SDKs, use
[MQT Core's generic `QDMIDevice`](https://mqt.readthedocs.io/projects/core/latest/qdmi/driver.html#reuse-a-device-across-sdks).

## Run a QNode

This QNode submits one 1,000-shot SV1 task. AWS charges apply.

```{code-cell} ipython3
:tags: [skip-execution]

@qp.qnode(device, shots=1000)
def circuit():
    qp.X(0)
    return qp.counts(wires=[1, 0])


print(circuit())
```

SV1 returns `{"01": 1000}`. The circuit flips wire 0, which appears second
because the QNode requests counts in the order `[1, 0]`.

## Execution options

The integration supports gate-model devices with a compiler-supported native
basis and terminal readout. Analytic execution, pulse programs, and adaptive
mid-circuit measurement are unsupported.

See
[MQT Core's PennyLane guide](https://mqt.readthedocs.io/projects/core/latest/qdmi/pennylane_device.html)
for supported measurements, gradients, and batching. Shared cluster setup and
job submission live in
[MQSC Orchestrator](https://github.com/munich-quantum-software/orchestrator).
