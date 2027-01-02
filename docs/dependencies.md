# Dependencies

## Runtime dependencies

The native device implements the QDMI C interface. It uses the Braket, S3, and
STS clients from the AWS SDK for C++. A QDMI client can load the library without
Python or [MQT Core]. AWS credentials and connection settings are described in
{doc}`configuration`.

## Optional Python integrations

The base package requires Python 3.11.5 or later and has no Python runtime
dependencies. [Choose your SDK](index.md#choose-your-sdk) for installation
instructions and examples.

| Extra        | Dependencies                      | Purpose                                    |
| ------------ | --------------------------------- | ------------------------------------------ |
| `mqt-core`   | [MQT Core] 4.3                    | Open devices and submit QDMI jobs directly |
| `qiskit`     | [MQT Core] with Qiskit            | Run circuits and use Qiskit primitives     |
| `pennylane2` | [MQT Core] with PennyLane 2       | Run finite-shot QNodes                     |
| `pennylane`  | [MQT Core] with PennyLane Classic | Run finite-shot QNodes                     |
| `cudaq`      | [MQT Core] with CUDA-Q            | Sample kernels                             |

Dependency versions are declared in
[`pyproject.toml`](https://github.com/munich-quantum-software/amazon-braket-qdmi-device/blob/main/pyproject.toml).

## Build dependencies

A source build needs a C++20 compiler and CMake 3.28 or later. CMake fetches the
[QDMI revision with device status snapshots](https://github.com/Munich-Quantum-Software-Stack/QDMI/pull/644).
It uses an installed AWS SDK for C++ when a suitable version is available and
fetches the SDK otherwise. Initial dependency downloads require network access.
The AWS SDK uses platform HTTP and TLS libraries; Linux builds need libcurl and
OpenSSL development packages. Native tests use GoogleTest.

Building the Python package also requires Python 3.11.5 or later and the build
backend declared in `pyproject.toml`. Documentation uses Sphinx and Doxygen. See
{doc}`installation` for build commands and {doc}`development` for tests and
documentation builds.

[MQT Core]: https://mqt.readthedocs.io/projects/core/latest/qdmi/index.html
