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

"""Check the published aliases against the MQT Core values they name."""

from mqt.core.qdmi import CustomJobParameter, CustomProperty, CustomSessionParameter

from amazon.braket.qdmi import constants


def test_custom_aliases() -> None:
    """Check that the provider aliases are MQT Core enum members."""
    assert constants.SessionParameter.REGION is CustomSessionParameter.CUSTOM2
    assert constants.SessionParameter.RESERVATION_ARN is CustomSessionParameter.CUSTOM3
    assert constants.JobParameter.OUTPUT_S3_URI is CustomJobParameter.CUSTOM1
    assert constants.JobParameter.RESERVATION_ARN is CustomJobParameter.CUSTOM3
    assert constants.DeviceProperty.SUPPORTED_OPERATIONS is CustomProperty.CUSTOM1
    assert constants.JobProperty.OUTPUT_S3_URI is CustomProperty.CUSTOM1
