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

"""Tests for the Amazon Braket PennyLane specialization, with an opt-in SV1 check."""

from __future__ import annotations

from importlib.util import find_spec
from typing import TYPE_CHECKING
from unittest.mock import Mock

import pytest

if TYPE_CHECKING or find_spec("pennylane2") is not None:
    import pennylane2 as qp
else:
    import pennylane as qp

from mqt.core import ddsim
from mqt.core.plugins.pennylane import PennyLaneConfigurationError, QDMIDevice

from amazon.braket.qdmi import AMAZON_BRAKET_QDMI_DEVICE_ID
from amazon.braket.qdmi.constants import JobParameter, SessionParameter
from amazon.braket.qdmi.pennylane import (
    AmazonBraketAqtIbexQ1Device,
    AmazonBraketDevice,
    AmazonBraketDM1Device,
    AmazonBraketIonQForte1Device,
    AmazonBraketIonQForteEnterprise1Device,
    AmazonBraketIQMEmeraldDevice,
    AmazonBraketIQMGarnetDevice,
    AmazonBraketRigettiAnkaa3Device,
    AmazonBraketRigettiCepheus1108QDevice,
    AmazonBraketSV1Device,
)

if TYPE_CHECKING:
    from collections.abc import Mapping

    from mqt.core.qdmi import Device
    from mqt.core.typing import QDMIJobParameters


@pytest.fixture
def device_configuration(
    monkeypatch: pytest.MonkeyPatch,
) -> list[tuple[str, Mapping[str, object], QDMIJobParameters]]:
    """Capture the provider-neutral constructor boundary without opening AWS.

    Returns:
        The captured device ID, session parameters, and job parameters.
    """
    calls: list[tuple[str, Mapping[str, object], QDMIJobParameters]] = []

    opened = Mock()
    monkeypatch.setattr("mqt.core.qdmi.builtin_driver.open_device", opened)

    def initialize(
        _device: QDMIDevice,
        *,
        device: Device,
        job_parameters: QDMIJobParameters | None = None,
        **_kwargs: object,
    ) -> None:
        assert device is opened.return_value
        calls.append((opened.call_args.args[0], opened.call_args.kwargs, dict(job_parameters or {})))

    monkeypatch.setattr(QDMIDevice, "__init__", initialize)
    return calls


def test_configures_explicit_qdmi_parameters(
    device_configuration: list[tuple[str, Mapping[str, object], QDMIJobParameters]],
) -> None:
    """Translate explicit Braket options to QDMI session and job fields."""
    device = AmazonBraketDevice(
        "arn:aws:braket:::device/quantum-simulator/amazon/sv1",
        wires=4,
        s3_destination_folder=("results", "/qaoa/run/"),
        region="eu-west-2",
        reservation_arn="arn:aws:braket:reservation/test",
        request_timeout_ms=750,
    )

    assert device_configuration == [
        (
            AMAZON_BRAKET_QDMI_DEVICE_ID,
            {
                "backend": "arn:aws:braket:::device/quantum-simulator/amazon/sv1",
                "request_timeout_ms": 750,
                "custom_parameters": {
                    SessionParameter.REGION: "eu-west-2",
                    SessionParameter.RESERVATION_ARN: "arn:aws:braket:reservation/test",
                },
            },
            {JobParameter.OUTPUT_S3_URI: "s3://results/qaoa/run"},
        )
    ]
    assert device.device_arn is not None
    assert device.device_arn.endswith("/amazon/sv1")
    assert device.s3_destination_folder == ("results", "/qaoa/run/")


@pytest.mark.parametrize("optional_override", [None, ""])
def test_uses_native_configuration_fallbacks(
    device_configuration: list[tuple[str, Mapping[str, object], QDMIJobParameters]],
    optional_override: str | None,
) -> None:
    """Leave AWS credentials, Region, reservation, and S3 fallback to the native device."""
    device = AmazonBraketDevice("arn:device", wires=2, region=optional_override, reservation_arn=optional_override)

    assert device_configuration == [
        (
            AMAZON_BRAKET_QDMI_DEVICE_ID,
            {"backend": "arn:device", "request_timeout_ms": None, "custom_parameters": None},
            {},
        )
    ]
    assert device.s3_destination_folder is None


@pytest.mark.parametrize(
    ("device_arn", "destination", "match"),
    [
        ("", ("results", "run"), "device_arn"),
        ("arn:device", ("", "run"), "bucket"),
        ("arn:device", ("ab", "run"), "bucket"),
        ("arn:device", ("Results", "run"), "bucket"),
        ("arn:device", ("s3://results", "run"), "bucket"),
        ("arn:device", ("results..archive", "run"), "bucket"),
        ("arn:device", ("results", "/"), "prefix"),
        ("arn:device", ("results", "run\nnext"), "prefix"),
    ],
)
def test_rejects_invalid_configuration(
    device_configuration: list[tuple[str, Mapping[str, object], QDMIJobParameters]],
    device_arn: str,
    destination: tuple[str, str],
    match: str,
) -> None:
    """Reject invalid explicit configuration before opening the native device."""
    with pytest.raises(PennyLaneConfigurationError, match=match):
        AmazonBraketDevice(device_arn, wires=2, s3_destination_folder=destination)
    assert not device_configuration


