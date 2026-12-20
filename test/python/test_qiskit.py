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

"""Tests for the Amazon Braket Qiskit backend, with an opt-in SV1 check."""

from __future__ import annotations

from pathlib import Path
from types import SimpleNamespace
from unittest.mock import Mock

import pytest
from mqt.core import ddsim
from mqt.core.mlir import (
    CompilationOptions,
    CompilerTarget,
    MappingOptions,
    OutputFormat,
    PayloadSpecification,
    TargetEnvironment,
    compile_program,
    serialize_program,
)
from mqt.core.plugins.qiskit import QDMIProvider
from mqt.core.plugins.qiskit.exceptions import CircuitValidationError
from mqt.core.qdmi import ProgramFormat, builtin_driver
from qiskit import ClassicalRegister, QuantumCircuit
from qiskit.circuit import Gate

from amazon.braket.qdmi import AMAZON_BRAKET_QDMI_DEVICE_ID
from amazon.braket.qdmi.constants import JobParameter, SessionParameter
from amazon.braket.qdmi.qiskit import AmazonBraketBackend


@pytest.fixture
def open_device(monkeypatch: pytest.MonkeyPatch) -> Mock:
    """Open DDSIM in place of AWS and record the requested session.

    Returns:
        The mock for the MQT Core driver.
    """
    opened = Mock(return_value=ddsim.open_device(num_qubits=2))
    monkeypatch.setattr(builtin_driver, "open_device", opened)
    return opened


def test_opens_catalogue_device(open_device: Mock) -> None:
    """Open a concrete device with optional session overrides."""
    backend = AmazonBraketBackend(
        "amazon.braket.sv1", region="eu-west-2", reservation_arn="arn:reservation", request_timeout_ms=750
    )
    assert backend.device_id == open_device.return_value.id
    open_device.assert_called_once_with(
        "amazon.braket.sv1",
        backend=None,
        request_timeout_ms=750,
        custom_parameters={SessionParameter.REGION: "eu-west-2", SessionParameter.RESERVATION_ARN: "arn:reservation"},
    )


def test_opens_generic_device(open_device: Mock) -> None:
    """Open the generic device with an explicit ARN."""
    backend = AmazonBraketBackend(device_arn="arn:device")
    assert backend.device_id == open_device.return_value.id
    open_device.assert_called_once_with(
        AMAZON_BRAKET_QDMI_DEVICE_ID, backend="arn:device", request_timeout_ms=None, custom_parameters=None
    )


def test_empty_catalogue_overrides(open_device: Mock) -> None:
    """Forward explicit empty connection overrides for a named Qiskit backend."""
    with pytest.raises(ValueError, match="device_arn"):
        AmazonBraketBackend("amazon.braket.sv1", device_arn="")
    AmazonBraketBackend("amazon.braket.sv1", region="", reservation_arn="")
    open_device.assert_called_once_with(
        "amazon.braket.sv1",
        backend=None,
        request_timeout_ms=None,
        custom_parameters={SessionParameter.REGION: "", SessionParameter.RESERVATION_ARN: ""},
    )


def test_generic_device_requires_arn(open_device: Mock) -> None:
    """Reject an unconfigured generic device before opening it."""
    with pytest.raises(ValueError, match="device_arn"):
        AmazonBraketBackend()
    open_device.assert_not_called()


def test_backend_from_device_id() -> None:
    """The inherited factory reuses the device and associates the provider."""
    provider = QDMIProvider()
    backend = AmazonBraketBackend.from_device_id("mqt.ddsim.default", provider=provider)
    assert isinstance(backend, AmazonBraketBackend)
    assert backend.provider is provider
    assert backend.device_id == backend.device.id == "mqt.ddsim.default"


def test_reuses_open_device(open_device: Mock) -> None:
    """Reuse a Slurm-selected session and reject conflicting overrides."""
    device = open_device.return_value
    backend = AmazonBraketBackend(device=device)
    assert backend.device is device
    assert backend.device_id == device.id
    with pytest.raises(ValueError, match="different device ID"):
        AmazonBraketBackend("amazon.braket.sv1", device=device)
    with pytest.raises(ValueError, match="cannot be combined"):
        AmazonBraketBackend(device=device, region="us-east-1")
    with pytest.raises(ValueError, match="cannot be combined"):
        AmazonBraketBackend(device=device, request_timeout_ms=750)
    open_device.assert_not_called()


def test_job_overrides(monkeypatch: pytest.MonkeyPatch) -> None:
    """Encode job defaults and per-run settings without submitting to AWS."""
    job = Mock()
    monkeypatch.setattr("mqt.core.plugins.qiskit.backend.QDMIJob", job)
    backend = AmazonBraketBackend(device=ddsim.open_device(num_qubits=2), output_s3_uri="s3://results/default")
    circuit = QuantumCircuit(1, 1)
    circuit.measure(0, 0)
    backend.run(circuit, output_s3_uri=None)
    assert job.call_args.kwargs["job_parameters"] is None
    backend.run(circuit)
    assert job.call_args.kwargs["job_parameters"] == {JobParameter.OUTPUT_S3_URI: "s3://results/default"}
    with pytest.raises(CircuitValidationError, match="bucket"):
        backend.run(circuit, output_s3_uri="results/run")
    with pytest.raises(CircuitValidationError, match="S3 result URI must be a string"):
        backend.run(circuit, output_s3_uri=42)


