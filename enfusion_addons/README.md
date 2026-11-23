# Enfusion Add-ons

## Published

No verified Workshop releases yet.

## In progress

Add the author's opening to each Workshop description and select licenses for
the six add-ons with a pending choice. Jumping Duckmobile already specifies
the Arma Public License. Apply each draft in Workbench, validate the selected
release revision, and verify the live listing after upload.

### [Arcade Track Props](ArcadeTrackProps/README.md)

- Observe painted variants, loose tires, and ramps in a live race and record
  the [hosted impact, late-join, and reset checks](ArcadeTrackProps/README-TECHNICAL.md#release-checks)
  against the selected revision.
- Use the [Workshop draft](ArcadeTrackProps/README-TECHNICAL.md#workshop-listing).
  Release after Surface Text, with the matching Core and Everon updates.

### [Jumping Duckmobile](JumpingDuckmobile/README.md)

- Complete the [hosted Game Master checks](JumpingDuckmobile/README-TECHNICAL.md#release-checks)
  for placement, driving, boost, jumps, and damage.
- Use the [Workshop draft](JumpingDuckmobile/README-TECHNICAL.md#workshop-listing).

### [Kozan GT 3000 Drift](KozanGT3000Drift/README.md)

- Review the handling targets and complete the
  [hosted driving and Game Master checks](KozanGT3000Drift/README-TECHNICAL.md#release-checks).
- Use the [Workshop draft](KozanGT3000Drift/README-TECHNICAL.md#workshop-listing).
  Release after Lift, Boost, Race.

### [Lift, Boost, Race](LiftBoostRace/README.md)

- Complete the [hosted driving and Game Master checks](LiftBoostRace/README-TECHNICAL.md#release-checks)
  for both Sirocco entries and the kart.
- Use the [Workshop draft](LiftBoostRace/README-TECHNICAL.md#workshop-listing).

### [Rope Ladder](RopeLadder/README.md)

- Verify climbing and dismounting in the demo and on a moving ship using the
  [release checks](RopeLadder/README-TECHNICAL.md#release-checks).
- Use the [Workshop draft](RopeLadder/README-TECHNICAL.md#workshop-listing).

### [Surface Text](SurfaceText/README.md)

- Verify the remaining authoring controls and their results on a connected
  client, then retain the [PC release build](SurfaceText/README-TECHNICAL.md#release-build).
- Use the [Workshop draft](SurfaceText/README-TECHNICAL.md#workshop-listing).

### [VoroDeploy](VoroDeploy/README.md)

- Complete the [standalone release checks](VoroDeploy/docs/validation.md#release-gate),
  including the live authoring and wave-performance checks.
- Use the [Workshop draft](VoroDeploy/README-TECHNICAL.md#workshop-listing).

## Maintaining this index

Keep both sections alphabetical by add-on title. Add new projects under **In
progress** and link each entry to its README. List the remaining work as
concrete tasks and remove each task when it is complete. Keep detailed
validation procedures in the add-on's technical documentation.

Once the intended release is available on the Workshop, move the entry to
**Published** and give it a one-sentence description with its README link.

### Template

```markdown
## Published

- [Add-on name](AddOnFolder/README.md) provides a one-sentence description of
  what the add-on does.

## In progress

### [Add-on name](AddOnFolder/README.md)

- Describe one remaining task.
```
