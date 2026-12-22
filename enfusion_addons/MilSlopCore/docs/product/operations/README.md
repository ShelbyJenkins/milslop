# Arma Reforger Server Deployment

To start a server, follow [Host a server](../../../../../enfusion_tools/README.md#host-a-server).
[Logging](LOGGING.md) covers production log levels and server diagnostics.
[performance rotation](PERF_ROTATION.md) owns the local load-measurement harness.

## Release and deployment boundary

Complete the module release gate and publishing procedure for the exact
source revision. Confirm the requested Workshop versions are available before
updating the hosted service.

Keep server configuration separate from deployment logic. Preserve add-on IDs,
include all scenario and cosmetic dependencies, and record the requested source
revision, scenario, and Workshop versions. Complete one manual deployment before
automating it.

A provider integration needs a stable service identifier, controlled restart,
status and log access, and credentials stored outside the repository (CI
secrets when running in CI).

Serialize deployment operations. An accepted restart request or a running
control-plane status does not establish success: verify the loaded add-on
versions, dependencies, scripts, expected scenario, and client reachability.
Detect restart loops and stop after a fixed deadline.

Keep a last known-good configuration and versions. Follow the provider's
rollback procedure, preserve bounded failure diagnostics outside the checkout,
and record both the attempted and restored versions. Routine logs and generated
reports are operational outputs, not repository documentation.
