# Mooring fittings and rope dressing

The rope sandbox uses Physics Moorings' PadEye, VineGrip and cleat assets. Source
attribution is in [Physics Moorings' NOTICE](../../../../PhysicsMoorings/NOTICE.md).

Ground anchors need collision; body-mounted fittings use the host's physics and
need no separate rigid body. Place the model origin at the rope exit so the
visible and force endpoints agree. Derive ground and body-mounted prefabs from
the appropriate bases and use the [restraint authoring guide](../restraint-authoring.md)
to connect them. A hole in an existing object requires actual mesh and collision
changes; a padeye avoids modifying the host.

## Cosmetic rope

A short wrap or knot can be attached to its host as visual dressing, with its
working strand meeting the live rope endpoint. It adds no collision, mass,
friction or restraint. Do not model the entire moving span as a static mesh.
On release, dressing must not leave
a strand visibly connecting separated objects.

## Asset review

Use the asset pipeline for
model preparation and import. The [review script](../../tools/render_review.py)
renders the model's LODs, collision and rope exit. Check scale, orientation,
LODs and attachment origin in Workbench. Review ground collision and ensure
body-mounted fittings follow the host. Check both rope ends under slack and
load, after save/reload, and on host and joining client. Review with an
unoccupied prop while the [loaded-vehicle restraint issue](../validation.md#llg-r03-authority-replication-and-join-in-progress)
remains unresolved.
