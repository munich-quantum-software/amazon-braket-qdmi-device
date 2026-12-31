# Copyright (c) 2025 - 2026 Munich Quantum Software Company GmbH
# All rights reserved.
#
# Licensed under the Apache License v2.0 with LLVM Exceptions (the "License");
# you may not use this file except in compliance with the License.
# You may obtain a copy of the License at
#
# https://llvm.org/LICENSE.txt
#
# Unless required by applicable law or agreed to in writing, software
# distributed under the License is distributed on an "AS IS" BASIS, WITHOUT
# WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied. See the
# License for the specific language governing permissions and limitations under
# the License.
#
# SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception

"""Python wrapper for exposing the Amazon Braket QDMI device library."""

# ruff: file-ignore[non-empty-init-module]

import sys
from importlib.metadata import distribution
from pathlib import Path

from ._session import AMAZON_BRAKET_QDMI_DEVICE_ID, SessionOptions, job_parameters, open_device

__all__ = [
    "AMAZON_BRAKET_QDMI_CATALOG_PATH",
    "AMAZON_BRAKET_QDMI_CMAKE_DIR",
    "AMAZON_BRAKET_QDMI_DEVICE_ID",
    "AMAZON_BRAKET_QDMI_INCLUDE_DIR",
    "AMAZON_BRAKET_QDMI_LIBRARY_PATH",
    "AMAZON_BRAKET_QDMI_PREFIX",
    "SessionOptions",
    "job_parameters",
    "open_device",
]

AMAZON_BRAKET_QDMI_PREFIX = "AMAZON_BRAKET"


def __dir__() -> list[str]:
    return __all__


_headers = distribution("amazon-braket-qdmi").locate_file("amazon/braket/qdmi/data/include/amazon_braket_qdmi")
AMAZON_BRAKET_QDMI_INCLUDE_DIR = Path(str(_headers)).resolve(strict=True).parent
_DATA = AMAZON_BRAKET_QDMI_INCLUDE_DIR.parent
_TARGET = "amazon-braket-qdmi-device"

if sys.platform == "win32":
    _lib_dir = _DATA / "bin"
    _pattern = f"*{_TARGET}.dll"
else:
    _lib_dir = _DATA / "lib"
    if not _lib_dir.exists():
        _lib_dir = _DATA / "lib64"
    _pattern = f"lib{_TARGET}*.dylib" if sys.platform == "darwin" else f"lib{_TARGET}.so*"

AMAZON_BRAKET_QDMI_CATALOG_PATH = (_lib_dir / f"{_TARGET}.qdmi.json").resolve(strict=True)

# Prefer the unversioned library when CMake also installs versioned aliases.
_libraries = (path for path in _lib_dir.glob(_pattern) if path.is_file())
_library = min(_libraries, key=lambda path: len(path.name), default=None)
if _library is None:
    msg = f"No QDMI library found in {_lib_dir}"
    raise FileNotFoundError(msg)
AMAZON_BRAKET_QDMI_LIBRARY_PATH = _library
AMAZON_BRAKET_QDMI_CMAKE_DIR = (_DATA / "share" / "cmake").resolve(strict=True)
