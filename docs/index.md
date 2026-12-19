# Amazon Braket QDMI Device

The Amazon Braket QDMI Device implements the
[Quantum Device Management Interface (QDMI)](https://github.com/Munich-Quantum-Software-Stack/QDMI)
for gate-model devices available through Amazon Braket. QDMI applications use a
stable C interface to inspect device capabilities, configure OpenQASM programs,
manage their execution, and retrieve results. This device maps those operations
to Amazon Braket QuantumTasks and the corresponding AWS SDK clients.

QDMI and Amazon Braket use related terminology at different abstraction levels:

| QDMI term | Amazon Braket object                   | Role                                                 |
| --------- | -------------------------------------- | ---------------------------------------------------- |
| Device    | Device                                 | Quantum processor or simulator                       |
| Session   | Braket client and device configuration | Connection and capability context                    |
| Job       | QuantumTask                            | Execution of one circuit with a specified shot count |

Amazon Braket Hybrid Jobs, pulse-level programs, and non-gate-model devices are
not exposed by this implementation.

Use [MQSC Orchestrator](https://github.com/munich-quantum-software/orchestrator)
for cluster deployment and Slurm integration.

## Choose your SDK

[Configure AWS credentials and S3 access](configuration.md) before selecting a
device. The [catalogue](device_catalog.md) supplies the device ARN and AWS
Region for each named simulator or QPU.

| SDK                       | What you can do                                                  |
| ------------------------- | ---------------------------------------------------------------- |
| [Qiskit](qiskit.md)       | Compile circuits and submit them as QuantumTasks or ProgramSets. |
| [PennyLane](pennylane.md) | Run finite-shot QNodes on a simulator or QPU.                    |
| [CUDA-Q](cudaq.md)        | Sample a kernel on SV1 or a gate-model QPU.                      |

To try your SDK locally without an account, follow the
[MQT Core 4.3 SDK guides](https://mqt.readthedocs.io/projects/core/latest/qdmi/index.html#sdk-adapters)
and run the Bell circuit on the DDSIM simulator.

## Documentation structure

- {doc}`installation` describes package and source installation, CMake
  integration, and discovery through MQT Core.
- {doc}`dependencies` explains native, Python adapter, and build requirements.
- {doc}`configuration` specifies AWS authentication, device-session parameters,
  and S3 result destinations.
- {doc}`device_catalog` lists the installed device catalogue and explains the
  operation capability model.
- {doc}`slurm` documents Braket credentials and links to MQSC Orchestrator’s
  cluster setup.
- {doc}`usage` describes native job execution and ProgramSets.
- {doc}`api` records the supported QDMI properties, results, and lifecycle
  functions.
- {doc}`development` describes offline and explicitly enabled live tests.

<!-- rumdl-disable MD040 -->

```{toctree}
:maxdepth: 1
:caption: User guide

installation
dependencies
configuration
device_catalog
qiskit
pennylane
cudaq
slurm
usage
api
```

```{toctree}
:maxdepth: 1
:caption: Project information

development
support
CHANGELOG
```

```{toctree}
:maxdepth: 1
:caption: API reference

C/C++ API reference <c-cpp-api>
Python API reference <python-api/amazon/braket/qdmi/index>
```

<!-- rumdl-enable MD040 -->
