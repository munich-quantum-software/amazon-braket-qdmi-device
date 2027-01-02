# Copyright (c) 2025 - 2027 Munich Quantum Software Company GmbH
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

"""Tests for the QDMI device command line interface."""

from __future__ import annotations

from importlib.metadata import version
from typing import TYPE_CHECKING

import pytest

from amazon.braket.qdmi import (
    AMAZON_BRAKET_QDMI_CATALOG_PATH,
    AMAZON_BRAKET_QDMI_CMAKE_DIR,
    AMAZON_BRAKET_QDMI_INCLUDE_DIR,
    AMAZON_BRAKET_QDMI_LIBRARY_PATH,
)

if TYPE_CHECKING:
    from pathlib import Path

    from pytest_console_scripts import ScriptRunner


def test_cli_help(script_runner: ScriptRunner) -> None:
    """Show the same help with no arguments and with --help."""
    result = script_runner.run(["amazon-braket-qdmi", "--help"])
    assert result.success
    assert "Command line interface" in result.stdout
    assert "--include_dir" in result.stdout
    assert "--catalog_path" in result.stdout
    default = script_runner.run(["amazon-braket-qdmi"])
    assert default.success
    assert default.stdout == result.stdout


def test_cli_exclusive_paths(script_runner: ScriptRunner) -> None:
    """Reject requests for more than one path."""
    result = script_runner.run(["amazon-braket-qdmi", "--include_dir", "--lib_path"])
    assert result.returncode == 2


def test_cli_version(script_runner: ScriptRunner) -> None:
    """Test CLI with --version."""
    result = script_runner.run(["amazon-braket-qdmi", "--version"])
    assert result.success
    assert result.stdout.strip() == version("amazon-braket-qdmi")


@pytest.mark.parametrize(
    ("option", "expected"),
    [
        ("--include_dir", AMAZON_BRAKET_QDMI_INCLUDE_DIR),
        ("--cmake_dir", AMAZON_BRAKET_QDMI_CMAKE_DIR),
        ("--lib_path", AMAZON_BRAKET_QDMI_LIBRARY_PATH),
        ("--catalog_path", AMAZON_BRAKET_QDMI_CATALOG_PATH),
    ],
)
def test_cli_path(script_runner: ScriptRunner, option: str, expected: Path) -> None:
    """Print only the requested path."""
    result = script_runner.run(["amazon-braket-qdmi", option])
    assert result.success
    assert result.stdout.strip() == str(expected)
