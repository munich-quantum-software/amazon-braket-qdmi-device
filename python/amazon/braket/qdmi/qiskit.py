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

"""Qiskit integration for the Amazon Braket QDMI device."""

from __future__ import annotations

from typing import TYPE_CHECKING

try:
    from mqt.core.plugins.qiskit.backend import QDMIBackend
except ImportError as error:
    msg = "Install 'amazon-braket-qdmi[qiskit]' to use the Qiskit backend."
    raise ImportError(msg) from error

from . import AMAZON_BRAKET_QDMI_DEVICE_ID, job_parameters, open_device

if TYPE_CHECKING:
    from collections.abc import Mapping
    from typing import ClassVar

    from mqt.core.plugins.qiskit.provider import QDMIProvider
    from mqt.core.qdmi import Device as QDMIDeviceHandle

__all__ = ["AmazonBraketBackend"]


def __dir__() -> list[str]:
    return __all__


class AmazonBraketBackend(QDMIBackend):
    """Qiskit backend for an Amazon Braket QDMI catalogue device.

    Args:
        device_id: Stable ID from the packaged Amazon Braket device catalogue.
        device: An already-open Amazon Braket QDMI device.
        provider: Qiskit provider associated with this backend.
        device_arn: Optional ARN override. The generic device requires an ARN.
        region: Optional AWS Region override.
        reservation_arn: Session reservation ARN. Override it per job with
            ``run(reservation_id=...)``.
        request_timeout_ms: Timeout in milliseconds for each AWS request.
        output_s3_uri: Default S3 destination for job results.
    """

    _job_options: ClassVar[Mapping[str, object]] = {"output_s3_uri": None}
    _job_parameters = staticmethod(job_parameters)

    def __init__(
        self,
        device_id: str | None = None,
        *,
        device: QDMIDeviceHandle | None = None,
        provider: QDMIProvider | None = None,
        device_arn: str | None = None,
        region: str | None = None,
        reservation_arn: str | None = None,
        request_timeout_ms: int | None = None,
        output_s3_uri: str | None = None,
    ) -> None:
        """Open the selected Amazon Braket device and adapt it for Qiskit.

        Raises:
            ValueError: If the generic device has no ARN or session settings conflict with an open device.
        """
        if device is None:
            device_id = device_id or AMAZON_BRAKET_QDMI_DEVICE_ID
            device = open_device(
                device_id,
                device_arn=device_arn,
                region=region,
                reservation_arn=reservation_arn,
                request_timeout_ms=request_timeout_ms,
            )
        elif (device_id is not None and device_id != device.id) or any(
            value is not None for value in (device_arn, region, reservation_arn, request_timeout_ms)
        ):
            msg = "An already-open device cannot be combined with a different device ID or session overrides."
            raise ValueError(msg)
        super().__init__(device=device, provider=provider, device_id=device_id)
        if output_s3_uri is not None:
            self.set_options(output_s3_uri=output_s3_uri)
