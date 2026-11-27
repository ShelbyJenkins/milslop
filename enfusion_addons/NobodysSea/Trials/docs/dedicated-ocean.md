# Dedicated ocean investigation scripts

These are the recorder, Windows/Linux runners and analyzer used for the dedicated
ocean investigation, retained for reuse.

Machine paths and host details belong in ignored `tools/ocean-hosts.local.json`;
the first launcher run creates it from the blank example and stops for configuration.
Use absolute Linux paths and a reachable game address/UDP port. The workstation
needs retail Windows client/server installations, Python with NumPy and Matplotlib,
tar and OpenSSH. The Linux host needs the same retail server build and the shell
utilities used by `ns-ocean-server.sh`.

The Windows and Linux `.cmd` launchers take no arguments. Trial settings remain on
`Prefabs/NS_EveronSeaPlayground.et` in Workbench. The saved State 7 screen uses two
real clients, original floats, an AI swimmer, Montique and Adelaide; the component
stays disabled during ordinary use. Normal ocean defaults remain State 1.

Each run retains profiles, logs and CSV captures under
`%LOCALAPPDATA%/MilSlop/ocean-trials`. The analyzer writes `analysis.json`,
`water-comparison.png` and, for matching paired runs, `comparison.json`. Recorded
motion is entity placement at named hooks, not separate native physics-body poses.
Capture completion is not a gameplay-usability verdict.