def test_missing_generic_arn_is_a_configuration_error(monkeypatch: pytest.MonkeyPatch) -> None:
    """A missing ARN must fail before contacting AWS."""
    opened = Mock()
    monkeypatch.setattr("mqt.core.qdmi.builtin_driver.open_device", opened)
    with pytest.raises(PennyLaneConfigurationError, match="device_arn"):
        AmazonBraketDevice()
    opened.assert_not_called()


def test_catalogue_device_rejects_empty_arn(
    device_configuration: list[tuple[str, Mapping[str, object], QDMIJobParameters]],
) -> None:
    """Require a non-empty ARN when overriding a PennyLane catalogue device."""
    with pytest.raises(PennyLaneConfigurationError, match="device_arn"):
        AmazonBraketSV1Device(device_arn="")
    assert not device_configuration


def test_stable_pennylane_entry_point(
    device_configuration: list[tuple[str, Mapping[str, object], QDMIJobParameters]],
) -> None:
    """Construct the specialization through its stable PennyLane device ID."""
    device = qp.device(
        AMAZON_BRAKET_QDMI_DEVICE_ID,
        device_arn="arn:device",
        wires=["left", "right"],
    )

    assert isinstance(device, AmazonBraketDevice)
    assert device_configuration


@pytest.mark.parametrize(
    ("device_id", "device_type"),
    [
        ("amazon.braket.aqt.ibex-q1", AmazonBraketAqtIbexQ1Device),
        ("amazon.braket.ionq.forte-1", AmazonBraketIonQForte1Device),
        ("amazon.braket.ionq.forte-enterprise-1", AmazonBraketIonQForteEnterprise1Device),
        ("amazon.braket.iqm.garnet", AmazonBraketIQMGarnetDevice),
        ("amazon.braket.iqm.emerald", AmazonBraketIQMEmeraldDevice),
        ("amazon.braket.rigetti.ankaa-3", AmazonBraketRigettiAnkaa3Device),
        ("amazon.braket.rigetti.cepheus-1-108q", AmazonBraketRigettiCepheus1108QDevice),
        ("amazon.braket.sv1", AmazonBraketSV1Device),
        ("amazon.braket.dm1", AmazonBraketDM1Device),
    ],
)
def test_catalogue_pennylane_entry_points(
    device_configuration: list[tuple[str, Mapping[str, object], QDMIJobParameters]],
    device_id: str,
    device_type: type[AmazonBraketDevice],
) -> None:
    """Construct every concrete catalogue entry without repeating its ARN."""
    device = qp.device(device_id, wires=2)

    assert isinstance(device, device_type)
    assert device.device_arn is None
    assert device_configuration == [
        (device_id, {"backend": None, "request_timeout_ms": None, "custom_parameters": None}, {})
    ]


def test_overrides_catalogue_configuration(
    device_configuration: list[tuple[str, Mapping[str, object], QDMIJobParameters]],
) -> None:
    """Override catalogue defaults through the same provider-specific options."""
    device = AmazonBraketSV1Device(
        "arn:override",
        wires=2,
        region="eu-west-2",
        reservation_arn="arn:reservation",
        s3_destination_folder=("results", "run"),
    )

    assert device.device_arn == "arn:override"
    assert device_configuration == [
        (
            "amazon.braket.sv1",
            {
                "backend": "arn:override",
                "request_timeout_ms": None,
                "custom_parameters": {
                    SessionParameter.REGION: "eu-west-2",
                    SessionParameter.RESERVATION_ARN: "arn:reservation",
                },
            },
            {JobParameter.OUTPUT_S3_URI: "s3://results/run"},
        )
    ]


def test_samples_with_qnode_shots(monkeypatch: pytest.MonkeyPatch) -> None:
    """Execute through MQT Core with the QNode's explicit shot count."""
    simulator = ddsim.open_device(num_qubits=2)
    opened = Mock(return_value=simulator)
    monkeypatch.setattr("mqt.core.qdmi.builtin_driver.open_device", opened)
    original = qp.device("amazon.braket.sv1", wires=2)
    device = qp.device("amazon.braket.default", device=original.qdmi_device, wires=["left", "right"])
    assert device.qdmi_device is simulator
    with pytest.raises(PennyLaneConfigurationError, match="session"):
        AmazonBraketDevice(device=simulator, region="us-east-1")
    opened.assert_called_once_with("amazon.braket.sv1", backend=None, request_timeout_ms=None, custom_parameters=None)
    assert device.device_id == simulator.id

    @qp.qnode(device, shots=5)
    def circuit() -> qp.measurements.CountsMP:
        qp.PauliX("left")
        return qp.counts(wires=["right", "left"])

    assert circuit() == {"01": 5}


@pytest.mark.live
def test_sv1_live() -> None:
    """Submit one eight-shot circuit through the installed PennyLane adapter."""
    device = qp.device("amazon.braket.sv1", wires=["left", "right"])

    @qp.qnode(device, shots=8)
    def circuit() -> qp.measurements.CountsMP:
        qp.PauliX("left")
        return qp.counts(wires=["right", "left"])

    assert circuit() == {"01": 8}
