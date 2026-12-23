# Capabilities and limitations

Choose a [gate-model simulator or QPU](device_catalog.md). See the
[native API](api.md) for individual properties and return codes.

| QDMI capability        | Behavior                                                                                                                                |
| ---------------------- | --------------------------------------------------------------------------------------------------------------------------------------- |
| Metadata               | The first property query reads the device schema. Status and queue queries refresh it. Open a new session to refresh cached properties. |
| Sites and operations   | Use the [operation set](device_catalog.md#operation-sets) to distinguish native QPU gates from operations accepted in OpenQASM.         |
| Calibration            | Available calibration data depends on the device schema.                                                                                |
| Program formats        | Submit [OpenQASM 2 or 3](usage.md). QPU programs must already use native gates and physical sites.                                      |
| Batching               | Use a [ProgramSet](usage.md#multiple-circuits) on supported devices. SV1 and DM1 require separate tasks.                                |
| Queue and reservations | Query position while queued if AWS reports it. A [reservation ARN](configuration.md#job-parameters) selects a reserved window.          |
| Results                | Read [shots and counts](api.md#job-results) from the task results in S3.                                                                |
| Job retrieval          | Save the QuantumTask ARN after AWS accepts the task. Reopen it with access to the task and its S3 results.                              |
| Cancellation           | [Cancel pending work](usage.md#concurrent-submission) before freeing the handle. Check whether a remote task finished first.            |

## Interpret the results

For a static readout into one two-bit register, assigning 1 to bit 0 and 0 to
bit 1 gives `01`. For programs outside the supported static subset, the device
falls back to [measured-qubit order](api.md#job-results).

See
[Run and recover a job](https://mqt.readthedocs.io/projects/core/latest/qdmi/driver.html#run-and-recover-a-job)
for the MQT Core calls to wait, check the status, and reopen an existing job.
