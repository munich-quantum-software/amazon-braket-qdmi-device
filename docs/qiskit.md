---
file_format: mystnb
kernelspec:
  name: python3
language_info:
  name: python
---

# Qiskit execution through QDMI

Install the package with the Qiskit adapter:

```console
uv pip install "amazon-braket-qdmi[qiskit]"
```

The adapter exposes the selected Amazon Braket device as a Qiskit `BackendV2`.
Follow MQT Core's
[compile-and-run guide](https://mqt.readthedocs.io/projects/core/latest/qdmi/qdmi_backend.html)
for device-specific compilation and result handling. The device adapts flat
native OpenQASM programs to the selected simulator or QPU's submission
requirements. Readout must be terminal.

A circuit list uses a native ProgramSet when supported, otherwise separate tasks
in input order. [Native results](api.md#job-results) follow the submitted
classical register.

## Select a catalogue device

Concrete IDs use the packaged device ARN and Region. Optional arguments override
those session defaults.

```{code-cell} ipython3
from amazon.braket.qdmi.qiskit import AmazonBraketBackend
```

```{code-cell} ipython3
:tags: [skip-execution]

backend = AmazonBraketBackend("amazon.braket.sv1")
```

Use the generic entry for a device that is not in the catalogue:

```{code-cell} ipython3
:tags: [skip-execution]

backend = AmazonBraketBackend(
    device_arn="arn:aws:braket:::device/quantum-simulator/amazon/sv1",
    region="us-east-1",
)
```

AWS credentials come from the AWS SDK default credential provider chain.

## Run a circuit on SV1

Running the following example submits one 10-shot QuantumTask to SV1. Configure
AWS credentials with Braket and S3 access before running it.

```{code-cell} ipython3
from qiskit import QuantumCircuit

from amazon.braket.qdmi.qiskit import AmazonBraketBackend

circuit = QuantumCircuit(2)
circuit.h(0)
circuit.cx(0, 1)
circuit.measure_all()
```

```{code-cell} ipython3
:tags: [skip-execution]

backend = AmazonBraketBackend("amazon.braket.sv1")
native = backend.compile(circuit)
counts = backend.run(native, shots=10).result().get_counts()
print(counts)
```

The device uses the standard regional result bucket when submitting the task.
See {doc}`configuration` for its name and the required Braket, STS, and S3
permissions.

## Use Qiskit primitives

MQT Core supplies sampler and estimator interfaces for native Qiskit circuits.
Prepare measured native circuits before passing them to `backend.sampler()`;
submission does not perform compilation. See
[MQT Core's Qiskit integration](https://mqt.readthedocs.io/projects/core/latest/qdmi/qdmi_backend.html#qiskit-primitives)
for primitive usage and result handling.

## Override the result destination

Jobs use the standard regional result bucket automatically. Set
`AMZN_BRAKET_TASK_RESULTS_S3_URI` to an existing `s3://bucket/prefix` only when
a pre-provisioned destination is required. Pass `output_s3_uri` to
`AmazonBraketBackend` to set the default for one backend. Use
`backend.set_options(output_s3_uri=uri, reservation_arn=arn)` for subsequent
jobs or pass either keyword to `backend.run` for one job. A job reservation
overrides the session reservation.

## Use an open QDMI device

Open a catalogue ID through the QDMI Client Interface and pass the device to the
Amazon Braket backend:

```{code-cell} ipython3
from amazon.braket.qdmi.qiskit import AmazonBraketBackend
from amazon.braket.qdmi import open_device
```

```{code-cell} ipython3
:tags: [skip-execution]

backend = AmazonBraketBackend(device=open_device("amazon.braket.sv1"))
```

See
[MQSC Orchestrator](https://github.com/munich-quantum-software/orchestrator)
for cluster setup and job submission.
