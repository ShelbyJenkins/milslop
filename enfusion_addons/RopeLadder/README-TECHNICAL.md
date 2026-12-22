# Rope Ladder

Place `Prefabs/RL_RopeLadder.et` and draw its polyline with the World Editor's
vector tool. The ladder hangs along the polyline and redraws as the points move.

- The **first point is the top**, where the ropes are made fast. Steps hang
  every 0.32 m below it, the engine's climbing stride, so the ladder's length
  rounds down to a whole step.
- Local **+Z faces the climber**; turn the entity so +Z points away from the
  wall or hull.
- A climber **follows the bends**. An engine ladder is straight, so each
  straight stretch of the polyline is its own ladder, and a climber is moved
  onto the next one as it passes a bend.
- **Within about a metre of a bend** the climber keeps going the way it was
  heading, at climbing pace: it does not stop, turn back, sprint or slide
  there. The engine drops a climber that changes ladder during a slide or
  soon after standing still, so a slide ends above a bend and resumes below.
- A bend **within 3.84 m of the top or 0.96 m of the bottom** is drawn but
  not climbed; the stretch runs straight past it. The engine takes a climber
  who joins a ladder near its top for one stepping on from above, and one
  setting off from the bottom has not climbed long enough to change ladder.
- Keep each stretch within about 25 degrees of upright. The engine did not
  mount one leaning 31 degrees, and the editor warns about any that lean more.

The editor stores the stretches and the two prompts on the entity as part of
each change to the ladder, so save the world or prefab afterwards. The prompts
sit at the top point and 2 m up from the bottom, so a swimmer at the surface
reaches the bottom one on a ladder hanging 3.5 m deep. Their radius and facing
are set on the Actions Manager component. The bottom one reaches 2.5 m so a
swimmer can catch a passing ship's ladder. A wider one would offer climbs from
more than about 3 m out, which the engine drops.

For a ship or other moving body, add the ladder inside its prefab as a child
entity. It then spawns, moves and is deleted with its parent. A ladder changed
inside a world keeps its new stretches in that world only. The ladder has no
collision, damage or motion of its own.

`Worlds/RL_RopeLadderDemo/RL_RopeLadderDemo.ent` hangs a straight ladder and a bowed modern one from
a container stack.

The steps, chocks and seizings follow a ship's pilot ladder: hardwood steps on
two manila ropes a side. The model draws in sections of 16, 4 and 1 steps,
created on each client; dedicated servers create none. Tick **Modern** on a
ladder for black synthetic ropes and grey steps. Both looks tint the base
game's shared textures.

## Release checks

Climb both demo ladders up and down. Check each bend, the two prompts, and
the top and bottom dismounts. On a hosted ship, approach from the water,
climb while the ship moves, and confirm a second client sees the climber
remain aligned with the ladder.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Rope Ladder |
| Preview Image | [rope-ladder-pair.jpg](docs/art/workshop/rope-ladder-pair.jpg) |
| Screenshots | [docs/art/workshop/screenshots/](docs/art/workshop/screenshots/) |
| Summary | Draw climbable straight or bent rope ladders for structures and ships in Workbench. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | ladder climbing ships props workbench |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release with polyline ladder authoring, traditional and modern finishes, and support for moving ship prefabs. |
