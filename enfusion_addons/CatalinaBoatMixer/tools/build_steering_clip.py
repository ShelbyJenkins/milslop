"""Author vehicle or player steering clips and optionally export through Enfusion Blender Tools.

    blender --background <collision.blend | pose.blend> --python build_steering_clip.py -- <boat.json> <profiles dir> <project dir> <out.blend> [--player] [--export] [--port 5775]

Vehicle input is the scene from build_collision_scene.py. helm.clip controls wheel rotation;
helm.motor adds outboard rotation. --player uses Bohemia's SampleCar_01_Animations.blend
rig (APL) and helm.player_clip. Both clips use the vehicle steering pose frame mapping.

Unpack EBT-ArmaReforger-Data.zip so export_profiles paths stay under 260 characters.
Export requires the owning add-on open in Workbench with Net API enabled. The script calls
ExportTXAResource after registration because RegisterResource does not rebuild an existing
meta resource. See ../docs/authoring.md.
"""
import json
import math
import os
import pathlib
import sys
import time

import bpy
from mathutils import Quaternion, Vector

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from cbm_resources import owning_addon

FRAMES = 37
REST_FRAME = 18
PROFILE = "820_Vehicle_Steering_Wheel"
MOTOR_PROFILE = "CBM_Vehicle_Steering_Wheel_Motor"
PLAYER_PROFILE = "101_FullBodyABS"
PLAYER_ACTION = "driver_steering_pose"
PLAYER_ARMATURE = "Character"
PLAYER_RIG = "rig"
PLAYER_RIG_TRACK = "Driver Steering Pose"
PLAYER_VEHICLE = "Vehicle"
BONES = ("v_root", "v_body", "v_steering_wheel")
PLATFORMS = ("XBOX_ONE", "XBOX_SERIES", "PS4", "PS5", "HEADLESS")
# Workbench builds a short clip in well under this.
ANM_WAIT_SECONDS = 10.0


