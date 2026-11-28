"""Offline regressions; synthetic masks are measurement fixtures, not game evidence."""
import contextlib
import io
import json
from pathlib import Path
import sys
import tempfile
import unittest

from PIL import Image, ImageDraw

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import validate_foam as foam

LIMITS = json.loads(foam.DEFAULT_LIMITS.read_text())


def trail():
    # 20 x 110 m, 10 px/m. Hull 10 m, desired mat 11.5 m.
    # Fine perforations occupy 20% of the mat, leaving most water visible.
    image = Image.new("L", (200, 1100))
    pixels = image.load()
    for y in range(1050):
        for x in range(43, 158):
            if (x + y) % 5 == 0:
                pixels[x, y] = 255
    return image


def measure(image):
    return foam.measure_mask(image, 20, 110, 10, 100, LIMITS)


def result(checks, name):
    return next(c["status"] for c in checks if c["check"] == name)


def write_log(path, rows, complete=True):
    lines = ["SCRIPT : CBM_FOAM_BEGIN boat=CBM_Boat"]
    for row in rows:
        fields = []
        for key, value in row.items():
            if isinstance(value, tuple):
                value = "<" + ",".join(str(n) for n in value) + ">"
            fields.append(f"{key}={value}")
        lines.append("12:00:00.000 SCRIPT : CBM_FOAM " + " ".join(fields))
    if complete:
        lines.append("SCRIPT : CBM_FOAM_END complete=1")
    path.write_text("\n".join(lines))


def telemetry():
    rows = []
    for i in range(560):
        t = i * 0.25
        phase = "ahead" if t < 50 else "astern" if t < 100 else "disabled"
        speed = foam.KNOT * (20 if phase == "ahead" else -5)
        enabled = phase != "disabled"
        rows.append(dict(t=t, phase=phase, target_kn=20 if phase == "ahead" else 5, speed=speed,
                         wet=1, enabled=int(enabled), count=100 if enabled else 0,
                         capacity=4096, birth=10 if enabled else 0, requested=10 if enabled else 0,
                         life=10, width=11.5, beam=10, source_error=0, pos=(0, 0, speed * t),
                         source=(0, 0, speed * t), length=15, mass=5000))
    return rows


class CoverageTests(unittest.TestCase):
    def test_perforated_light_trail_passes(self):
        metrics, checks, _, _ = measure(trail())
        self.assertEqual(foam.status(checks), "pass")
        self.assertEqual(metrics["visible_distance_m"], 105)
        self.assertAlmostEqual(metrics["mean_foam_coverage"], 0.2, places=2)

    def test_empty_cross_trail_break_fails(self):
        image = trail()
        ImageDraw.Draw(image).rectangle((0, 400, 199, 449), fill=0)
        metrics, checks, _, _ = measure(image)
        self.assertEqual(metrics["longest_gap_m"], 5)
        self.assertEqual(result(checks, "longest_gap"), "fail")
        self.assertEqual(result(checks, "visible_distance"), "fail")

    def test_one_metre_hole_is_allowed(self):
        image = trail()
        ImageDraw.Draw(image).rectangle((0, 400, 199, 409), fill=0)
        self.assertEqual(foam.status(measure(image)[1]), "pass")

    def test_disconnected_distant_speck_does_not_establish_length(self):
        image = trail()
        draw = ImageDraw.Draw(image)
        draw.rectangle((0, 650, 199, 1099), fill=0)
        draw.rectangle((45, 1040, 155, 1049), fill=255)
        metrics, checks, _, _ = measure(image)
        self.assertEqual(metrics["visible_distance_m"], 65)
        self.assertEqual(result(checks, "visible_distance"), "fail")

    def test_thin_centre_line_cannot_pass_width_or_lanes(self):
        image = trail()
        draw = ImageDraw.Draw(image)
        draw.rectangle((0, 0, 95, 1099), fill=0)
        draw.rectangle((105, 0, 199, 1099), fill=0)
        checks = measure(image)[1]
        self.assertEqual(result(checks, "lateral_coverage"), "fail")
        self.assertEqual(result(checks, "visible_width"), "fail")

    def test_solid_white_mat_fails(self):
        image = trail()
        ImageDraw.Draw(image).rectangle((43, 0, 157, 1049), fill=255)
        self.assertEqual(result(measure(image)[1], "light_foam"), "fail")

    def test_fractional_last_strip_does_not_round_up_to_required_distance(self):
        image = trail()
        ImageDraw.Draw(image).rectangle((0, 991, 199, 1099), fill=0)
        metrics, checks, _, _ = measure(image)
        self.assertEqual(metrics["visible_distance_m"], 99.1)
        self.assertEqual(result(checks, "visible_distance"), "fail")

    def test_detached_source_fails(self):
        image = trail()
        ImageDraw.Draw(image).rectangle((0, 0, 199, 29), fill=0)
        self.assertEqual(result(measure(image)[1], "hull_connection"), "fail")

    def test_empty_image_fails(self):
        self.assertEqual(foam.status(measure(Image.new("L", (200, 1100)))[1]), "fail")

    def test_frame_too_short_is_invalid_not_a_pass(self):
        with self.assertRaises(ValueError):
            foam.measure_mask(trail(), 20, 80, 10, 100, LIMITS)


