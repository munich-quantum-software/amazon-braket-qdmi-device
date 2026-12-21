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

from functools import partial
from typing import TYPE_CHECKING

from mqt.core.plugins.pennylane.device import QDMIDevice
from mqt.core.plugins.pennylane.exceptions import PennyLaneConfigurationError

from . import job_parameters
from ._session import resolve_device

if TYPE_CHECKING:
    from collections.abc import Hashable, Sequence
    from typing import Unpack

    from mqt.core.qdmi import Device

    from . import SessionOptions

__all__ = ["AmazonBraketDevice"]


class AmazonBraketDevice(QDMIDevice):
    """Execute PennyLane circuits through the Amazon Braket QDMI device.

    Args:
        device_id: Catalogue ID. Defaults to ``amazon.braket.default`` when opening a session.
        wires: PennyLane qubit labels or number of qubits.
        device: An open Amazon Braket device. Its ID must match any selected catalogue entry.
        output_s3_uri: S3 destination for results, such as ``s3://my-bucket/tasks``.
        **session: Connection settings accepted by :func:`amazon.braket.qdmi.open_device`.
    """

    def __init__(
        self,
        device_id: str | None = None,
        wires: int | Sequence[Hashable] | None = None,
        *,
        device: Device | None = None,
        output_s3_uri: str | None = None,
        **session: Unpack[SessionOptions],
    ) -> None:
        """Open or reuse an Amazon Braket QDMI session.

        Raises:
            PennyLaneConfigurationError: If the session settings conflict or the S3 destination is invalid.
        """
        try:
            parameters = job_parameters(output_s3_uri=output_s3_uri)
            device = resolve_device(device_id, device, session)
        except (IndexError, RuntimeError, TypeError, ValueError) as error:
            raise PennyLaneConfigurationError(str(error)) from error
        super().__init__(device=device, wires=wires, job_parameters=parameters)


# PennyLane calls the entry point without passing the selected plugin name.
_aqt_ibex_q1 = partial(AmazonBraketDevice, "amazon.braket.aqt.ibex-q1")
_ionq_forte_1 = partial(AmazonBraketDevice, "amazon.braket.ionq.forte-1")
_ionq_forte_enterprise_1 = partial(AmazonBraketDevice, "amazon.braket.ionq.forte-enterprise-1")
_iqm_garnet = partial(AmazonBraketDevice, "amazon.braket.iqm.garnet")
_iqm_emerald = partial(AmazonBraketDevice, "amazon.braket.iqm.emerald")
_rigetti_ankaa_3 = partial(AmazonBraketDevice, "amazon.braket.rigetti.ankaa-3")
_rigetti_cepheus_1_108q = partial(AmazonBraketDevice, "amazon.braket.rigetti.cepheus-1-108q")
_sv1 = partial(AmazonBraketDevice, "amazon.braket.sv1")
_dm1 = partial(AmazonBraketDevice, "amazon.braket.dm1")
