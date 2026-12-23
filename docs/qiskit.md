---
file_format: mystnb
kernelspec:
  name: python3
language_info:
  name: python
---

# Qiskit

Use `AmazonBraketBackend` to compile circuits for a simulator or QPU and submit
them to Amazon Braket.

## Install

```console
uv pip install "amazon-braket-qdmi[qiskit]"
```

[Configure AWS credentials and S3 access](configuration.md) before opening a
device. Submitting a QuantumTask can incur charges, including on SV1.

## Select a backend

Choose an ID from the [device catalogue](device_catalog.md). For example,
`amazon.braket.sv1` selects the SV1 simulator in `us-east-1`.

```{code-cell} ipython3
from amazon.braket.qdmi.qiskit import AmazonBraketBackend
```

```{code-cell} ipython3
:tags: [skip-execution]

backend = AmazonBraketBackend("amazon.braket.sv1")
```

You can also specify the ARN and Region directly. This selects the same
simulator and works with other device ARNs that are missing from the catalogue.

```{code-cell} ipython3
:tags: [skip-execution]

backend = AmazonBraketBackend(
    device_arn="arn:aws:braket:::device/quantum-simulator/amazon/sv1",
    region="us-east-1",
)
```

If you have
[MQT Core session settings](https://mqt.readthedocs.io/projects/core/latest/qdmi/driver.html#set-session-parameters),
use
`AmazonBraketBackend.from_device_id(device_id, session_parameters=settings)`. To
[reuse an open device](configuration.md#reuse-a-session), pass
`AmazonBraketBackend(device=device)` and omit the connection settings.

In both cases, `backend.device_id` identifies the open device. Use
`backend.set_options(output_s3_uri=uri)` to
[choose the S3 destination](#override-the-result-destination) for subsequent
jobs.

## Compile and execute

This example submits one 10-shot QuantumTask to SV1.

```{code-cell} ipython3
from qiskit import QuantumCircuit

circuit = QuantumCircuit(2)
circuit.h(0)
circuit.cx(0, 1)
circuit.measure_all()
```

```{code-cell} ipython3
:tags: [skip-execution]

compiled = backend.compile(circuit)
counts = backend.run(compiled, shots=10).result().get_counts()
print(counts)
```

Expect counts for `00` and `11`. With only ten shots, you may see just one of
the two outcomes.

The device submits flat OpenQASM programs with terminal measurements. A list of
circuits uses a [ProgramSet](usage.md) when supported. Otherwise, the device
submits separate tasks in input order. See [native results](api.md#job-results)
for the data returned by Braket.

## Use Qiskit primitives

Use `backend.sampler()` to collect individual shots and `backend.estimator()` to
estimate observables. Request a Qiskit circuit when compiling for a primitive.
The default `backend.compile` returns a program for `backend.run`.

```{code-cell} ipython3
:tags: [skip-execution]

from mqt.core.mlir import OutputFormat

native = backend.compile(circuit, output=OutputFormat.QISKIT)
result = backend.sampler().run([native], shots=10).result()[0]
print(result.join_data().get_counts())
```

See
[MQT Core's Qiskit guide](https://mqt.readthedocs.io/projects/core/latest/qdmi/qdmi_backend.html#use-qiskit-primitives)
for observable layouts and result handling.

## Override the result destination

Jobs use the standard regional result bucket automatically. Set
`AMZN_BRAKET_TASK_RESULTS_S3_URI` to an existing `s3://bucket/prefix` only when
a pre-provisioned destination is required. Pass `output_s3_uri` to
`AmazonBraketBackend` to set the default for one backend. Use
`backend.set_options(output_s3_uri=uri, reservation_id=arn)` for subsequent jobs
or pass either keyword to `backend.run` for one job. A job reservation overrides
the session reservation.

See
[MQSC Orchestrator](https://github.com/munich-quantum-software/orchestrator)
for cluster setup and job submission.