class TelemetryTests(unittest.TestCase):
    def analyze(self, rows=None):
        return foam.analyze_telemetry(telemetry() if rows is None else rows, True, LIMITS)

    def test_water_run_passes_mechanics_but_dry_remains_unverified(self):
        report = self.analyze()
        self.assertEqual(report["status"], "unverified")
        self.assertEqual(result(report["checks"], "ahead_population"), "pass")
        self.assertEqual(result(report["checks"], "astern_target_speed"), "pass")
        self.assertAlmostEqual(report["phases"]["ahead"]["required_visible_distance_m"], 100)
        self.assertAlmostEqual(report["phases"]["astern"]["required_visible_distance_m"], 25)

    def test_native_starvation_detected_despite_correct_rate(self):
        rows = telemetry()
        for row in rows:
            row["count"] = 10
        self.assertEqual(result(self.analyze(rows)["checks"], "ahead_population"), "fail")

    def test_wrong_source_and_width_fail(self):
        rows = telemetry()
        for row in rows:
            row["source_error"] = 3
            row["width"] = 8
        checks = self.analyze(rows)["checks"]
        self.assertEqual(result(checks, "source_at_authored_edge"), "fail")
        self.assertEqual(result(checks, "emitter_width"), "fail")

    def test_rate_clipping_fails(self):
        rows = telemetry()
        for row in rows:
            row["requested"] = 20
        self.assertEqual(result(self.analyze(rows)["checks"], "birth_rate_applied"), "fail")

    def test_short_lifetime_fails(self):
        rows = telemetry()
        for row in rows:
            row["life"] = 5
        self.assertEqual(result(self.analyze(rows)["checks"], "minimum_lifetime"), "fail")

    def test_unattainable_speed_is_not_silently_accepted(self):
        rows = telemetry()
        for row in rows:
            row["target_kn"] = 40
        self.assertEqual(result(self.analyze(rows)["checks"], "ahead_target_speed"), "fail")

    def test_missing_warmup_is_unverified(self):
        report = self.analyze(telemetry()[:20])
        self.assertEqual(result(report["checks"], "ahead_steady_window"), "unverified")

    def test_missing_samples_fail(self):
        rows = telemetry()
        del rows[130:150]
        self.assertEqual(result(self.analyze(rows)["checks"], "sampling_continuity"), "fail")


