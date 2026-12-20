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

"""PennyLane specialization for the Amazon Braket QDMI device."""

from __future__ import annotations

import re
import unicodedata
from typing import TYPE_CHECKING, ClassVar

from mqt.core.plugins.pennylane.device import QDMIDevice
from mqt.core.plugins.pennylane.exceptions import PennyLaneConfigurationError

from . import AMAZON_BRAKET_QDMI_DEVICE_ID, job_parameters, open_device

if TYPE_CHECKING:
    from collections.abc import Hashable, Sequence

    from mqt.core.qdmi import Device


__all__ = [
    "AmazonBraketAqtIbexQ1Device",
    "AmazonBraketDM1Device",
    "AmazonBraketDevice",
    "AmazonBraketIQMEmeraldDevice",
    "AmazonBraketIQMGarnetDevice",
    "AmazonBraketIonQForte1Device",
    "AmazonBraketIonQForteEnterprise1Device",
    "AmazonBraketRigettiAnkaa3Device",
    "AmazonBraketRigettiCepheus1108QDevice",
    "AmazonBraketSV1Device",
]

_S3_BUCKET_NAME = re.compile(r"[a-z0-9][a-z0-9.-]{1,61}[a-z0-9]")


def _s3_destination_uri(value: tuple[str, str] | None) -> str | None:
    """Convert PennyLane's bucket-prefix pair to the native QDMI S3 URI.

    Returns:
        The complete S3 URI, or ``None`` to use the native fallback.

    Raises:
        PennyLaneConfigurationError: If an explicit bucket or prefix is invalid.
    """
    if value is None:
        return None

    bucket, prefix = value
    prefix = prefix.strip("/")
    if _S3_BUCKET_NAME.fullmatch(bucket) is None or ".." in bucket:
        msg = "The Amazon Braket S3 bucket must be a valid 3-63 character bucket name."
        raise PennyLaneConfigurationError(msg)
    if not prefix or any(unicodedata.category(character) == "Cc" for character in prefix):
        msg = "The Amazon Braket S3 result prefix must be non-empty and contain no control characters."
        raise PennyLaneConfigurationError(msg)
    return f"s3://{bucket}/{prefix}"


class AmazonBraketDevice(QDMIDevice):
    """Execute PennyLane circuits through the Amazon Braket QDMI device.

    Args:
        device_arn: ARN of a gate-based Amazon Braket device or simulator. The
            generic device requires an ARN. Catalogue-specific subclasses use
            their packaged ARN when this argument is omitted.
        wires: PennyLane qubit labels or number of qubits.
        device: An open Amazon Braket device. Omit the ARN and session settings when reusing it.
        s3_destination_folder: Optional S3 ``(bucket, prefix)``. If omitted,
            the native device uses the automatic regional result bucket.
        region: Optional AWS region override.
        request_timeout_ms: Timeout in milliseconds for each AWS request.
        reservation_arn: Optional Braket reservation ARN.
    """

    qdmi_device_id: ClassVar[str] = AMAZON_BRAKET_QDMI_DEVICE_ID

    def __init__(
        self,
        device_arn: str | None = None,
        wires: int | Sequence[Hashable] | None = None,
        *,
        device: Device | None = None,
        s3_destination_folder: tuple[str, str] | None = None,
        region: str | None = None,
        reservation_arn: str | None = None,
        request_timeout_ms: int | None = None,
    ) -> None:
        """Open or reuse an Amazon Braket QDMI session.

        Raises:
            PennyLaneConfigurationError: If the session settings conflict or the S3 destination is invalid.
        """
        if device is not None and any(
            value is not None for value in (device_arn, region, reservation_arn, request_timeout_ms)
        ):
            msg = "An open device cannot be combined with an ARN or session settings."
            raise PennyLaneConfigurationError(msg)
        if device_arn is not None and not device_arn:
            msg = "Amazon Braket execution requires a non-empty device_arn."
            raise PennyLaneConfigurationError(msg)

        s3_uri = _s3_destination_uri(s3_destination_folder)
        try:
            parameters = job_parameters(output_s3_uri=s3_uri)
            if device is None:
                device = open_device(
                    self.qdmi_device_id,
                    device_arn=device_arn,
                    region=region or None,
                    reservation_arn=reservation_arn or None,
                    request_timeout_ms=request_timeout_ms,
                )
        except (IndexError, RuntimeError, TypeError, ValueError) as error:
            raise PennyLaneConfigurationError(str(error)) from error

        self._device_arn = device_arn
        self._s3_destination_folder = s3_destination_folder
        super().__init__(device=device, wires=wires, job_parameters=parameters)

    @property
    def device_arn(self) -> str | None:
        """Explicit ARN override, or ``None`` when using a catalogue default."""
        return self._device_arn

    @property
    def s3_destination_folder(self) -> tuple[str, str] | None:
        """Explicit S3 override, or ``None`` for automatic result-bucket resolution."""
        return self._s3_destination_folder


class AmazonBraketAqtIbexQ1Device(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's AQT Ibex Q1 definition."""

    qdmi_device_id = "amazon.braket.aqt.ibex-q1"


class AmazonBraketIonQForte1Device(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's IonQ Forte 1 definition."""

    qdmi_device_id = "amazon.braket.ionq.forte-1"


class AmazonBraketIonQForteEnterprise1Device(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's IonQ Forte Enterprise 1 definition."""

    qdmi_device_id = "amazon.braket.ionq.forte-enterprise-1"


class AmazonBraketIQMGarnetDevice(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's IQM Garnet definition."""

    qdmi_device_id = "amazon.braket.iqm.garnet"


class AmazonBraketIQMEmeraldDevice(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's IQM Emerald definition."""

    qdmi_device_id = "amazon.braket.iqm.emerald"


class AmazonBraketRigettiAnkaa3Device(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's Rigetti Ankaa 3 definition."""

    qdmi_device_id = "amazon.braket.rigetti.ankaa-3"


class AmazonBraketRigettiCepheus1108QDevice(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's Rigetti Cepheus 1 108Q definition."""

    qdmi_device_id = "amazon.braket.rigetti.cepheus-1-108q"


class AmazonBraketSV1Device(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's SV1 definition."""

    qdmi_device_id = "amazon.braket.sv1"


class AmazonBraketDM1Device(AmazonBraketDevice):
    """PennyLane entry point for the catalogue's DM1 definition."""

    qdmi_device_id = "amazon.braket.dm1"
