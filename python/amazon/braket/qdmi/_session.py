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

import re
import unicodedata
from typing import TYPE_CHECKING, TypedDict

if TYPE_CHECKING:
    from mqt.core.qdmi import CustomJobParameter, Device


AMAZON_BRAKET_QDMI_DEVICE_ID = "amazon.braket.default"


class SessionOptions(TypedDict, total=False):
    """Connection settings accepted by the Amazon Braket adapters."""

    device_arn: str | None
    region: str | None
    reservation_arn: str | None
    request_timeout_ms: int | None


def open_device(
    device_id: str = AMAZON_BRAKET_QDMI_DEVICE_ID,
    *,
    device_arn: str | None = None,
    region: str | None = None,
    reservation_arn: str | None = None,
    request_timeout_ms: int | None = None,
) -> Device:
    """Open a catalogue device with optional session overrides.

    Args:
        device_id: ID from the installed Amazon Braket catalogue.
        device_arn: Device ARN. Required for the generic device. Overrides a named entry's ARN.
        region: AWS Region for the session.
        reservation_arn: Session reservation. Pass ``reservation_id`` to override it for one job.
        request_timeout_ms: Timeout in milliseconds for each AWS request.

    Returns:
        The selected Amazon Braket device.

    Raises:
        ValueError: If the generic device has no ARN or an explicit ARN is empty.
    """
    from mqt.core.qdmi import builtin_driver  # ruff: ignore[import-outside-top-level] - MQT Core is optional.

    if not device_arn and (device_arn is not None or device_id == AMAZON_BRAKET_QDMI_DEVICE_ID):
        msg = "Amazon Braket requires a non-empty device_arn."
        raise ValueError(msg)

    from .constants import SessionParameter  # ruff: ignore[import-outside-top-level] - MQT Core is optional.

    custom = {}
    if region is not None:
        custom[SessionParameter.REGION] = region
    if reservation_arn is not None:
        custom[SessionParameter.RESERVATION_ARN] = reservation_arn
    return builtin_driver.open_device(
        device_id, backend=device_arn, request_timeout_ms=request_timeout_ms, custom_parameters=custom or None
    )


def job_parameters(*, output_s3_uri: str | None = None) -> dict[CustomJobParameter, str]:
    """Build the per-job override for the S3 result URI.

    Returns:
        The QDMI job mapping. Omit the URI to use the native default.

    Raises:
        TypeError: If the override is not a string.
        ValueError: If the URI has an invalid bucket or prefix.
    """
    if output_s3_uri is None:
        return {}
    if not isinstance(output_s3_uri, str):
        msg = "The Amazon Braket S3 result URI must be a string."
        raise TypeError(msg)

    scheme, _, destination = output_s3_uri.partition("://")
    bucket, _, prefix = destination.partition("/")
    if scheme != "s3" or not re.fullmatch(r"[a-z0-9][a-z0-9.-]{1,61}[a-z0-9]", bucket) or ".." in bucket:
        msg = "Specify a valid S3 bucket in s3://bucket/prefix."
        raise ValueError(msg)
    if not prefix.strip("/") or any(unicodedata.category(char) == "Cc" for char in prefix):
        msg = "The S3 result prefix must be non-empty and contain no control characters."
        raise ValueError(msg)

    from .constants import JobParameter  # ruff: ignore[import-outside-top-level] - MQT Core is optional.

    return {JobParameter.OUTPUT_S3_URI: output_s3_uri}


def resolve_device(device_id: str | None, device: Device | None, session: SessionOptions) -> Device:
    """Open or reuse a device for an SDK adapter.

    Returns:
        The selected QDMI device.

    Raises:
        ValueError: If the ID or session settings conflict with an open device.
    """
    if device is None:
        return open_device(AMAZON_BRAKET_QDMI_DEVICE_ID if device_id is None else device_id, **session)
    if (device_id is not None and device_id != device.id) or any(value is not None for value in session.values()):
        msg = "An already-open device cannot be combined with a different device ID or session settings."
        raise ValueError(msg)
    return device
