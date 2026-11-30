# Salt Line Remaining Work

This page lists only work that is not complete. Implemented behavior belongs
in [Team selection](TEAM_SELECTION.md), integration instructions in
[Setup and external API](SETUP.md), UI changes in
[UI customization](UI_CUSTOMIZATION.md), and the acceptance cases in
[Validation](VALIDATION.md).

## Coverage to add

Each item closes on a hosted run with real connections, not on a fixture rerun.

### Automatic assignment

Widen the controlled configuration matrix for
[`SL-OBS-AUTO-ASSIGN`](VALIDATION.md#sl-obs-auto-assign) to include the
connector-identity authority marker and the locked-roster local-to-backend
migration case.

### Bot population

Add a consumer actor-adapter fixture for
[`SL-OBS-BOT-POPULATION`](VALIDATION.md#sl-obs-bot-population) that covers:

- actual bot death and replacement spawn;
- opaque Salt Line team application to physical actors;
- dormant replacement actors and retirement debt;
- human displacement and later slot reactivation; and
- capacity exhaustion.

It must correlate the physical actors with the authoritative logical-slot
diagnostics.

### Geographic assignment

Widen the invalid-signal matrix for
[`SL-OBS-GEOGRAPHIC`](VALIDATION.md#sl-obs-geographic).

## Deferred generic functionality

The current supported modes do not require these items, but they remain
unimplemented roadmap work:

- `SL_MODE_HYBRID` selection;
- automatic server-owned connector position sampling;
- `SL_ITeamSelectionPolicy`; and
- `AttachPolicy` and a defined policy lifecycle.

Each addition needs an explicit authority, capacity, determinism, lifecycle,
and validation contract before implementation.

## Constraints on remaining work

- Keep team keys opaque under Core's `Scripts/Game/SaltLine/`.
- Keep selection and ranking deterministic and server-authoritative.
- Never reference Mil Slop classes from Salt Line's scripts.
