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
| Job       | QuantumTask                            | One circuit or a ProgramSet with a shared shot count |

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
and run the Bell circuit on the DDSIM simulator. If you already have an open
Amazon Braket device, you can
[reuse its session](configuration.md#reuse-a-session) when switching SDKs.

## Where to start

| I want to…                                   | Start here                                      |
| -------------------------------------------- | ----------------------------------------------- |
| Install the Python package or native library | [Installation](installation.md)                 |
| Configure AWS access and S3 storage          | [Configuration](configuration.md)               |
| Choose a backend                             | [Device catalogue](device_catalog.md)           |
| Check supported inputs and results           | [Capabilities and limitations](capabilities.md) |
| Locate the installed files                   | [Python package](python_package.md)             |
| Submit a job and retrieve results            | [Native device usage](usage.md)                 |
| Diagnose a failure or recover a job          | [Troubleshooting](troubleshooting.md)           |
| Run a job on a cluster                       | [Slurm integration](slurm.md)                   |
| Build and test the provider                  | [Development and testing](development.md)       |

<!-- rumdl-disable MD040 -->

```{toctree}
:maxdepth: 1
:caption: User Guide

installation
Configuration <configuration>
Device catalogue <device_catalog>
qiskit
pennylane
cudaq
python_package
Native device usage <usage>
capabilities
slurm
troubleshooting
```

```{toctree}
:maxdepth: 1
:caption: Developer Guide

dependencies
Development and testing <development>
```

```{toctree}
:maxdepth: 1
:caption: API reference

api
C/C++ API reference <c-cpp-api>
Python API reference <python-api/amazon/braket/qdmi/index>
```

```{toctree}
:maxdepth: 1
:caption: Project information

CHANGELOG
support
```

<!-- rumdl-enable MD040 -->
