# Python package

[Install `amazon-braket-qdmi`](installation.md) in the environment where you run
your application.

## Command-line interface

The base package includes `amazon-braket-qdmi`. You can check the installation
without an SDK, credentials or a device session.

```console
amazon-braket-qdmi --version
amazon-braket-qdmi --catalog_path
```

## Installed paths

Use `amazon-braket-qdmi` or `python -m amazon.braket.qdmi` with one of these
options.

| Option           | Python constant in `amazon.braket.qdmi` | What you get            |
| ---------------- | --------------------------------------- | ----------------------- |
| `--catalog_path` | `AMAZON_BRAKET_QDMI_CATALOG_PATH`       | Device manifest         |
| `--lib_path`     | `AMAZON_BRAKET_QDMI_LIBRARY_PATH`       | Native library          |
| `--include_dir`  | `AMAZON_BRAKET_QDMI_INCLUDE_DIR`        | C and C++ headers       |
| `--cmake_dir`    | `AMAZON_BRAKET_QDMI_CMAKE_DIR`          | CMake package directory |

## Open a device

[Configure AWS access](configuration.md#authentication), then
[select a device](configuration.md#device-session) by catalogue ID or ARN with
`amazon.braket.qdmi.open_device`. See [native job execution](usage.md) for
submission and results.

## Framework integrations

[Choose your SDK](index.md#choose-your-sdk) to run a Qiskit circuit, execute a
PennyLane QNode, or sample a CUDA-Q kernel. All three use the same catalogue IDs
and [AWS credentials](configuration.md#authentication).
