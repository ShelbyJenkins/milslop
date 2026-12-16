# Montique development

The production prefab is `Prefabs/Vehicles/Boats/Montique/Montique.et`. It inherits Catalina Boat Mixer's shared boat base. The black and navy colorways inherit Montique and set the paint color.

`Missions/Montique_FreeDrive.conf` exposes **Try Montique**. It uses `Worlds/Testing/CBM_Montique_FreeDrive/CBM_Montique_FreeDrive.ent`. The other test worlds cover anchors, handling, flooding, effects and cabin access. The helm integration and sequence regression worlds belong to Catalina Boat Mixer's development project in `../CatalinaBoatMixer/Trials`.

Model sources and export tools live in [tools](tools). See [model authoring](docs/model-authoring.md) for build steps and [asset credits](PROVENANCE.md) for source licenses.

## Release gate

Build `addon/Montique.gproj` for the Workshop. Catalina Boat Mixer's
`tools/Run-MultiplayerValidation.cmd` runs the Montique Helm Hold check, and
`tools/Check-Montique-Sequence.cmd` runs its sequence regressions on Montique.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project Name | Montique |
| Preview Image | [montique-workshop-1920x1080.jpg](docs/art/workshop/montique-workshop-1920x1080.jpg) |
| Screenshots | None |
| Contributors | None |
| Summary | Pilot a 14 m steel fishing boat with a walkable wheelhouse and cabin. Use the depth sounder, searchlights and bow anchor from the dash, or rest in the bunk. |
| Description | [Workshop description](README.md) |
| Category | Vehicles |
| Tags | boat boats ship vehicle water naval fishing interior |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release with the walk-through wheelhouse and cabin, working dash and switches, flooding compartments, and black and navy colorways. |
