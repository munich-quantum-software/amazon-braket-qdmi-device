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

"""Amazon Braket session settings shared by the Python adapters."""

from __future__ import annotations

from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from mqt.core.qdmi import CustomJobParameter, Device
    from mqt.core.typing import QDMISessionParameters


AMAZON_BRAKET_QDMI_DEVICE_ID = "amazon.braket.default"


def session_parameters(
    *,
    device_arn: str | None = None,
    region: str | None = None,
    reservation_arn: str | None = None,
) -> QDMISessionParameters:
    """Translate explicit connection overrides to native QDMI parameters.

    Returns:
        Parameters that leave omitted settings to the native device.
    """
    parameters: QDMISessionParameters = {}
    if device_arn is not None:
        parameters["backend"] = device_arn
    if region is None and reservation_arn is None:
        return parameters

    from .constants import SessionParameter  # ruff: ignore[import-outside-top-level] - MQT Core is optional.

    custom = {}
    if region is not None:
        custom[SessionParameter.REGION] = region
    if reservation_arn is not None:
        custom[SessionParameter.RESERVATION_ARN] = reservation_arn
    parameters["custom_parameters"] = custom
    return parameters


def open_device(
    device_id: str = AMAZON_BRAKET_QDMI_DEVICE_ID,
    *,
    device_arn: str | None = None,
    region: str | None = None,
    reservation_arn: str | None = None,
) -> Device:
    """Open a catalogue device with optional ARN, Region and reservation overrides.

    Returns:
        The selected Amazon Braket device.

    Raises:
        ValueError: If the generic device has no ARN.
    """
    from mqt.core.qdmi import builtin_driver  # ruff: ignore[import-outside-top-level] - MQT Core is optional.

    if device_id == AMAZON_BRAKET_QDMI_DEVICE_ID and not device_arn:
        msg = "The generic Amazon Braket device requires a non-empty device_arn."
        raise ValueError(msg)
    return builtin_driver.open_device(
        device_id, **session_parameters(device_arn=device_arn, region=region, reservation_arn=reservation_arn)
    )


def job_parameters(*, output_s3_uri: str | None = None) -> dict[CustomJobParameter, str]:
    """Build the per-job override for the S3 result URI.

    Returns:
        The QDMI job mapping. Omit the URI to use the native default.

    Raises:
        TypeError: If the override is not a string.
    """
    if output_s3_uri is None:
        return {}
    if not isinstance(output_s3_uri, str):
        msg = "The Amazon Braket S3 result URI must be a string."
        raise TypeError(msg)

    from .constants import JobParameter  # ruff: ignore[import-outside-top-level] - MQT Core is optional.

    return {JobParameter.OUTPUT_S3_URI: output_s3_uri}
