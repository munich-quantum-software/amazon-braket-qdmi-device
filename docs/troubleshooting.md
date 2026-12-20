# Troubleshooting

## I can't find the device

[Check the installation](installation.md#check-the-installation) in the Python
environment where you run your application. Compare the path from
`amazon-braket-qdmi --catalog_path` with the entry for `amazon-braket-qdmi` in
[MQT Core's list of installed manifests](https://mqt.readthedocs.io/projects/core/latest/qdmi/configuration.html#installed-device-manifests).

If the paths differ, run `python -m amazon.braket.qdmi --catalog_path` with the
interpreter you use for your application. If the package is missing, install it
in that environment. If the paths match but the device ID is missing, check for
[configuration overrides](https://mqt.readthedocs.io/projects/core/latest/qdmi/configuration.html#discovery-and-precedence).
Start a new process after changing the configuration.

## I can't open a session

Check the [AWS credential chain](configuration.md#authentication) and the
[device Region](device_catalog.md). The device ARN and AWS client must use the
same Region.

## My job timed out

[Submission is asynchronous](usage.md#concurrent-submission). Keep the
QuantumTask ARN so you can check its status later. A wait timeout leaves the
remote task running.

[Reopen the job](https://mqt.readthedocs.io/projects/core/latest/qdmi/driver.html#run-and-recover-a-job)
to check its status. If submission failed before you received an ID, check the
provider's job history before trying again. Submitting again could duplicate the
work.

## My task finished but I cannot read the results

Check the [S3 destination](configuration.md#s3-result-destination) recorded for
the task. The identity that reads the results needs access to that location.
Retry the read after fixing permissions.

## My counts look reversed

Check whether the source has static terminal assignments. Otherwise results may
follow measured-qubit order. Compare a shot with only one bit set against the
[result ordering example](capabilities.md#interpret-the-results).

## A query returns `QDMI_ERROR_NOTSUPPORTED`

Check [operation sets](device_catalog.md#operation-sets) and whether the device
supports ProgramSets. Check the [supported capabilities](capabilities.md) before
relying on an optional property.

## Report a problem

[Contact support](support.md) with the package versions, platform, and a minimal
example. Remove credentials, account identifiers, and private service responses.
