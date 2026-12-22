# Shared add-on tools

The `Open-Project-*.cmd` and `Open-World-*.cmd` launchers in each add-on's
`tools` folder are generated. After adding, renaming or removing a project or
world, delete any launcher whose target is gone, then run this from the Mil Slop
repository root:

```powershell
python enfusion_addons/tools/Sync-EnfusionWorldLaunchers.py
```

`--check` reports differences without writing.

If a world needs add-ons its project does not depend on, list their GUIDs under
the world's name in `world-addons/<project>.json`, where `<project>` is the
`.gproj` file name.
