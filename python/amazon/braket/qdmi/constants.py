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

"""Names for Amazon Braket-specific slots that can be passed directly to MQT Core."""

from typing import Final

from mqt.core.qdmi import CustomJobParameter, CustomProperty, CustomSessionParameter

__all__ = ["DeviceProperty", "JobParameter", "JobProperty", "SessionParameter"]


class SessionParameter:
    """Amazon Braket-specific QDMI session parameters."""

    #: AWS Region for the session.
    REGION: Final = CustomSessionParameter.CUSTOM2

    #: Reservation ARN inherited by jobs in the session.
    RESERVATION_ARN: Final = CustomSessionParameter.CUSTOM3


class JobParameter:
    """Amazon Braket-specific QDMI job parameters."""

    #: S3 destination for this job's results.
    OUTPUT_S3_URI: Final = CustomJobParameter.CUSTOM1

    #: Reservation ARN for this job.
    RESERVATION_ARN: Final = CustomJobParameter.CUSTOM3


class DeviceProperty:
    """Amazon Braket-specific QDMI device properties."""

    #: Operations accepted by the Amazon Braket device.
    SUPPORTED_OPERATIONS: Final = CustomProperty.CUSTOM1


class JobProperty:
    """Amazon Braket-specific QDMI job properties."""

    #: Resolved S3 directory for this job's results.
    OUTPUT_S3_URI: Final = CustomProperty.CUSTOM1
