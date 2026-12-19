# Dependencies

## Runtime dependencies

The native device implements the QDMI C interface using the AWS SDK for C++
clients for Braket, S3, and STS. A QDMI client can load the library without
Python or MQT Core. AWS credentials and connection settings are described in
{doc}`configuration`.

## Optional Python integrations

Install `amazon-braket-qdmi[qiskit]` for [Qiskit](qiskit.md),
`amazon-braket-qdmi[pennylane2]` for [PennyLane 2](pennylane.md), or
`amazon-braket-qdmi[pennylane]` for PennyLane Classic.

Dependency versions are declared in
[`pyproject.toml`](https://github.com/munich-quantum-software/amazon-braket-qdmi-device/blob/main/pyproject.toml).

For [CUDA-Q](cudaq.md), install `mqt-core[cudaq]>=4.3` alongside
`amazon-braket-qdmi`.

## Build dependencies

A source build needs a C++20 compiler and CMake 3.28 or later. CMake fetches the
pinned QDMI source. It uses an installed AWS SDK for C++ when a suitable version
is available and fetches the SDK otherwise. Initial dependency downloads require
network access. The AWS SDK uses platform HTTP and TLS libraries; Linux builds
need libcurl and OpenSSL development packages. Native tests use GoogleTest.

Building the Python package also requires Python 3.11.5 or later and the build
backend declared in `pyproject.toml`. Documentation uses Sphinx and Doxygen. See
{doc}`installation` for build commands and {doc}`development` for tests and
documentation builds.
