# Vanilla Validation

[Design](README.md) | [Validation rule](../../../../../../docs/development/validation.md)

## AL-OBS-MAP-VANILLA

1. **The mission loads on the intended terrain.** The current Mil Slop
   Everon assembly loads the Vanilla arena and its required scenario
   services. Run the nonvisual startup gate and require the Vanilla
   activation and initialization diagnostics.

2. **Navmesh supports central contact.** The authored routes produce normal
   central engagement rather than a spawn-area deadlock. Correlate
   authoritative movement, target, kill, and replacement diagnostics from a
   runtime session.

3. **Shared-zone spawn placement is usable.** Round-start and replacement
   placement stays inside the shared play zone. Require the VoroDeploy
   placement diagnostics and the matching arena activation records.

4. **Fighting occurs in town rather than at spawn.** The active approaches
   produce central combat without operator intervention. Require the population
   and combat diagnostics, and watch it happen.

## AL-RV-001 — RainbowVeil presentation

The rendered combat footprint, boundary, and presentation. A reviewer watches
these; a build, entity inspection, or log does not substitute.

## AL-RV-002 — RainbowVeil bleed

The shared boundary drives the required authoritative torso bleed behavior.
Require the RainbowVeil and damage diagnostics from the active Vanilla arena.
