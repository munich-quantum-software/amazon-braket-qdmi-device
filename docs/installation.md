# Installation

See {doc}`dependencies` for native runtime, optional Python adapters, and build
requirements.

For cluster setup and job submission, use
[MQSC Orchestrator](https://github.com/munich-quantum-software/orchestrator).

## Python package

Use Python 3.11.5 or later. The Python package contains the native device
library, public headers, CMake configuration, and the installed device
catalogue:

```console
uv pip install amazon-braket-qdmi
```

[Choose your SDK](index.md#choose-your-sdk) for the installation commands for
Qiskit, PennyLane, and CUDA-Q.

For direct access to QDMI from Python, install `amazon-braket-qdmi[mqt-core]`.
Each SDK extra already includes MQT Core.

## Check the installation

Run `amazon-braket-qdmi --catalog_path` to locate the installed manifest. With
MQT Core 4.3 installed in the same environment, you can also list
[configured devices](device_catalog.md) without credentials or network access.

```console
mqt-core compile --qdmi-list-devices
```

Look for `amazon.braket.sv1`. A listed ID tells you that the driver found a
definition. [Configure access](configuration.md) before opening a remote device.
If the ID is missing, see [Troubleshooting](troubleshooting.md).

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

MQT Core implements the QDMI Client Interface and loads this device library
through its builtin driver. The C++ client requires an
[MQT Core source installation](https://mqt.readthedocs.io/projects/core/latest/installation.html#integrating-mqt-core-into-your-project)
with the `Development` component. The installed CMake target identifies its
device manifest through `QDMI_MANIFEST_NAME`. The manifest contains the stable
device IDs, symbol prefix, and relative library paths. An application can copy
the device library and manifest beside its executable with CMake 3.28 or later.
Use MQT Core 4.3.0 or later to read the parameter domains of native gates or
submit jobs with a reservation ID.

```cmake
find_package(mqt-core 4.3.0 CONFIG REQUIRED COMPONENTS Development)
find_package(amazon-braket-qdmi-device CONFIG REQUIRED)

add_executable(my_app main.cpp)
target_link_libraries(my_app PRIVATE MQT::CoreQDMI)
mqt_copy_qdmi_runtime(my_app amazon-braket-qdmi-device)
```

This placement is discovered automatically when the MQT Core Driver is linked
statically into the executable. A dynamically linked Driver searches beside its
own shared library. In that case, place the generated manifest there or register
the definition explicitly.

For Python, see the [package guide](python_package.md) and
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
