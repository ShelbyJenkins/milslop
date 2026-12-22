# Vehicle corrections

Checks that a car a client drives is not corrected over and over while a
closed wall's field pushes it. Run it with `tools/Run-VehicleCorrections.cmd`.
To put the server on your SSH alias `linux-test`, run
`Run-VehicleCorrections-Linux.cmd`. The runner
starts a dedicated server, then this PC's game through a relay that delays
every packet by the test component's **Relay Delay Ms** in each direction.

The server seats the player in a stock S105 and plays two cases; the driver's
machine counts the native corrections it receives. The server
moves the car to each case's start, and that move must arrive as a
correction, which shows the count works. After 3 s to settle:

- **PARKED**: the car stands with its nose 2.5 m from the east wall, inside the
  field. No correction may follow.
- **DRIVE**: the car rolls into the east wall at about 18 mph and turns away. No
  correction may follow from entering the field until it leaves, and none over
  **Exit Limit** in the **Exit Seconds** after.

**Wall X** and **Field X** must match the zone: the polygon's east edge plus
Outer Bounds, and that minus Gravity Start Distance. Watch
`RV_VEHICLE_CORRECTIONS` in either log; the runner prints the cases and its
verdict and writes `summary.txt` beside both peers' logs.
