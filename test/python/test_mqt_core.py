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

"""Hermetic integration tests for MQT Core's stable QDMI device registry."""

from __future__ import annotations

import json
import socket
import sys
import time
from importlib.metadata import distribution

import pytest

from amazon.braket.qdmi import AMAZON_BRAKET_QDMI_CATALOG_PATH, open_device


def test_installed_manifest_discovery() -> None:
    """Advertise installed metadata without opening a device or contacting AWS."""
    dist = distribution("amazon-braket-qdmi")
    entries = [entry for entry in dist.entry_points if entry.group == "mqt.core.qdmi.manifests"]
    assert [(entry.name, entry.value) for entry in entries] == [("braket", "amazon.braket.qdmi")]
    devices = json.loads(AMAZON_BRAKET_QDMI_CATALOG_PATH.read_text())["qdmi"]["devices"]
    assert len({device["id"] for device in devices}) == len(devices)
    sv1 = next(device for device in devices if device["id"] == "amazon.braket.sv1")
    assert sv1["session"] == {
        "backend": "arn:aws:braket:::device/quantum-simulator/amazon/sv1",
        "custom2": "us-east-1",
    }


def test_request_timeout(monkeypatch: pytest.MonkeyPatch) -> None:
    """Let the AWS SDK connect locally but withhold the response."""
    monkeypatch.setenv("AWS_ACCESS_KEY_ID", "test")
    monkeypatch.setenv("AWS_SECRET_ACCESS_KEY", "test")
    monkeypatch.setenv("AWS_MAX_ATTEMPTS", "1")
    monkeypatch.setenv("AWS_IGNORE_CONFIGURED_ENDPOINT_URLS", "false")
    monkeypatch.setenv("NO_PROXY", "127.0.0.1")
    with socket.create_server(("127.0.0.1", 0)) as server:
        monkeypatch.setenv("AWS_ENDPOINT_URL_BRAKET", f"http://127.0.0.1:{server.getsockname()[1]}")
        monkeypatch.setenv("AMAZON_BRAKET_DEVICE_ARN", "arn:aws:braket:::device/quantum-simulator/amazon/sv1")
        # WinHTTP can round both 200 ms and the SDK default to four seconds.
        windows = sys.platform == "win32"
        device = open_device(request_timeout_ms=200 if not windows else 5_500)
        start = time.monotonic()
        with pytest.raises(RuntimeError) as error:
            device.retrieve_job_by_id("test")
        elapsed = time.monotonic() - start
        if not windows:
            assert 0.15 <= elapsed < 2
            assert "Timeout" in str(error.value)
        else:
            # WinHTTP can report a generic network error.
            assert 5 <= elapsed < 10
        server.settimeout(1)
        server.accept()[0].close()
