# Dedicated ocean investigation scripts

These are the recorder, Windows/Linux runners and analyzer used for the dedicated
ocean investigation, retained for reuse.

Host details belong in ignored `tools/ocean-hosts.local.json`; the first Linux or
remote Windows run creates it from the blank example and stops for configuration.
Use absolute Linux paths and a reachable game address/UDP port. The workstation
needs retail Windows client/server installations, Rust, Python with NumPy and
Matplotlib, tar and OpenSSH. The Linux host needs the same retail server build and
the shell utilities used by `ns-ocean-server.sh`.

For a remote Windows dedicated server, use `Run-NS_DedicatedOceanRemoteWindows.cmd`.
Copy `WindowsHost` (user@IPv4) and `WindowsHostFingerprint` (SHA256) from the
server's setup output in Remote Desktop. Set `WindowsServerDirectory` to the
installation folder. The launcher uses the workstation's default OpenSSH key
and requires the same server executable as the local Windows installation.
Use an idle host with UDP 2001 free. The helper allows the SSH peer on that
port for the trial, stops the server and removes its firewall rule on exit.
The launcher retrieves the server profile before deleting the remote run.

All three launchers take no arguments. Trial settings remain on
`Prefabs/NS_EveronSeaPlayground.et` in Workbench. The saved State 7 screen uses two
real clients, original floats, an AI swimmer, Montique and Adelaide; the component
stays disabled during ordinary use. Normal ocean defaults remain State 1.

Each run retains profiles, logs and CSV captures under
`%LOCALAPPDATA%/Mil Slop/ocean-trials`. The analyzer writes `analysis.json`,
`water-comparison.png` and, for matching paired runs, `comparison.json`. Recorded
motion is entity placement at named hooks, not separate native physics-body poses.
Capture completion is not a gameplay-usability verdict.

## State 7 wave agreement

Two Windows clients joined each dedicated server simultaneously. Each comparison
covered about 299 seconds of settled `GetOceanHeight` readings at 64 fixed points.
Values are mean probe correlation and mean probe RMS height difference at the
same server timestamp, before fitting a time offset.

| Dedicated server | Reforger | Client 1 | Client 2 |
| --- | --- | --- | --- |
| Linux, 2026-11-05 | 1.9.0.37 | 0.212 / 3.44 m | 0.218 / 3.43 m |
| Local Windows, i5-13600K, 2026-12-20 | 1.9.0.42 | 0.9983 / 0.153 m | 0.9983 / 0.155 m |
| Windows Server 2025, Ryzen 9 7950X, QEMU, 4 vCPUs, 2026-12-20 | 1.9.0.42 | 0.9983 / 0.149 m | 0.9983 / 0.149 m |

Both Windows runs used the same server executable (Steam build 26634883),
add-ons and Intel client PC. Shifting client timestamps by −100 ms reduced RMS
to about 3 cm locally and 2.5 cm on the VM. Probe 42 had one isolated spike on
the local server and one on the first client during the VM run. The VM showed
no sustained wave mismatch. These CPU queries do not establish rendered surface
agreement or whether Linux changed in 1.9.0.42.