class SteeringClip:
    """The vehicle steering clip helm.clip of a boat config describes, in the add-on at addon."""

    def __init__(self, config, addon):
        clip = config["helm"]["clip"]
        self.name = clip["name"]
        self.folder = addon / clip["folder"]
        self.resource = f"{{{clip['guid']}}}{clip['folder']}/{self.name}.anm"
        self.lock = clip["lock_degrees"]
        self.motor = config["helm"].get("motor")
        self.profile = MOTOR_PROFILE if self.motor else PROFILE
        self.bones = BONES + ((self.motor["bone"],) if self.motor else ())

    def key(self, armature):
        """Keys the clip as a new action on armature and returns it."""
        assert self.name not in bpy.data.actions, f"the scene already has an action {self.name}"
        wheel = BONES[-1]
        for frame, degrees in ((0, -self.lock), (REST_FRAME, 0.0), (FRAMES - 1, self.lock)):
            for bone in BONES:
                pose = armature.pose.bones[bone]
                pose.rotation_mode = 'QUATERNION'
                pose.location = (0.0, 0.0, 0.0)
                # A positive turn about the bone's own y, which runs from the hub into the dash, is clockwise seen from behind.
                pose.rotation_quaternion = Quaternion((0.0, 1.0, 0.0), math.radians(degrees)) if bone == wheel else Quaternion()
                pose.keyframe_insert("location", frame=frame, group=bone)
                pose.keyframe_insert("rotation_quaternion", frame=frame, group=bone)
        action = armature.animation_data.action
        action.name = self.name
        from bpy_extras.anim_utils import action_get_channelbag_for_slot

        for curve in action_get_channelbag_for_slot(action, armature.animation_data.action_slot).fcurves:
            for point in curve.keyframe_points:
                point.interpolation = 'BEZIER'
                point.easing = 'AUTO'
                point.handle_left_type = point.handle_right_type = 'AUTO_CLAMPED'
            curve.update()
        assert tuple(action.frame_range) == (0.0, FRAMES - 1.0), f"{self.name} spans frames {tuple(action.frame_range)}"

        turns = []
        for frame in range(FRAMES):
            bpy.context.scene.frame_set(frame)
            for bone in BONES[:-1]:
                basis = armature.pose.bones[bone].matrix_basis
                assert all(abs(basis[i][j] - (i == j)) < 1e-6 for i in range(4) for j in range(4)), f"{bone} leaves its rest at frame {frame}"
            rotation = armature.pose.bones[wheel].matrix_basis.to_quaternion()
            assert abs(rotation.x) < 1e-6 and abs(rotation.z) < 1e-6, f"{wheel} turns off its own axis at frame {frame}"
            turns.append(math.degrees(2.0 * math.atan2(rotation.y, rotation.w)))
        bpy.context.scene.frame_set(REST_FRAME)
        assert abs(turns[0] + self.lock) < 1e-3 and abs(turns[REST_FRAME]) < 1e-6 and abs(turns[-1] - self.lock) < 1e-3
        assert all(a < b for a, b in zip(turns, turns[1:])), f"{wheel} does not turn one way from lock to lock"
        print(f"CLIP {self.name}: {wheel} degrees about its axis by frame {[round(t, 2) for t in turns]}")
        if self.motor:
            self.key_motor(armature, action, turns)
        return action

    def key_motor(self, armature, action, turns):
        """Keys the motor's bone at every frame, turned about its own up axis in proportion to the
        wheel's turns, the wheel's degrees by frame."""
        from bpy_extras.anim_utils import action_get_channelbag_for_slot

        bone = self.motor["bone"]
        lock = self.motor["lock_degrees"]
        expected = [turn * lock / self.lock for turn in turns]
        pose = armature.pose.bones[bone]
        pose.rotation_mode = 'QUATERNION'
        for frame, degrees in enumerate(expected):
            pose.location = (0.0, 0.0, 0.0)
            pose.rotation_quaternion = Quaternion((0.0, 0.0, 1.0), math.radians(degrees))
            pose.keyframe_insert("location", frame=frame, group=bone)
            pose.keyframe_insert("rotation_quaternion", frame=frame, group=bone)
        for curve in action_get_channelbag_for_slot(action, armature.animation_data.action_slot).fcurves:
            if curve.group and curve.group.name == bone:
                for point in curve.keyframe_points:
                    point.interpolation = 'LINEAR'
                curve.update()
        for frame, degrees in enumerate(expected):
            bpy.context.scene.frame_set(frame)
            rotation = pose.matrix_basis.to_quaternion()
            assert abs(rotation.x) < 1e-6 and abs(rotation.y) < 1e-6, f"{bone} turns off the vertical at frame {frame}"
            assert abs(math.degrees(2.0 * math.atan2(rotation.z, rotation.w)) - degrees) < 1e-3, f"{bone} leaves the wheel's step at frame {frame}"
        bpy.context.scene.frame_set(REST_FRAME)
        print(f"CLIP {self.name}: {bone} degrees about the vertical by frame {[round(d, 2) for d in expected]}")

    def write_profile(self, folder):
        """Writes the profile of a clip with a motor into the profiles folder: Bohemia's wheel profile
        with the motor's bone under v_body, rotation only, as the wheel's."""
        text = (pathlib.Path(folder) / f"{PROFILE}.apr").read_text(encoding="utf-8")
        wheel_track = next(line for line in text.splitlines() if line.strip().startswith(f'"{BONES[-1]}"'))
        assert wheel_track.split() == [f'"{BONES[-1]}"', f'"{BONES[1]}"', '"RA"'], f"{PROFILE} has another wheel track: {wheel_track}"
        motor_track = f'   "{self.motor["bone"]}"\t\t "{BONES[1]}"                 "RA"'
        (pathlib.Path(folder) / f"{self.profile}.apr").write_text(text.replace(wheel_track, f"{wheel_track}\n{motor_track}"), encoding="utf-8")

    def set_export(self, action, armature):
        """Gives action the EBT TXA export entry for the clip and the scene its export settings."""
        action.ebt_txa_export.clear()
        entry = action.ebt_txa_export.add()
        entry.export_file = self.name
        entry.export_profile = self.profile
        entry.export_enabled = True
        entry.slot_action = armature.animation_data.action_slot.name_display
        action.ebt_txa_export_visible = True
        scene = bpy.context.scene
        scene.ebt_txa_export_location = str(self.folder) + os.sep
        scene.ebt_txa_armature_primary = armature.name
        scene.ebt_txa_armature_secondary = ""

    def write_meta(self, source_blend):
        """Writes the clip's .anm.meta, which fixes its GUID, unless it exists."""
        meta = self.folder / f"{self.name}.anm.meta"
        if meta.exists():
            return
        lines = ["MetaFileClass {", f' Name "{self.resource}"', " Configurations {", "  TXAResourceClass PC {",
                 f'   SourcePath "{source_blend}"', f'   SourceProfile "{self.profile}"', "  }"]
        for platform in PLATFORMS:
            lines += [f"  TXAResourceClass {platform} : PC {{", "  }"]
        lines += [" }", "}"]
        meta.write_text("\n".join(lines) + "\n", encoding="utf-8")

    def export(self, profiles, armature):
        """Exports the clip keyed on armature through export_txa and ExportTXAResource."""
        from enfusion import workbench
        from EnfusionBlenderTools.core.resource_info import TXAExportParams, TXAResourceInfo
        from EnfusionBlenderTools.ebt.ebt_utils import get_workbench_connection_info

        preferences = bpy.context.preferences.addons["EnfusionBlenderTools"].preferences
        folder = os.path.realpath(bpy.path.abspath(str(profiles)))
        assert pathlib.Path(folder).parts[-2:] == ("anims", "export_profiles"), f"{folder} is not an anims/export_profiles folder"
        if self.profile == MOTOR_PROFILE:
            self.write_profile(folder)
        longest = max(len(str(apr)) for apr in pathlib.Path(folder).glob("*.apr"))
        assert longest < 260, f"{folder} is too deep: a profile's path runs to {longest} characters"
        assert (pathlib.Path(folder) / f"{self.profile}.apr").exists(), f"{folder} has no {self.profile}.apr"
        if not any(os.path.realpath(bpy.path.abspath(entry.profile_folder)) == folder for entry in preferences.profilesfolders):
            preferences.profilesfolders.add().profile_folder = str(profiles)
        # Setting the folder has Workbench load its profiles and lists their names in the scene.
        scene = bpy.context.scene
        scene.ebt_txa_export_profile_folder = folder
        assert self.profile in scene.ebt_txa_export_profiles, f"Workbench loaded no {self.profile} from {folder}"

        # export_txa sends Workbench the sampled frames; the same request goes on to ExportTXAResource.
        sent = []
        call = workbench.call_function

        def recording_call(connection, function, params):
            if function == "AnimExportTrackExport":
                sent.append(params)
            return call(connection, function, params)

        # export_txa gives the active object back the last action it restores to the armature, and fails
        # on an active object without animation data, so the armature is made the active object.
        for obj in bpy.context.selected_objects:
            obj.select_set(False)
        armature.select_set(True)
        bpy.context.view_layer.objects.active = armature
        workbench.call_function = recording_call
        try:
            result = bpy.ops.ebt.export_txa('EXEC_DEFAULT')
        finally:
            workbench.call_function = call
        assert result == {'FINISHED'} and len(sent) == 1, f"export_txa returned {result} after {len(sent)} track exports"
        track = sent[0]
        assert track["Profile"] == self.profile and track["NumKeyframes"] == FRAMES
        # Paths go as export_txa sends them, the profiles folder with forward slashes as EBT loads it.
        built = TXAResourceInfo.export_to_workbench(get_workbench_connection_info(), TXAExportParams(
            profiles_directory=folder.replace("\\", "/"), source_file=track["SourceFile"],
            target_file=track["TargetFile"], profile=track["Profile"],
            number_of_channels=track["NumChannels"], number_of_key_frames=track["NumKeyframes"], fps=track["Fps"],
            key_data=track["KeyData"], diff_data=track["DiffData"] or []))
        assert built.has_succeded(), f"ExportTXAResource: {built.message}"
        anm = self.folder / f"{self.name}.anm"
        txa = pathlib.Path(track["TargetFile"])
        deadline = time.monotonic() + ANM_WAIT_SECONDS
        while not (anm.exists() and anm.stat().st_mtime >= txa.stat().st_mtime) and time.monotonic() < deadline:
            time.sleep(0.5)
        meta = (self.folder / f"{self.name}.anm.meta").read_text(encoding="utf-8")
        assert f'Name "{self.resource}"' in meta, f"Workbench gave {self.name}.anm another GUID"
        print(f"EXPORT {txa} {txa.stat().st_size} bytes; {anm} {anm.stat().st_size if anm.exists() else 'NOT BUILT'}")


