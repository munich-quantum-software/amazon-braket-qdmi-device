# Installation

## Python package

The base package requires Python 3.11.5 or later. Choose
[Qiskit](qiskit.md#install), [PennyLane](pennylane.md#install), or
[CUDA-Q](cudaq.md#install) to check platform support and install your SDK, the
provider, and MQT Core 4.3 in one command.

For direct access to QDMI from Python, install the `mqt-core` extra.

```console
uv pip install "amazon-braket-qdmi[mqt-core]"
```

If you only need the native library, headers, CMake files, and device catalogue,
install `amazon-braket-qdmi` without extras.

See [Dependencies](dependencies.md) for native libraries and build requirements.
For cluster setup, see
[MQSC Orchestrator](https://github.com/munich-quantum-software/orchestrator).

## Check the installation

Run `amazon-braket-qdmi --catalog_path` to locate the installed
[device catalogue](device_catalog.md). This works with the base package.

With MQT Core 4.3 in the same environment, you can also list device IDs without
credentials or network access.

```console
mqt-core compile --qdmi-list-devices
```

If you see `amazon.braket.sv1`, the driver found the device definition.
[Configure access](configuration.md) before opening a remote session. If the ID
is missing, see [Troubleshooting](troubleshooting.md).

## Prebuilt C++ device

Download the archive for your operating system and CPU from the [Releases page]
and extract `amazon-braket-qdmi-device_*.tar.gz`. To configure your project, set
`CMAKE_PREFIX_PATH` to the extracted `amazon-braket-qdmi-device/` directory.

```cmake
find_package(amazon-braket-qdmi-device CONFIG REQUIRED)
target_link_libraries(my-application PRIVATE amazon-braket-qdmi-device)
```

On Windows, add the archive's `bin/` directory to `PATH` before running your
application. Linux archives require glibc 2.28 or newer, and macOS archives
require macOS 13.3 or newer.

## Source build

Clone, configure, and build the library with:

```console
git clone https://github.com/munich-quantum-software/amazon-braket-qdmi-device.git
cd amazon-braket-qdmi-device
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

Install the resulting library, headers, device catalogue, and package
configuration into a selected prefix:

```console
cmake --install build --prefix /path/to/install
```

The full installation contains runtime and development files. Component-based
installations split them as follows:

| Component                                      | Contents                                      |
| ---------------------------------------------- | --------------------------------------------- |
| `amazon-braket-qdmi-device_Runtime`            | Shared library and QDMI device catalogue      |
| `amazon-braket-qdmi-device_Development`        | Headers, library link, and CMake package files|

A node that uses the centrally installed provider needs the Runtime component.
Python wheel-only deployments do not. Install the Development component only
when other software must compile against the provider. In particular,
`amazon-braket-qdmi-device-config.cmake` belongs to the Development component;
its absence after a Runtime-only installation is expected.

A consuming CMake project can import the installed target:

```cmake
cmake_minimum_required(VERSION 3.24)
project(MyQuantumApp)

find_package(amazon-braket-qdmi-device REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE amazon-braket-qdmi-device)
```

Configure the consuming project with the installation prefix:

```console
cmake -S . -B build -DCMAKE_PREFIX_PATH=/path/to/install
cmake --build build
```

## MQT Core integration

To use MQT Core's C++ wrapper,
[build MQT Core from source](https://mqt.readthedocs.io/projects/core/latest/installation.html#integrating-mqt-core-into-your-project)
and install the `Development` component. For an existing executable target
`my_app`, copy the driver, device library, and manifest together.

```cmake
find_package(mqt-core 4.3 CONFIG REQUIRED COMPONENTS Development)
find_package(amazon-braket-qdmi-device CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE MQT::CoreQDMI)
mqt_copy_qdmi_runtime(my_app amazon-braket-qdmi-device)
```

The provider target identifies the manifest through `QDMI_MANIFEST_NAME`. Keep
the manifest beside the library when you move it. See
[native applications](https://mqt.readthedocs.io/projects/core/latest/qdmi/configuration.html#native-applications)
for driver discovery and runtime files.

MQT Core 4.3 supports native gate parameter domains and reservation IDs. For
Python, see the [package guide](python_package.md) and
[device catalogue](device_catalog.md). Each named entry supplies the device ARN
and AWS Region.

For a native installation outside the driver's search paths, set
`MQT_CORE_QDMI_CONFIG_FILE` to its catalogue before opening a device. Relative
library paths are resolved from the catalogue directory. Site configuration
augments the installed definitions and overrides entries with the same ID.

See {doc}`configuration` for AWS authentication. On a cluster, make the package
and credential source available on every quantum access node. Register the
selected catalogue ID as a Slurm license in the shared MQSC Orchestrator setup;
Slurm license counts are independent of AWS quotas and authorization.

## CMake options

| Option                                    | Default | Description                                                   |
| ----------------------------------------- | ------- | ------------------------------------------------------------- |
| `BUILD_AMAZON_BRAKET_TESTS`               | `ON`    | Build and register the offline test suite                     |
| `BUILD_AMAZON_BRAKET_LIVE_TESTS`          | `OFF`   | Register tests that access AWS and may submit paid tasks      |
| `USE_INSTALLED_AMAZON_BRAKET_QDMI_DEVICE` | `OFF`   | Use an installed device library when building tests           |
| `CMAKE_PREFIX_PATH`                       | --      | Search prefix for installed dependencies                      |

[Releases page]: https://github.com/munich-quantum-software/amazon-braket-qdmi-device/releases