def test_core_measure_all_transport_fixture() -> None:
    """Keep the native transport fixture tied to real MQT Core compiler output."""
    target = CompilerTarget(
        "native fixture",
        [CompilerTarget.Site(site) for site in (1, 2, 5)],
        connectivity=CompilerTarget.Connectivity.all_to_all(),
        native_operations=CompilerTarget.NativeOperations([
            CompilerTarget.OperationCapability("prx", 1, 2),
            CompilerTarget.OperationCapability("cz", 2, 0),
            CompilerTarget.OperationCapability("measure", 1, 0),
        ]),
    )
    circuit = QuantumCircuit(2)
    circuit.rx(1.0, 0)
    circuit.cz(0, 1)
    circuit.measure_all()
    native = compile_program(
        circuit,
        target=target,
        options=CompilationOptions(seed=7, mapping=MappingOptions(trials=1)),
    )
    program = serialize_program(
        native, target=TargetEnvironment(target, PayloadSpecification.from_program_format(ProgramFormat.QASM3))
    )
    # Also submitted through the actual C++ transport in test_device_unit.cpp.
    fixtures = Path(__file__).parent / "fixtures"
    assert program.payload == (fixtures / "core-native.qasm").read_text()
    partial = QuantumCircuit(6, 3)
    partial.append(Gate("prx", 1, [1.0, 0.0]), [1])
    partial.cz(1, 2)
    partial.measure(5, 1)
    program = serialize_program(
        partial, target=TargetEnvironment(target, PayloadSpecification.from_program_format(ProgramFormat.QASM3))
    )
    assert program.payload == (fixtures / "core-partial.qasm").read_text()
    assert program.result_layout is not None
    assert program.result_layout.decode_bits("1") == "010"
    permuted = partial.copy()
    permuted.remove_final_measurements()
    permuted.add_register(ClassicalRegister(3, "out"))
    permuted.measure(5, 0)
    permuted.measure(1, 2)
    program = serialize_program(
        permuted, target=TargetEnvironment(target, PayloadSpecification.from_program_format(ProgramFormat.QASM3))
    )
    assert program.payload == (fixtures / "core-permuted.qasm").read_text()
    assert program.result_layout is not None
    assert program.result_layout.decode_bits("10") == "001"

    constant = QuantumCircuit(6, 4)
    constant.append(Gate("prx", 1, [1.0, 0.0]), [1])
    constant.cz(1, 2)
    program = serialize_program(
        constant, target=TargetEnvironment(target, PayloadSpecification.from_program_format(ProgramFormat.QASM3))
    )
    assert program.payload == (fixtures / "core-constant.qasm").read_text()
    assert program.result_layout is None
    assert program.result_width == 4


def test_core_sv1_phase_transport_fixture(monkeypatch: pytest.MonkeyPatch) -> None:
    """Preserve native SV1 names when MQT Core emits a sampled global phase."""
    # Supported gates from CapabilityFixtures.hpp's SV1 metadata. Arbitrary
    # unitary is not needed by this compiler target.
    names = ("h", "cnot", "rx", "ry", "rz", "measure", "gphase")
    target = CompilerTarget(
        "SV1 fixture",
        [CompilerTarget.Site(site) for site in range(4)],
        connectivity=CompilerTarget.Connectivity.all_to_all(),
        native_operations=CompilerTarget.NativeOperations([
            CompilerTarget.OperationCapability(
                name,
                0 if name == "gphase" else 2 if name == "cnot" else 1,
                int(name in {"rx", "ry", "rz", "gphase"}),
            )
            for name in names
        ]),
    )
    environment = TargetEnvironment(target, PayloadSpecification.from_program_format(ProgramFormat.QASM3))
    monkeypatch.setattr(
        "mqt.core.plugins.qiskit.backend.Context", lambda _device: SimpleNamespace(environment=environment)
    )
    backend = AmazonBraketBackend(device=ddsim.open_device(num_qubits=4))
    assert backend.coupling_map is None
    circuit = QuantumCircuit(4, 4)
    circuit.x(3)
    circuit.cx(3, 0)
    circuit.measure(range(4), range(4))
    native = backend.compile(
        circuit, output=OutputFormat.QISKIT, options=CompilationOptions(seed=7, mapping=MappingOptions(trials=1))
    )
    program = serialize_program(native, target=environment)
    assert program.payload == (Path(__file__).parent / "fixtures" / "core-sv1-phase.qasm").read_text()


@pytest.mark.live
def test_sv1_live() -> None:
    """Compile and submit one eight-shot circuit through the Qiskit backend."""
    backend = AmazonBraketBackend("amazon.braket.sv1")
    circuit = QuantumCircuit(2)
    circuit.x(0)
    circuit.measure_all()

    native = backend.compile(circuit)
    assert backend.run(native, shots=8).result().get_counts() == {"01": 8}
