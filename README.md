[![PyPI](https://img.shields.io/pypi/v/amazon-braket-qdmi?logo=pypi&style=flat-square)](https://pypi.org/project/amazon-braket-qdmi/)
![OS](https://img.shields.io/badge/os-linux%20%7C%20macos%20%7C%20windows-blue?style=flat-square)
[![License](https://img.shields.io/badge/license-Apache--2.0%20WITH%20LLVM--exception-blue.svg?style=flat-square)](LICENSE)
[![CI](https://img.shields.io/github/actions/workflow/status/munich-quantum-software/amazon-braket-qdmi-device/ci.yml?branch=main&style=flat-square&logo=github&label=ci)](https://github.com/munich-quantum-software/amazon-braket-qdmi-device/actions/workflows/ci.yml)
[![Documentation](https://img.shields.io/readthedocs/amazon-braket-qdmi-device?logo=readthedocs&style=flat-square)](https://amazon-braket-qdmi-device.readthedocs.io/stable/)
[![codecov](https://img.shields.io/codecov/c/github/munich-quantum-software/amazon-braket-qdmi-device?style=flat-square&logo=codecov)](https://codecov.io/gh/munich-quantum-software/amazon-braket-qdmi-device)

# Amazon Braket QDMI Device

An implementation of the
[Quantum Device Management Interface (QDMI)](https://github.com/Munich-Quantum-Software-Stack/QDMI)
for Amazon Braket gate-model quantum processors and simulators.

The library exposes Amazon Braket devices through the vendor-neutral QDMI C
interface. It maps QDMI sessions and jobs to AWS SDK clients and QuantumTasks,
derives capabilities from the Amazon Braket device schema, and retrieves results
from S3.

<!-- rumdl-disable MD033 -->
<p align="center">
  <a href="https://amazon-braket-qdmi-device.readthedocs.io/stable/">
  <img width="30%" src="https://img.shields.io/badge/documentation-blue?style=for-the-badge&logo=read%20the%20docs" alt="Documentation" />
  </a>
</p>
<!-- rumdl-enable MD033 -->

## Key Features

- A stable generic device, `amazon.braket.default`, for runtime configuration.
- An installed catalogue of stable IDs for supported Amazon Braket devices.
- Native gate sets, connectivity, calibration data, queue information, and job
  results through QDMI.
- AWS SDK credential-provider support, automatic S3 result buckets with optional
  overrides, and optional Slurm integration.
- Qiskit, PennyLane, and CUDA-Q support through
  [MQT Core](https://mqt.readthedocs.io/projects/core/latest/qdmi/index.html).
- Concurrent QuantumTask submission and result prefetch through bounded AWS
  request pools.

## Getting Started

Install the Python package and packaged native library from PyPI:

```console
uv pip install amazon-braket-qdmi
```

Building from source requires a C++20 compiler and CMake 3.28 or newer:

```console
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
cmake --install build --prefix /path/to/install
```

The
[SDK guides](https://amazon-braket-qdmi-device.readthedocs.io/stable/index.html#choose-your-sdk)
show how to install the dependencies for your SDK and select a device with
[MQT Core 4.3](https://mqt.readthedocs.io/projects/core/latest/qdmi/index.html).

## Where to start

| I want to…                                   | Start here                                                                                                |
| -------------------------------------------- | --------------------------------------------------------------------------------------------------------- |
| Install the Python package or native library | [Installation](https://amazon-braket-qdmi-device.readthedocs.io/stable/installation.html)                 |
| Configure AWS access and S3 storage          | [Configuration](https://amazon-braket-qdmi-device.readthedocs.io/stable/configuration.html)               |
| Choose a backend                             | [Device catalogue](https://amazon-braket-qdmi-device.readthedocs.io/stable/device_catalog.html)           |
| Run a circuit                                | [Qiskit](https://amazon-braket-qdmi-device.readthedocs.io/stable/qiskit.html)                             |
| Run a QNode                                  | [PennyLane](https://amazon-braket-qdmi-device.readthedocs.io/stable/pennylane.html)                       |
| Sample a kernel                              | [CUDA-Q](https://amazon-braket-qdmi-device.readthedocs.io/stable/cudaq.html)                              |
| Check supported inputs and results           | [Capabilities and limitations](https://amazon-braket-qdmi-device.readthedocs.io/stable/capabilities.html) |
| Locate the installed files                   | [Python package](https://amazon-braket-qdmi-device.readthedocs.io/stable/python_package.html)             |
| Submit a job and retrieve results            | [Native device usage](https://amazon-braket-qdmi-device.readthedocs.io/stable/usage.html)                 |
| Diagnose a failure or recover a job          | [Troubleshooting](https://amazon-braket-qdmi-device.readthedocs.io/stable/troubleshooting.html)           |
| Run a job on a cluster                       | [Slurm integration](https://amazon-braket-qdmi-device.readthedocs.io/stable/slurm.html)                   |
| Build and test the provider                  | [Development and testing](https://amazon-braket-qdmi-device.readthedocs.io/stable/development.html)       |

## Contributors and Support

The Amazon Braket QDMI Device is developed by [MQSC](https://mq.sc).

Please use
[GitHub Issues](https://github.com/munich-quantum-software/amazon-braket-qdmi-device/issues)
for bug reports and feature requests. See the
[support guide](https://amazon-braket-qdmi-device.readthedocs.io/stable/support.html)
for security and support contacts.

## License

The project is licensed under the Apache License 2.0 with LLVM exceptions; see
[LICENSE](LICENSE).