class InputTests(unittest.TestCase):
    def test_missing_visual_never_passes_full_suite(self):
        with tempfile.TemporaryDirectory() as directory, contextlib.redirect_stdout(io.StringIO()):
            code = foam.main(["--out", directory])
            self.assertEqual(code, 2)
            self.assertEqual(json.loads((Path(directory) / "report.json").read_text())["status"], "unverified")

    def test_bad_calibration_limits_rejected(self):
        limits = dict(LIMITS, strip_m=0)
        with self.assertRaises(ValueError):
            foam.validate_limits(limits)

    def test_malformed_log_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "script.log"
            path.write_text("CBM_FOAM t=1 phase=ahead speed=nan\n")
            with self.assertRaises(ValueError):
                foam.read_telemetry(path)

    def test_native_log_format_round_trip(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "script.log"
            write_log(path, telemetry())
            rows, complete = foam.read_telemetry(path)
            self.assertTrue(complete)
            self.assertEqual(len(rows), 560)
            self.assertEqual(rows[0]["pos"], telemetry()[0]["pos"])
            self.assertEqual(result(foam.analyze_telemetry(rows, complete, LIMITS)["checks"], "ahead_population"), "pass")

    def visual_manifest(self, directory, frames=3, masks=True):
        entries = []
        for phase in ("ahead", "astern"):
            for i in range(frames):
                name = f"{phase}_{i}.png"
                trail().save(directory / name)
                frame = dict(phase=phase, time_s=i, speed_kn=20, steady_seconds=30,
                             width_m=20, length_m=110, beam_m=10,
                             calibration="top_down_water_plane", origin="hull_edge_top_center")
                if masks:
                    frame.update(mask=name, foam_only_mask=True)
                else:
                    frame.update(on=name, off="off.png", matched_state=True)
                entries.append(frame)
        Image.new("RGB", (200, 1100)).save(directory / "off.png")
        path = directory / "visual.json"
        path.write_text(json.dumps(dict(schema=1, frames=entries)))
        return path

    def test_visual_requires_approved_thresholds(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            manifest = self.visual_manifest(path)
            report = foam.analyze_visual(manifest, LIMITS, path)
            self.assertEqual(report["status"], "unverified")
            self.assertTrue(all(f["status"] == "pass" for f in report["frames"]))
            approved = dict(LIMITS, appearance_limits_approved=True)
            self.assertEqual(foam.analyze_visual(manifest, approved, path)["status"], "pass")

    def test_single_frame_cannot_pass_temporal_check(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            manifest = self.visual_manifest(path, frames=1)
            report = foam.analyze_visual(manifest, dict(LIMITS, appearance_limits_approved=True), path)
            self.assertEqual(result(report["checks"], "ahead_temporal_evidence"), "unverified")

    def test_matched_pairs_supported_and_background_contamination_fails(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory)
            manifest = self.visual_manifest(path, masks=False)
            report = foam.analyze_visual(manifest, dict(LIMITS, appearance_limits_approved=True), path)
            self.assertEqual(report["status"], "pass")
            image = trail()
            ImageDraw.Draw(image).rectangle((0, 0, 20, 1099), fill=255)
            image.save(path / "ahead_0.png")
            report = foam.analyze_visual(manifest, LIMITS, path)
            self.assertEqual(report["status"], "fail")

    def test_full_cli_pass_and_mismatched_frame_failure(self):
        with tempfile.TemporaryDirectory() as directory, contextlib.redirect_stdout(io.StringIO()):
            path = Path(directory)
            manifest_path = self.visual_manifest(path)
            manifest = json.loads(manifest_path.read_text())
            for frame in manifest["frames"]:
                frame["time_s"] += 40 if frame["phase"] == "ahead" else 90
                frame["speed_kn"] = 20 if frame["phase"] == "ahead" else 5
            manifest_path.write_text(json.dumps(manifest))
            write_log(path / "script.log", telemetry())
            dry = telemetry()[:24]
            for row in dry:
                row.update(wet=0, count=0, birth=0, requested=0)
            write_log(path / "dry.log", dry, complete=False)
            (path / "limits.json").write_text(json.dumps(dict(LIMITS, appearance_limits_approved=True)))
            args = ["--log", str(path / "script.log"), "--dry-log", str(path / "dry.log"),
                    "--visual", str(manifest_path), "--limits", str(path / "limits.json"), "--out", str(path / "report")]
            self.assertEqual(foam.main(args), 0)
            report = json.loads((path / "report/report.json").read_text())
            self.assertEqual(report["status"], "pass")
            self.assertEqual(len(list((path / "report").glob("*_coverage.png"))), 6)
            manifest["frames"][0]["speed_kn"] = 10
            manifest_path.write_text(json.dumps(manifest))
            self.assertEqual(foam.main(args), 1)


if __name__ == "__main__":
    unittest.main()
