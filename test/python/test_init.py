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
import sys
from importlib import import_module
from importlib.metadata import distribution, entry_points
from pathlib import Path

from amazon.braket.qdmi import (
    AMAZON_BRAKET_QDMI_CATALOG_PATH,
    AMAZON_BRAKET_QDMI_CMAKE_DIR,
    AMAZON_BRAKET_QDMI_DEVICE_ID,
    AMAZON_BRAKET_QDMI_INCLUDE_DIR,
    AMAZON_BRAKET_QDMI_LIBRARY_PATH,
    AMAZON_BRAKET_QDMI_PREFIX,
    __version__,
)


def test_version_exists() -> None:
    """Test that __version__ is defined and non-empty."""
    assert __version__
    assert isinstance(__version__, str)
    assert len(__version__) > 0


def test_distribution_carries_native_notices() -> None:
    """Keep the bundled dependency notices in the installed distribution."""
    files = distribution("amazon-braket-qdmi").files
    assert files is not None
    notices = [path for path in files if ".dist-info/licenses/" in path.as_posix()]
    assert any(path.as_posix().endswith("/qdmi/LICENSE") for path in notices)
    assert any("/aws-sdk-cpp/" in path.as_posix() for path in notices)
    repaired = [path for path in files if any(part.endswith((".libs", ".dylibs")) for part in path.parts)]
    if repaired:
        assert sys.platform.startswith("linux"), f"Check the notices for repaired libraries: {repaired}"
        assert any("/licenses/rpm/" in path.as_posix() for path in notices)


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
            assert device["session"]["base-url"].startswith("arn:aws:braket:")


def test_include_dir_exists() -> None:
    """Test that AMAZON_BRAKET_QDMI_INCLUDE_DIR exists and is a directory."""
    assert AMAZON_BRAKET_QDMI_INCLUDE_DIR.exists()
    assert AMAZON_BRAKET_QDMI_INCLUDE_DIR.is_dir()
    assert "include" in str(AMAZON_BRAKET_QDMI_INCLUDE_DIR)


def test_include_dir_has_amazon_braket_qdmi_headers() -> None:
    """Test that the include directory contains Amazon Braket QDMI headers."""
    amazon_braket_qdmi_include = AMAZON_BRAKET_QDMI_INCLUDE_DIR / "amazon_braket_qdmi"
    assert amazon_braket_qdmi_include.exists()
    assert amazon_braket_qdmi_include.is_dir()


def test_cmake_dir_exists() -> None:
    """Test that AMAZON_BRAKET_QDMI_CMAKE_DIR exists and is a directory."""
    assert AMAZON_BRAKET_QDMI_CMAKE_DIR.exists()
    assert AMAZON_BRAKET_QDMI_CMAKE_DIR.is_dir()
    assert "cmake" in str(AMAZON_BRAKET_QDMI_CMAKE_DIR)


def test_installed_library_loads() -> None:
    """Load the packaged native library and resolve its QDMI entry point."""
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


def test_pennylane_entry_point_is_lazy_on_the_base_install() -> None:
    """Expose the complete catalogue without importing optional dependencies."""
    catalogue = json.loads(AMAZON_BRAKET_QDMI_CATALOG_PATH.read_text(encoding="utf-8"))
    catalogue_ids = {device["id"] for device in catalogue["qdmi"]["devices"]}
    amazon_entry_points = {
        entry_point.name: entry_point
        for entry_point in entry_points(group="pennylane.plugins")
        if entry_point.name.startswith("amazon.braket.")
    }
    assert set(amazon_entry_points) == catalogue_ids
    assert all(
        entry_point.value.startswith("amazon.braket.qdmi._pennylane_entrypoint:AmazonBraket")
        for entry_point in amazon_entry_points.values()
    )

    shim = import_module("amazon.braket.qdmi._pennylane_entrypoint")
    assert "pennylane" not in shim.__dict__
