# Python package

[Install `amazon-braket-qdmi`](installation.md) in the environment where you run
your application. To inspect the installation without opening a session, use
`amazon-braket-qdmi` or `python -m amazon.braket.qdmi` with one of these
options.

| Option           | Python constant in `amazon.braket.qdmi` | What you get            |
| ---------------- | --------------------------------------- | ----------------------- |
| `--catalog_path` | `AMAZON_BRAKET_QDMI_CATALOG_PATH`       | Device manifest         |
| `--lib_path`     | `AMAZON_BRAKET_QDMI_LIBRARY_PATH`       | Native library          |
| `--include_dir`  | `AMAZON_BRAKET_QDMI_INCLUDE_DIR`        | C and C++ headers       |
| `--cmake_dir`    | `AMAZON_BRAKET_QDMI_CMAKE_DIR`          | CMake package directory |

Use `amazon-braket-qdmi --version` to check the installed version.

## Open a device

[Configure AWS access](configuration.md#authentication), then pass a
[catalogue ID](device_catalog.md) or an explicit device ARN to
`amazon.braket.qdmi.open_device`. See
[device sessions](configuration.md#device-session) for an example and
[native job execution](usage.md) for submission and results.

## Framework integrations

[Choose your SDK](index.md#choose-your-sdk) to run a Qiskit circuit, execute a
PennyLane QNode, or sample a CUDA-Q kernel. All three use the same catalogue IDs
and [AWS credentials](configuration.md#authentication).
