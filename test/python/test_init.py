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

"""Tests for the Python distribution of the Amazon Braket QDMI device library."""

from __future__ import annotations

import ctypes
import json
import subprocess
import sys
from pathlib import Path

from amazon.braket.qdmi import (
    AMAZON_BRAKET_QDMI_CATALOG_PATH,
    AMAZON_BRAKET_QDMI_CMAKE_DIR,
    AMAZON_BRAKET_QDMI_DEVICE_ID,
    AMAZON_BRAKET_QDMI_INCLUDE_DIR,
    AMAZON_BRAKET_QDMI_LIBRARY_PATH,
    AMAZON_BRAKET_QDMI_PREFIX,
)


def test_base_package_without_optional_dependencies() -> None:
    """Expose the provider helpers without loading MQT Core or an SDK."""
    script = """
import sys
for name in ("mqt", "cudaq", "qiskit", "pennylane", "pennylane2"):
    sys.modules[name] = None
from amazon.braket.qdmi import job_parameters, open_device
assert callable(open_device)
assert job_parameters() == {}
"""
    subprocess.run([sys.executable, "-I", "-c", script], check=True)  # ruff: ignore[subprocess-without-shell-equals-true] - fixed interpreter and source


def test_qdmi_device_metadata() -> None:
    """Test that the stable device metadata matches the native library."""
    assert AMAZON_BRAKET_QDMI_DEVICE_ID == "amazon.braket.default"
    assert AMAZON_BRAKET_QDMI_PREFIX == "AMAZON_BRAKET"


def test_installed_catalogue() -> None:
    """Test the generic entry and concrete device definitions."""
    catalogue = json.loads(AMAZON_BRAKET_QDMI_CATALOG_PATH.read_text(encoding="utf-8"))
    devices = {device["id"]: device for device in catalogue["qdmi"]["devices"]}
    assert set(devices) == {
        "amazon.braket.default",
        "amazon.braket.aqt.ibex-q1",
        "amazon.braket.ionq.forte-1",
        "amazon.braket.ionq.forte-enterprise-1",
        "amazon.braket.iqm.garnet",
        "amazon.braket.iqm.emerald",
        "amazon.braket.rigetti.ankaa-3",
        "amazon.braket.rigetti.cepheus-1-108q",
        "amazon.braket.sv1",
        "amazon.braket.dm1",
    }
    assert "session" not in devices[AMAZON_BRAKET_QDMI_DEVICE_ID]
    for device_id, device in devices.items():
        assert device["prefix"] == AMAZON_BRAKET_QDMI_PREFIX
        if device_id != AMAZON_BRAKET_QDMI_DEVICE_ID:
            assert device["session"]["backend"].startswith("arn:aws:braket:")


def test_installed_headers_and_cmake() -> None:
    """Check the files used by C and CMake consumers."""
    assert AMAZON_BRAKET_QDMI_INCLUDE_DIR.name == "include"
    assert (AMAZON_BRAKET_QDMI_INCLUDE_DIR / "amazon_braket_qdmi" / "device.h").is_file()
    assert AMAZON_BRAKET_QDMI_CMAKE_DIR.name == "cmake"
    package = AMAZON_BRAKET_QDMI_CMAKE_DIR / "amazon-braket-qdmi-device"
    assert (package / "amazon-braket-qdmi-device-config.cmake").is_file()


def test_installed_library_loads() -> None:
    """Load the exported library and resolve the device entry point."""
    assert AMAZON_BRAKET_QDMI_LIBRARY_PATH.is_file()
    assert "amazon-braket-qdmi-device" in AMAZON_BRAKET_QDMI_LIBRARY_PATH.name
    library = ctypes.CDLL(str(AMAZON_BRAKET_QDMI_LIBRARY_PATH))
    assert callable(library.AMAZON_BRAKET_QDMI_device_initialize)


def test_paths_are_pathlib_objects() -> None:
    """Test that all path variables are pathlib.Path objects."""
    assert isinstance(AMAZON_BRAKET_QDMI_INCLUDE_DIR, Path)
    assert isinstance(AMAZON_BRAKET_QDMI_CMAKE_DIR, Path)
    assert isinstance(AMAZON_BRAKET_QDMI_LIBRARY_PATH, Path)
    assert isinstance(AMAZON_BRAKET_QDMI_CATALOG_PATH, Path)


def test_paths_are_absolute() -> None:
    """Test that all paths are absolute."""
    assert AMAZON_BRAKET_QDMI_INCLUDE_DIR.is_absolute()
    assert AMAZON_BRAKET_QDMI_CMAKE_DIR.is_absolute()
    assert AMAZON_BRAKET_QDMI_LIBRARY_PATH.is_absolute()
    assert AMAZON_BRAKET_QDMI_CATALOG_PATH.is_absolute()