class PlayerSteeringClip(SteeringClip):
    """The captain's steering clip helm.player_clip of a boat config describes, in the add-on at addon. Its
    pose is authored elsewhere on Bohemia's sample rig, so it is only exported, never keyed here."""

    def __init__(self, config, addon):
        clip = config["helm"]["player_clip"]
        self.name = clip["name"]
        self.folder = addon / clip["folder"]
        self.resource = f"{{{clip['guid']}}}{clip['folder']}/{self.name}.anm"
        self.profile = PLAYER_PROFILE

    def set_export(self, action, armature):
        """Gives action the clip's TXA export entry and the scene its export settings. The entry names no
        action slot: every armature keeps the one the pose was built with."""
        for other in bpy.data.actions:
            other.ebt_txa_export_visible = other == action
        action.ebt_txa_export.clear()
        entry = action.ebt_txa_export.add()
        entry.export_file = self.name
        entry.export_profile = self.profile
        entry.export_enabled = True
        scene = bpy.context.scene
        scene.ebt_txa_export_location = str(self.folder) + os.sep
        scene.ebt_txa_armature_primary = armature.name
        scene.ebt_txa_armature_secondary = PLAYER_RIG


def main():
    args = sys.argv[sys.argv.index("--") + 1:]
    config = json.load(open(args[0], encoding="utf-8"))
    addon = owning_addon(config, args[0])
    assert pathlib.Path(args[2]).resolve() == addon, f"{args[2]} is not {addon}, the add-on the addon key of {args[0]} names"
    profiles, out_blend = args[1], pathlib.Path(args[3])
    export = "--export" in args
    if "--port" in args:
        bpy.context.preferences.addons["EnfusionBlenderTools"].preferences.port = int(args[args.index("--port") + 1])

    if "--player" in args:
        clip = PlayerSteeringClip(config, addon)
        action = bpy.data.actions[PLAYER_ACTION]
        armature, rig = bpy.data.objects[PLAYER_ARMATURE], bpy.data.objects[PLAYER_RIG]
        assert armature.animation_data.action == action and rig.animation_data.action == action, f"{PLAYER_ACTION} does not drive {armature.name} and {rig.name}"
        assert tuple(action.frame_range) == (0.0, FRAMES - 1.0), f"{PLAYER_ACTION} spans frames {tuple(action.frame_range)}"
        assert [track.name for track in rig.animation_data.nla_tracks if not track.mute] == [PLAYER_RIG_TRACK], f"{rig.name} plays other NLA tracks than {PLAYER_RIG_TRACK}"
        assert rig.animation_data.action_blend_type == 'COMBINE' and rig.animation_data.action_influence == 1.0
        # The engine seats the character at the slot pivot; the clip keeps Bohemia's layout, EntityPosition on
        # driver_idle in the vehicle frame of the Vehicle armature, which the sample turns 180 deg about up.
        x, y, z = config["helm"]["driver_idle"]
        seat = bpy.data.objects[PLAYER_VEHICLE].matrix_world @ Vector((x, z, y))
        for frame in range(FRAMES):
            bpy.context.scene.frame_set(frame)
            entity = armature.matrix_world @ armature.pose.bones["EntityPosition"].head
            assert (entity - seat).length < 1e-4, f"EntityPosition is {(entity - seat).length:.4f} m off driver_idle at frame {frame}"
        bpy.context.scene.frame_set(REST_FRAME)
    else:
        armatures = [obj for obj in bpy.data.objects if obj.type == 'ARMATURE']
        assert len(armatures) == 1 and len(bpy.data.armatures) == 1, "the collision scene must hold exactly one armature"
        armature = armatures[0]
        clip = SteeringClip(config, addon)
        assert [bone.name for bone in armature.data.bones] == list(clip.bones), f"{armature.name} has the bones {[b.name for b in armature.data.bones]}"
        action = clip.key(armature)
    clip.set_export(action, armature)
    bpy.ops.wm.save_as_mainfile(filepath=str(out_blend))
    if not export:
        return
    clip.folder.mkdir(parents=True, exist_ok=True)
    clip.write_meta(out_blend.name)
    clip.export(profiles, armature)


if __name__ == "__main__":
    main()
