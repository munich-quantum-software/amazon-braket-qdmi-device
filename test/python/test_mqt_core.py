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

import ctypes
import json
import socket
import sys
import time
from contextlib import ExitStack
from importlib.metadata import distribution
from socketserver import StreamRequestHandler, ThreadingTCPServer
from threading import Event, Thread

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
        device = open_device(request_timeout_ms=200)
        start = time.monotonic()
        with pytest.raises(RuntimeError) as error:
            device.retrieve_job_by_id("test")
        elapsed = time.monotonic() - start
        if sys.platform == "win32":
            print(f"Original test {elapsed=:.3f}s {error.value}")
            server.settimeout(1)
            try:
                server.accept()[0].close()
            except OSError as exc:
                print(f"Original accept failed with {exc}")
            else:
                print("Original connection accepted")
            monkeypatch.setenv("AWS_EC2_METADATA_DISABLED", "true")
            monkeypatch.setenv("AWS_RETRY_MODE", "standard")
            for setting in (200, 1200, None, 5500):
                _measure(monkeypatch, setting, "headers")
            for stall in ("status", "body"):
                _measure(monkeypatch, 200, stall)
            _measure(monkeypatch, None, "body")
            for setting in (200, 1200, 3000):
                _measure(monkeypatch, setting, "headers", "GET")
            _measure(monkeypatch, 200, "headers", "POST")
        assert 0.15 <= elapsed < 2
        # WinHTTP can report a stalled read as a generic network failure.
        if sys.platform != "win32":
            assert "Timeout" in str(error.value)
            server.settimeout(1)
            server.accept()[0].close()


def _winhttp(port: int, timeout: int, method: str) -> str:
    """Issue a synchronous WinHTTP request without MQT Core or the AWS SDK.

    Returns:
        The effective receive timeout, elapsed time, and native error code.
    """
    if sys.platform != "win32":
        raise NotImplementedError
    api = ctypes.WinDLL("winhttp", use_last_error=True)
    for create in (api.WinHttpOpen, api.WinHttpConnect, api.WinHttpOpenRequest):
        create.restype = ctypes.c_void_p
    with ExitStack() as stack:

        def handle(value: int | None) -> ctypes.c_void_p:
            if not value:
                raise ctypes.WinError(ctypes.get_last_error())
            result = ctypes.c_void_p(value)
            stack.callback(api.WinHttpCloseHandle, result)
            return result

        session = handle(api.WinHttpOpen("timeout-test", 1, None, None, 0))
        connect = min(timeout, 1000)
        assert api.WinHttpSetTimeouts(session, connect, connect, -1, timeout)
        connection = handle(api.WinHttpConnect(session, "127.0.0.1", port, 0))
        request = handle(api.WinHttpOpenRequest(connection, method, "/test", None, None, None, 0))
        read_ms = ctypes.c_ulong()
        size = ctypes.c_ulong(ctypes.sizeof(read_ms))
        # WINHTTP_OPTION_RECEIVE_TIMEOUT
        assert api.WinHttpQueryOption(request, 6, ctypes.byref(read_ms), ctypes.byref(size))
        assert api.WinHttpSendRequest(request, None, 0, None, 0, 0, 0)
        sent = time.perf_counter()
        ok = api.WinHttpReceiveResponse(request, None)
        code = 0 if ok else ctypes.get_last_error()
        return f"configured={read_ms.value}ms receive={time.perf_counter() - sent:.3f}s error={code}"


def _measure(monkeypatch: pytest.MonkeyPatch, timeout: int | None, mode: str, method: str = "") -> None:
    """Collect per-connection timings and AWS attempt numbers."""
    done = Event()
    requests: list[tuple[float, str]] = []

    class Handler(StreamRequestHandler):
        def handle(self) -> None:
            """Record a request without returning the full response."""
            self.request.settimeout(30)
            attempt = ""
            for line in self.rfile:
                if line.lower().startswith(b"amz-sdk-request:"):
                    attempt = line.partition(b":")[2].strip().decode("ascii")
                if line == b"\r\n":
                    break
            requests.append((round(time.perf_counter() - start, 3), attempt))
            if mode == "status":
                self.wfile.write(b"HTTP/1.1 200 OK\r\n")
            if mode == "body":
                self.wfile.write(b"HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n{")
            done.wait(40)

    with ThreadingTCPServer(("127.0.0.1", 0), Handler) as server:
        port = server.server_address[1]
        monkeypatch.setenv("AWS_ENDPOINT_URL_BRAKET", f"http://127.0.0.1:{port}")
        device = None if method else open_device(request_timeout_ms=timeout)
        thread = Thread(target=server.serve_forever, args=(0.02,))
        thread.start()
        result = "success"
        start = time.perf_counter()
        try:
            if device is None:
                assert timeout is not None
                result = _winhttp(port, timeout, method)
            else:
                device.retrieve_job_by_id("test")
        except (RuntimeError, OSError) as error:
            result = str(error)
        finally:
            elapsed = time.perf_counter() - start
            done.set()
            server.shutdown()
            thread.join()
    print(f"{method or 'QDMI'} {timeout=} {mode=} {elapsed=:.3f}s {requests=} {result}", flush=True)
