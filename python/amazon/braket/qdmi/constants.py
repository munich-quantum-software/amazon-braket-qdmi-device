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

"""Aliases for Amazon Braket-specific QDMI values.

Parameter aliases name keyword arguments for MQT Core. Format, property, and
result aliases are MQT Core enum members.
"""

from typing import Final

from mqt.core.qdmi import CustomProperty

__all__ = [
    "DEVICE_PROPERTY_SUPPORTED_OPERATIONS",
    "JOB_PARAMETER_OUTPUT_S3_URI",
    "JOB_PARAMETER_RESERVATION_ARN",
    "JOB_PROPERTY_OUTPUT_S3_URI",
    "SESSION_PARAMETER_REGION",
    "SESSION_PARAMETER_RESERVATION_ARN",
]

#: AWS Region for the session.
SESSION_PARAMETER_REGION: Final = "custom2"

#: Reservation ARN inherited by jobs in the session.
SESSION_PARAMETER_RESERVATION_ARN: Final = "custom3"

#: S3 destination for this job's results.
JOB_PARAMETER_OUTPUT_S3_URI: Final = "custom1"

#: Reservation ARN for this job.
JOB_PARAMETER_RESERVATION_ARN: Final = "custom3"

#: Operations accepted by the Amazon Braket device.
DEVICE_PROPERTY_SUPPORTED_OPERATIONS: Final = CustomProperty.CUSTOM1

#: Resolved S3 directory for this job's results.
JOB_PROPERTY_OUTPUT_S3_URI: Final = CustomProperty.CUSTOM1
