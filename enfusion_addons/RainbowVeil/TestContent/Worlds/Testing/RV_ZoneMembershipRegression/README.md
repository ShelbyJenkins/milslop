# Focused membership regressions

This world runs only `RV_ZoneMembershipRegressionComponent` during component
initialization. It does not invoke the geometry/authoring suites or start native
bleed, radio, camera, vision, or vehicle effects.

The fixture uses the real registration and dispatch methods with an explicit
test clock. Local observations are synthetic so their build count and shared
identity are observable. Player batches use the real `PlayerManager` with a
previously connected test ID seeded into history. The bleed probe runs the
production batch cleanup against a state without native damage resources. The
provider-recovery case uses a real provider, configuration, and mutable circle.
The test service disables automatic callqueue scheduling; these assertions do
not establish native timer behavior or multiplayer/effect parity.

Run the world with the RainbowVeil project,
`enfusion_addons\RainbowVeil\TestContent\RainbowVeilTestContent.gproj`, using a separate local server
profile and `-noBackend`. **Run with the validation runner** below does this and
assembles the add-on directories.

Read the profile's `script.log` for `RV_MEMBERSHIP_REGRESSION event=complete`. A
pass is `failed=0`. The two recovery cases each deliberately emit an
`RV_PLAY_ZONE` `source_invalid` diagnostic before repairing their invalid-radius
source.

The focused checks cover disconnect delivery and retirement across unequal
cadences, consumer unregistration, defensive bleed cleanup for missing IDs,
provider recovery without an external query, retained-authority-scope
isolation, shared registration-time passes in all three lanes, and synchronous
rule restart while provider recovery builds a pass.

Three of them exist because the implementation failed them, and they are the
ones to watch when the membership layer changes:

- With a 100 ms consumer and 250 ms consumers, a player who disconnects before
  100 ms must reach both intervals by their next due pass. Only the 100 ms
  consumer received `DISCONNECTED`, leaving the 250 ms bleed state tracked.
- A source whose radius is invalid and then repaired without a provider event
  must become available on the next membership pass. It stayed unavailable
  until a separate direct query refreshed the provider.
- A consumer that registers a second consumer during its callback must hand the
  new one the in-flight observation without a second subject sample.
  Registration built another observation and delivered a different object.

## Run with the validation runner

From the repository root:

```powershell
./milslop/enfusion_addons/RainbowVeil/tools/Invoke-RVValidation.ps1 -World RV_ZoneMembershipRegression
```

The runner starts the dedicated server on this world and passes the world on:

```text
RV_MEMBERSHIP_REGRESSION event=complete passed=<n> failed=0
```

Every run executes all ten cases. The two provider-recovery cases each log one
expected error before repairing their source, so a passing run also contains
two `SCRIPT (E)` lines carrying:

```text
RV_PLAY_ZONE event=snapshot_rejected reason=source_invalid ...
```
