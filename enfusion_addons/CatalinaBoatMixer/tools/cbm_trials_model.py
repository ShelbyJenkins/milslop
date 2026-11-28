"""Native buoyancy and propulsion models, fitting, and reference-band scaling.

The report compares trial measurements with these models. Tuning uses the same models
to propose settings. scaled_real_ship() provides Froude-scaled bands to every caller.
Standard library only.
"""

import copy
import itertools
import math

MAX_FIT_ZETA = 5.0
GRAVITY = 9.81
TIME_SLICE = 1 / 60
KNOT = 0.514444
#: Extra immersion depths, metres, for an undeclared native profile. Every caller
#: uses the same interval so the reported restoring work matches the screened work.
NATIVE_PROFILE_DEPTHS = (0.0, 0.25, 0.5, 1.0, 2.0, 4.0, 8.0)
#: Seconds over which accelerations are taken from the speed samples.
ACCELERATION_SPAN = 2.0
#: Fraction of a turn or spin stage, at its end, taken as steady.
STEADY_FRACTION = 0.4
#: Speed in knots the real_ship coast, crash-stop and turn bands start from, as the coast key names.
BAND_START_KNOTS = 20.0
#: Acceleration in m/s2 per unit of ThurstForward or ThurstReverse, and quadratic drag per metre
#: per unit of HydrodynamicScaleLinear z, both independent of mass. Fitted to driving runs of the
#: HMAS Adelaide on a dedicated server at 8 t and 27,500 t, with linear z at 1 and 0.25; the helm
#: component carries the same values.
NATIVE_THRUST_ACCELERATION = 1.0
NATIVE_QUADRATIC_DRAG = 0.00663
#: Seconds of each manoeuvre a calibration fits, and the integration step it simulates them with.
TRACE_SECONDS = 20.0
TRACE_STEP = 0.02
#: Power of the length ratio s a real_ship band goes with under Froude scaling, by the first key
#: ending that fits. The sag per tonne is a load over a waterplane of s^2, and the heel per
#: tonne at the deck edge a lever s over a displacement s^3 times a metacentric height s.
FROUDE_POWERS = (("_deg_per_t_at_deck_edge", -3.0), ("_cm_per_t", -2.0), ("_deg_s", -0.5), ("_deg", 0.0),
                 ("_ratio", 0.0), ("zeta", 0.0), ("_kn", 0.5), ("_s", 0.5), ("_m", 1.0), ("_t", 3.0))


def scaled_real_ship(config):
    """A boat config's real_ship section at the size the boat is built at, and the length ratio
    it was scaled by: visual.scale over real_ship.bands_scale, the scale the bands describe,
    each 1 when absent. Each band goes with its FROUDE_POWERS power of the ratio, and a band
    named for a speed, such as the coast from 20 to 10 kn, holds from that speed scaled too. The
    model entry's heights are the built model's already and the sea states do not scale, so both
    stay. A key with no ending in FROUDE_POWERS exits rather than pass unscaled."""
    real = copy.deepcopy(config["real_ship"])
    ratio = config.get("visual", {}).get("scale", 1.0) / real.get("bands_scale", {}).get("value", 1.0)
    if ratio == 1:
        return real, 1.0

    def scaled(key, value):
        power = next((power for ending, power in FROUDE_POWERS if key.endswith(ending)), None)
        if power is None:
            raise SystemExit(f"real_ship {key} has no Froude scaling; name its unit in cbm_trials_model.FROUDE_POWERS.")
        return [part * ratio ** power for part in value] if isinstance(value, list) else value * ratio ** power

    for key, entry in real.items():
        if key in ("heave", "roll", "pitch"):
            for quantity, value in entry.items():
                if isinstance(value, (int, float, list)):
                    entry[quantity] = scaled(quantity, value)
        elif key == "manoeuvring":
            for name, band in entry.items():
                if isinstance(band, dict) and "value" in band:
                    band["value"] = scaled(name, band["value"])
        elif key not in ("bands_scale", "model", "sea_states") and isinstance(entry, dict) and "value" in entry:
            entry["value"] = scaled(key, entry["value"])
    return real, ratio


def clamp(value, low, high):
    return max(low, min(high, value))


def solve(matrix, vector):
    """Gauss-Jordan elimination with partial pivoting; None when the matrix is singular."""
    size = len(vector)
    a = [row[:] + [vector[index]] for index, row in enumerate(matrix)]
    for column in range(size):
        pivot = max(range(column, size), key=lambda row: abs(a[row][column]))
        if abs(a[pivot][column]) < 1e-12:
            return None
        a[column], a[pivot] = a[pivot], a[column]
        for row in range(size):
            if row != column:
                factor = a[row][column] / a[column][column]
                for index in range(column, size + 1):
                    a[row][index] -= factor * a[column][index]
    return [a[row][size] / a[row][row] for row in range(size)]


def stage_rows(rows, stage, sea=None):
    return [row for row in rows if row["stage"] == stage and (sea is None or int(row["sea"]) == sea)]



def accelerations(rows):
    """(speed ahead, acceleration ahead, throttle) triples, the acceleration taken as the change
    in speed ahead over ACCELERATION_SPAN."""
    samples = []
    for index, row in enumerate(rows):
        later = next((other for other in rows[index + 1:] if other["t_stage"] - row["t_stage"] >= ACCELERATION_SPAN), None)
        if later is None:
            break
        middle = 0.5 * (row["surge"] + later["surge"])
        samples.append((middle, (later["surge"] - row["surge"]) / (later["t_stage"] - row["t_stage"]), row["throttle"]))
    return samples


class NativeBuoyancy:
    """Calm-water predictions from the native buoyancy formula,
    checked against floating docks. Six points sit at the wall centres of the visual bounds,
    scaled about the model origin then offset; the four side points at centre-of-mass height, the
    top and bottom points on its vertical. Total lift is (1 + B) m g split in sixths, each
    weighted by k(depth + DepthOffset, vertical velocity) with size constants s3 and s2 from the
    unscaled bounds. Roll and pitch, from solid-box inertia over the bounds, are only a guide."""

    def __init__(self, ship, params):
        self.mass = ship["mass"]
        self.buoyancy = params["buoyancy"]
        self.depth_offset = params["depth_offset"]
        self.apply_scale = params["apply_distance_scale"]
        self.angular = params["angular"]
        self.linear = params.get("linear", [4.0, 4.0, 4.0])
        self.time_slice = params.get("time_slice", TIME_SLICE)
        if not math.isfinite(self.time_slice) or self.time_slice <= 0:
            raise ValueError("native buoyancy time slice must be positive finite seconds")
        mins, maxs, com = ship["mins"], ship["maxs"], ship["com"]
        scale, offset = params["box_scale"], params["box_offset"]
        for name, values in (("bounds minimum", mins), ("bounds maximum", maxs), ("centre of mass", com),
                             ("box scale", scale), ("box offset", offset), ("linear drag", self.linear),
                             ("angular drag", self.angular)):
            if not isinstance(values, (list, tuple)) or len(values) != 3 or any(
                    not isinstance(value, (int, float)) or not math.isfinite(value) for value in values):
                raise ValueError(f"native {name} needs three finite XYZ values")
        self.box_scale = list(scale)
        self.mins, self.maxs, self.com = list(mins), list(maxs), list(com)
        self.dims = [maxs[axis] - mins[axis] for axis in range(3)]
        self.s3 = clamp(sum(self.dims) / 3, 0.1, 20)
        self.s2 = 1 - clamp((0.5 * math.sqrt(sum(d * d for d in self.dims)) - 1) / 5, 0, 1)
        box_min = [mins[axis] * scale[axis] + offset[axis] for axis in range(3)]
        box_max = [maxs[axis] * scale[axis] + offset[axis] for axis in range(3)]
        self.side_x = [box_min[0] - com[0], box_max[0] - com[0]]
        self.side_z = [box_min[2] - com[2], box_max[2] - com[2]]
        self.vertical = [box_max[1] - com[1], box_min[1] - com[1]]
        self.point_heights = [0.0, 0.0, 0.0, 0.0] + self.vertical

    def force_geometry(self):
        """The six wave samples and the separate positions where native lift acts.

        ApplyDistanceScale changes the force application lever about the centre of
        mass, while BoundingBoxScale changes where the water is sampled. Keeping
        the applied points inside the supplied model bounds limits peak moments;
        remote sample points still need a wave trial. Vertical overreach is reported
        separately because an authored centre of mass can lie just below the keel.
        """
        relative = [[self.side_x[0], 0.0, 0.0], [self.side_x[1], 0.0, 0.0],
                    [0.0, 0.0, self.side_z[0]], [0.0, 0.0, self.side_z[1]],
                    [0.0, self.vertical[0], 0.0], [0.0, self.vertical[1], 0.0]]
        points = []
        for name, lever in zip(("left", "right", "aft", "forward", "top", "bottom"), relative):
            points.append({"name": name,
                           "sample_m": [self.com[axis] + lever[axis] for axis in range(3)],
                           "applied_m": [self.com[axis] + self.apply_scale * lever[axis] for axis in range(3)]})

        def overreach(key):
            return [max(0.0, *(max(self.mins[axis] - point[key][axis],
                                  point[key][axis] - self.maxs[axis]) for point in points))
                    for axis in range(3)]

        applied = overreach("applied_m")
        sampled = overreach("sample_m")
        return {"bounds_m": [self.mins[:], self.maxs[:]], "points": points,
                "sample_overreach_m": sampled, "applied_overreach_m": applied,
                "applied_within_bounds": max(applied) <= 1e-9,
                "sample_within_horizontal_bounds": max(sampled[0], sampled[2]) <= 1e-9,
                "applied_within_horizontal_bounds": max(applied[0], applied[2]) <= 1e-9}

    def force_response(self, com_depth, pitch_deg=0.0, roll_deg=0.0, water_gradient=(0.0, 0.0),
                       velocity_ms=(0.0, 0.0, 0.0), angular_velocity_rad_s=(0.0, 0.0, 0.0)):
        """Native lift and linear drag for a rotated hull on a planar water surface.

        The world axes initially match the model: x right, y up, z forward. Positive
        pitch raises the bow; positive roll raises the right side. Pitch is applied
        before roll. water_gradient is dy/dx, dy/dz about the COM, whose immersion is
        com_depth. Velocities are world vectors. Native k uses the body's global y
        velocity, even though rotation gives each application point a different
        velocity. The latter is used for impulse work, never substituted into k.
        This direct diagnostic uses all six samples; it excludes native angular
        damping, propulsion, hull motion and the dry-to-wet sampling delay. It is not
        a configurable wave simulation. Trial probes measure authored freeboard.
        """
        vectors = (water_gradient, velocity_ms, angular_velocity_rad_s)
        if tuple(map(len, vectors)) != (2, 3, 3) or not all(math.isfinite(v) for v in
                (com_depth, pitch_deg, roll_deg, *water_gradient, *velocity_ms, *angular_velocity_rad_s)):
            raise ValueError("native response needs finite depth/angles and gradient XY, velocity XYZ vectors")
        pitch, roll = math.radians(pitch_deg), math.radians(roll_deg)
        cp, sp, cr, sr = math.cos(pitch), math.sin(pitch), math.cos(roll), math.sin(roll)
        # Columns of Rz(roll) Rx(-pitch).
        axes = ([cr, sr, 0.0], [-sr * cp, cr * cp, -sp], [-sr * sp, cr * sp, cp])

        def rotate(local):
            return [sum(axes[a][b] * local[a] for a in range(3)) for b in range(3)]

        def point_depth(lever):
            return com_depth + water_gradient[0] * lever[0] + water_gradient[1] * lever[2] - lever[1]

        weight = self.mass * GRAVITY
        lift = power = 0.0
        torque = [0.0, 0.0, 0.0]
        points = []
        omega = angular_velocity_rad_s
        for point in self.force_geometry()["points"]:
            sample = rotate([point["sample_m"][a] - self.com[a] for a in range(3)])
            applied = rotate([point["applied_m"][a] - self.com[a] for a in range(3)])
            depth = point_depth(sample)
            force = self.point_force() * self.k(depth, com_depth, velocity_ms[1])
            point_vy = velocity_ms[1] + omega[2] * applied[0] - omega[0] * applied[2]
            lift += force
            torque[0] -= applied[2] * force
            torque[2] += applied[0] * force
            power += force * point_vy
            points.append({"name": point["name"], "depth_m": depth, "lift_weights": force / weight,
                           "sample_world_lever_m": sample, "applied_world_lever_m": applied,
                           "applied_vertical_velocity_ms": point_vy,
                           "lift_power_w_per_kg": force * point_vy / self.mass})
        speed = math.sqrt(sum(v * v for v in velocity_ms))
        submersion = clamp((com_depth + self.depth_offset) / self.s3, 0, 1)
        wet = any(point["depth_m"] > 0 for point in points)
        rate = min(0.5 * submersion * submersion * speed, 100.0) if wet else 0.0
        body_velocity = [sum(axes[a][b] * velocity_ms[b] for b in range(3)) for a in range(3)]
        drag = rotate([-body_velocity[a] * min(self.linear[a] * rate * self.time_slice, 1.0)
                       / self.time_slice for a in range(3)])
        return {"com_depth_m": com_depth, "pitch_deg": pitch_deg, "roll_deg": roll_deg,
                "water_gradient": list(water_gradient), "velocity_ms": list(velocity_ms),
                "angular_velocity_rad_s": list(omega), "points": points,
                "wet_points": sum(point["depth_m"] > 0 for point in points),
                "lift_weights": lift / weight, "acceleration_ms2": lift / self.mass - GRAVITY + drag[1],
                "drag_acceleration_ms2": drag, "torque_nm_per_kg": [v / self.mass for v in torque],
                "lift_power_w_per_kg": power / self.mass,
                "drag_power_w_per_kg": sum(drag[a] * velocity_ms[a] for a in range(3))}

    def k(self, depth, com_depth, vertical_velocity):
        if depth <= 0:
            return 0.0
        wet_depth = depth + self.depth_offset
        com_wet_depth = com_depth + self.depth_offset
        velocity = vertical_velocity + GRAVITY * self.time_slice * (1 + self.buoyancy)
        quadratic = clamp((wet_depth * wet_depth - velocity) / (0.5 * self.s3), 0, 1)
        linear = clamp((wet_depth + com_wet_depth - 0.1 * velocity) / self.s3, 0, 1)
        return (1 - self.s2) * quadratic + self.s2 * linear

    def point_force(self):
        return (1 + self.buoyancy) * self.mass * GRAVITY / 6

    def lift(self, com_depth, vertical_velocity=0.0):
        return self.point_force() * sum(self.k(com_depth - height, com_depth, vertical_velocity) for height in self.point_heights)

    def _depth_breaks(self):
        """Every dry/wet transition and clamp boundary of the native still-water law.

        A negative offset is squared even when depth + offset is negative. Its lift
        can fall as immersion increases; a monotonic bisection cannot find or classify
        its equilibria. These boundaries partition the law into exact polynomials.
        """
        velocity = GRAVITY * self.time_slice * (1 + self.buoyancy)
        breaks = set(self.point_heights)
        for height in self.point_heights:
            for level in (velocity, velocity + 0.5 * self.s3):
                if level >= 0:
                    radius = math.sqrt(level)
                    breaks.update((height - self.depth_offset - radius,
                                   height - self.depth_offset + radius))
            for level in (0.0, self.s3):
                breaks.add(0.5 * (height - 2 * self.depth_offset + 0.1 * velocity + level))
        return sorted(breaks)

    def _lift_polynomial(self, depth):
        """Coefficients a, b, c for lift / weight = a*d*d + b*d + c in depth's interval."""
        velocity = GRAVITY * self.time_slice * (1 + self.buoyancy)
        quadratic_scale = 0.5 * self.s3
        a = b = c = 0.0
        for height in self.point_heights:
            if depth <= height:
                continue
            shift = self.depth_offset - height
            quadratic = ((depth + shift) ** 2 - velocity) / quadratic_scale
            linear = (2 * depth - height + 2 * self.depth_offset - 0.1 * velocity) / self.s3
            if quadratic >= 1:
                c += 1 - self.s2
            elif quadratic > 0:
                share = (1 - self.s2) / quadratic_scale
                a += share
                b += 2 * shift * share
                c += (shift * shift - velocity) * share
            if linear >= 1:
                c += self.s2
            elif linear > 0:
                b += 2 * self.s2 / self.s3
                c += (-height + 2 * self.depth_offset - 0.1 * velocity) * self.s2 / self.s3
        share = (1 + self.buoyancy) / 6
        return a * share, b * share, c * share

    def equilibria(self):
        """Stable continuous calm-water roots, shallowest first.

        A force jump when a dry point enters the water can straddle the weight without
        ever equalling it. That wet/dry chatter has no static draught or linear decay
        period; it is deliberately excluded. Neutral fully saturated flotation has no
        restoring slope and is excluded too.
        """
        if self.buoyancy <= 0 or self.mass <= 0:
            return []
        breaks = self._depth_breaks()
        roots = list(breaks)
        for low, high in zip(breaks, breaks[1:]):
            a, b, c = self._lift_polynomial(0.5 * (low + high))
            c -= 1
            if abs(a) < 1e-14:
                candidates = [-c / b] if abs(b) > 1e-14 else []
            else:
                discriminant = b * b - 4 * a * c
                if discriminant < 0:
                    candidates = []
                else:
                    # Avoid cancellation for a shallow root of a broad interval.
                    q = -0.5 * (b + math.copysign(math.sqrt(discriminant), b))
                    candidates = [q / a, c / q] if q else [-b / (2 * a)]
            roots.extend(root for root in candidates if low < root < high)
        stable = []
        weight = self.mass * GRAVITY
        for depth in sorted(roots):
            epsilon = 1e-5
            before = self.lift(depth - epsilon) / weight
            at = self.lift(depth) / weight
            after = self.lift(depth + epsilon) / weight
            if (abs(at - 1) < 1e-8 and before < 1 and after > 1
                    and abs(after - before) < 1e-3
                    and (not stable or depth - stable[-1] > epsilon)):
                stable.append(depth)
        return stable

    def equilibrium_depth(self):
        roots = self.equilibria()
        return roots[0] if roots else None

    def vertical_drag_coefficient(self, com_depth):
        """Native quadratic vertical drag per metre for a level hull.

        Its acceleration is minus coefficient * total speed * vertical velocity.
        The derivative at rest is zero, so this finite-amplitude drag does not belong
        in the small-amplitude heave damping ratio. Surge increases it in waves.
        """
        submersion = clamp((com_depth + self.depth_offset) / self.s3, 0, 1)
        return 0.5 * self.linear[1] * submersion * submersion if com_depth > min(self.point_heights) else 0.0

    def recovery_acceleration(self, com_depth, vertical_velocity, forward_velocity=0.0):
        """Upward native acceleration, m/s2, at a given calm immersion and level velocity.

        The depth-limited native lift and vertical drag are included, with the drag's
        per-step stop clamp. Wave motion, rotation, rigid-body damping, propulsion
        moments and contacts are outside this screening calculation.
        """
        if not all(math.isfinite(value) for value in (com_depth, vertical_velocity, forward_velocity)):
            raise ValueError("native recovery depth and velocities must be finite")
        speed = math.hypot(vertical_velocity, forward_velocity)
        submersion = clamp((com_depth + self.depth_offset) / self.s3, 0, 1)
        rate = min(0.5 * submersion * submersion * speed, 100.0) if com_depth > min(self.point_heights) else 0.0
        drag = -vertical_velocity * min(self.linear[1] * rate * self.time_slice, 1.0) / self.time_slice
        return self.lift(com_depth, vertical_velocity) / self.mass - GRAVITY + drag

    def response_envelope(self, case):
        """Sample an authored range of attitudes and velocities, independent of sea labels.

        These are instantaneous native force diagnostics, not integrated trajectories.
        Velocity is in world axes: horizontal ahead and vertical rise. Angular rates
        are bow-up/right-side-up degrees per second. Angular acceleration uses the
        same approximate box inertia as the calm model, with wet native damping.
        Propulsion and scripted assistance are deliberately excluded.
        """
        axes = ("extra_depth_m", "pitch_deg", "roll_deg", "gradient_x", "gradient_z",
                "rise_ms", "forward_ms", "pitch_rate_deg_s", "roll_rate_deg_s")
        values = []
        for key in axes:
            value = case.get(key, [0.0])
            value = value if isinstance(value, list) else [value]
            if not value or any(not isinstance(v, (int, float)) or not math.isfinite(v) for v in value):
                raise ValueError(f"response {key} needs finite sample values")
            values.append(value)
        if math.prod(len(v) for v in values) > 10000:
            raise ValueError("one response envelope may sample at most 10000 states")
        depth = self.equilibrium_depth()
        if depth is None:
            raise ValueError("response envelope needs stable flotation")
        result = {}
        dx, dy, dz = self.dims
        for extra, pitch, roll, gx, gz, rise, forward, pitch_rate, roll_rate in itertools.product(*values):
            omega = (-math.radians(pitch_rate), 0, math.radians(roll_rate))
            response = self.force_response(depth + extra, pitch, roll, (gx, gz), (0, rise, forward), omega)
            torque = response["torque_nm_per_kg"]
            # Rotate local damping into world axes, matching force_response's Rz Rx.
            cp, sp = math.cos(math.radians(pitch)), math.sin(math.radians(pitch))
            cr, sr = math.cos(math.radians(roll)), math.sin(math.radians(roll))
            basis = ((cr, sr, 0), (-sr * cp, cr * cp, -sp), (-sr * sp, cr * sp, cp))
            local_omega = [sum(axis[j] * omega[j] for j in range(3)) for axis in basis]
            inertia = ((dy * dy + dz * dz) / 12, (dx * dx + dz * dz) / 12, (dx * dx + dy * dy) / 12)
            local_accel = [sum(axis[j] * torque[j] for j in range(3)) / inertia[i]
                           - (self.angular[i] * local_omega[i] if response["wet_points"] else 0)
                           for i, axis in enumerate(basis)]
            accel = [sum(basis[i][j] * local_accel[i] for i in range(3)) for j in range(3)]
            diagnostics = {"up_acceleration_ms2": response["acceleration_ms2"],
                           "pitch_acceleration_deg_s2": -math.degrees(accel[0]),
                           "roll_acceleration_deg_s2": math.degrees(accel[2]),
                           "lift_power_w_per_kg": response["lift_power_w_per_kg"]}
            for key, value in diagnostics.items():
                result["min_" + key] = min(result.get("min_" + key, math.inf), value)
                result["max_" + key] = max(result.get("max_" + key, -math.inf), value)
        return result

    def reserve_profile(self, extra_depths=NATIVE_PROFILE_DEPTHS,
                        recovery_velocities=(), forward_velocity=0.0):
        """Native restoring lift as calm immersion increases, in multiples of weight.

        This is a calm-water screening diagnostic, not a wave simulation. It exposes
        the usable lift before the top point wets, saturation and any decreasing
        interval that a negative depth offset creates. All depths are below the valid
        static equilibrium; extra_depths must contain nonnegative finite metres.
        Optional recovery_velocities add the level hull's net upward acceleration
        at signed vertical speeds (positive rising), including vertical drag at
        forward_velocity. Exact interval extrema, wet-entry force jumps and the
        restoring work per kilogram expose excessive rebound as well as weak lift.
        """
        extras = sorted(set(extra_depths))
        recovery_velocities = tuple(recovery_velocities)
        if not extras or any(not math.isfinite(extra) or extra < 0 for extra in extras):
            raise ValueError("extra depths must be nonnegative finite metres")
        if any(not math.isfinite(velocity) for velocity in recovery_velocities):
            raise ValueError("recovery velocities must be finite metres per second")
        if not math.isfinite(forward_velocity):
            raise ValueError("forward velocity must be finite metres per second")
        depth = self.equilibrium_depth()
        result = {"max_lift_weights": 1 + self.buoyancy, "equilibria": self.equilibria(), "samples": [],
                  "monotonic": False, "minimum_lift_weights": 0.0, "maximum_lift_weights": 0.0,
                  "maximum_lift_slope_weights_per_m": 0.0, "maximum_wet_entry_jump_weights": 0.0,
                  "restoring_work_j_per_kg": 0.0}
        if depth is None:
            return result
        weight = self.mass * GRAVITY
        result["com_depth"] = depth
        for extra in extras:
            submerged = depth + extra
            factors = [self.k(submerged - height, submerged, 0) for height in self.point_heights]
            sample = {"extra_depth_m": extra, "lift_weights": self.lift(submerged) / weight,
                      "wet_points": sum(submerged > height for height in self.point_heights),
                      "saturated_points": sum(factor >= 1 - 1e-9 for factor in factors),
                      "vertical_drag_coefficient_per_m": self.vertical_drag_coefficient(submerged)}
            sample["wet_point_ceiling_weights"] = (1 + self.buoyancy) * sample["wet_points"] / 6
            if recovery_velocities:
                sample["recovery"] = [{"rise_ms": velocity, "forward_ms": forward_velocity,
                                       "acceleration_ms2": self.recovery_acceleration(submerged, velocity, forward_velocity)}
                                      for velocity in recovery_velocities]
            result["samples"].append(sample)
        end = depth + extras[-1]
        breaks = [depth] + [point for point in self._depth_breaks() if depth < point < end] + [end]
        minimum = 1.0
        maximum = 1.0
        maximum_slope = work = 0.0
        monotonic = True
        for low, high in zip(breaks, breaks[1:]):
            a, b, c = self._lift_polynomial(0.5 * (low + high))
            monotonic &= min(2 * a * low + b, 2 * a * high + b) >= -1e-9
            candidates = [low, high]
            if a != 0 and low < -b / (2 * a) < high:
                candidates.append(-b / (2 * a))
            minimum = min(minimum, *(a * point * point + b * point + c for point in candidates))
            maximum = max(maximum, *(a * point * point + b * point + c for point in candidates))
            maximum_slope = max(maximum_slope, 2 * a * low + b, 2 * a * high + b)
            work += GRAVITY * (a * (high ** 3 - low ** 3) / 3 + b * (high ** 2 - low ** 2) / 2
                              + (c - 1) * (high - low))
        # At a raw dry-point boundary the native force is zero, regardless of offset.
        # Evaluate the exact polynomial limit from the adjacent wet interval.
        jumps = []
        for point in sorted(set(self.point_heights)):
            if depth < point <= end:
                next_break = next((b for b in self._depth_breaks() if b > point), point + 1.0)
                a, b, c = self._lift_polynomial(0.5 * (point + next_break))
                jump = a * point * point + b * point + c - self.lift(point) / weight
                jumps.append({"extra_depth_m": point - depth, "jump_weights": jump})
                maximum = max(maximum, a * point * point + b * point + c)
        result["monotonic"] = monotonic
        result["minimum_lift_weights"] = minimum
        result["maximum_lift_weights"] = maximum
        result["maximum_lift_slope_weights_per_m"] = maximum_slope
        result["wet_entry_jumps"] = jumps
        result["maximum_wet_entry_jump_weights"] = max((entry["jump_weights"] for entry in jumps), default=0.0)
        result["restoring_work_j_per_kg"] = work
        return result

    def summary(self):
        depth = self.equilibrium_depth()
        if depth is None:
            return {}
        step = 1e-4
        stiffness = (self.lift(depth + step) - self.lift(depth - step)) / (2 * step)
        damping = -(self.lift(depth, step) - self.lift(depth, -step)) / (2 * step)
        result = {"com_depth": depth}
        result["heave_drag_quadratic_per_m"] = self.vertical_drag_coefficient(depth)
        if stiffness > 0:
            result["heave_period"] = 2 * math.pi * math.sqrt(self.mass / stiffness)
            result["heave_zeta"] = damping / (2 * math.sqrt(stiffness * self.mass))
            result["sag_cm_per_t"] = 100 * 1000 * GRAVITY / stiffness
        side_slope = (self.k(depth + step, depth, 0) - self.k(depth - step, depth, 0)) / (2 * step)
        top_bottom = sum(self.k(depth - height, depth, 0) * height for height in self.vertical)
        dx, dy, dz = self.dims
        for name, levers, inertia, axis in (("roll", self.side_x, self.mass * (dx * dx + dy * dy) / 12, 2),
                                            ("pitch", self.side_z, self.mass * (dy * dy + dz * dz) / 12, 0)):
            righting = self.point_force() * self.apply_scale * (side_slope * sum(lever * lever for lever in levers) + top_bottom)
            result[name + "_stiffness"] = righting
            if righting > 0 and inertia > 0:
                natural = math.sqrt(righting / inertia)
                result[name + "_period"] = 2 * math.pi / natural
                # The engine applies w -= scale * w * dt once per tick.
                per_tick = 1 - self.angular[axis] * self.time_slice
                result[name + "_zeta"] = MAX_FIT_ZETA if per_tick <= 0 else -math.log(per_tick) / self.time_slice / (2 * natural)
        return result

    @staticmethod
    def angular_scale(period, zeta, time_slice=TIME_SLICE):
        """The HydrodynamicScaleAngular component that damps a roll or pitch of this natural period
        at this damping ratio, the inverse of summary()'s per-tick decay."""
        return (1 - math.exp(-2 * zeta * (2 * math.pi / period) * time_slice)) / time_slice


def native_response_problems(model, settings):
    """General native force envelope, shared by the solver and sweep.

    Each bound is optional and expressed in physical units; no sea code determines
    it. reserve_requirements can bound either side of lift at a stated extra depth.
    recovery_requirements accept signed rise_ms and independent lower/upper
    acceleration limits. With neither bound declared, their earlier zero minimum
    applies. The exact
    level profile covers profile_depths_m (or the reserve depths, then the standard
    profile). A caller still owns draught, inertia/period and propulsion constraints.
    """
    problems = []

    def finite(value, label, minimum=None):
        if not isinstance(value, (int, float)) or not math.isfinite(value) or (minimum is not None and value < minimum):
            raise ValueError(f"{label} must be finite" + (f" and at least {minimum:g}" if minimum is not None else ""))
        return value

    def cap(actual, maximum, label):
        finite(maximum, label, 0)
        if actual > maximum + 1e-6:
            problems.append(f"{label} {actual:.3f} exceeds {maximum:g}")

    def horizontal_cap(actual, maximum, label):
        limits = maximum if isinstance(maximum, (list, tuple)) else [maximum] * 3
        if len(limits) != 3:
            raise ValueError(f"{label} limit needs a scalar or three XYZ values")
        for axis in (0, 2):
            cap(actual[axis], limits[axis], f"{label} {'xyz'[axis]}")

    # Match the editor's native parameter domain before trusting a physical screen.
    # Negative drag or application distance can look safe in a level lift profile.
    finite(model.mass, "native mass")
    finite(model.buoyancy, "native buoyancy")
    finite(model.depth_offset, "native depth offset")
    finite(model.apply_scale, "native application distance")
    if model.mass <= 0 or model.buoyancy <= 0:
        problems.append("native flotation requires positive mass and buoyancy")
    if not 0 <= model.apply_scale <= 5:
        problems.append("native application distance must stay in the editor's 0 to 5 range")
    if min(model.box_scale) <= 0:
        problems.append("native box scales must be positive")
    if any(value < 0 for values in (model.linear, model.angular) for value in values):
        problems.append("native hydrodynamic scales must be nonnegative")
    if min(model.dims) <= 0:
        problems.append("native model bounds must have positive dimensions")
    if problems:
        return problems
    geometry = model.force_geometry()
    # Sampling remote water can dominate pitch response even when ApplyDistanceScale
    # puts the actual impulses inside the hull. A native fit starts with local samples.
    horizontal_cap(geometry["sample_overreach_m"], settings.get("max_sample_horizontal_overreach_m", 0), "sample overreach m")
    horizontal_cap(geometry["applied_overreach_m"], settings.get("max_applied_horizontal_overreach_m", 0), "applied overreach m")
    depth = model.equilibrium_depth()
    if depth is None:
        return problems + ["no continuous stable native equilibrium"]
    requirements = sorted(settings.get("reserve_requirements", []), key=lambda entry: entry["extra_depth_m"])
    depths = [finite(entry["extra_depth_m"], "reserve extra_depth_m", 0) for entry in requirements]
    if len(set(depths)) != len(depths):
        raise ValueError("reserve extra_depth_m values must be distinct")
    for entry in requirements:
        actual = model.lift(depth + entry["extra_depth_m"]) / (model.mass * GRAVITY)
        label = f"lift weights at +{entry['extra_depth_m']:g} m"
        if "lift_weights" in entry:
            minimum = finite(entry["lift_weights"], "reserve lift_weights", 0)
            if actual + 1e-6 < minimum:
                problems.append(f"{label} {actual:.3f} is below {minimum:g}")
        if "max_lift_weights" in entry:
            cap(actual, entry["max_lift_weights"], label)
        if "lift_weights" not in entry and "max_lift_weights" not in entry:
            raise ValueError("a reserve requirement needs lift_weights or max_lift_weights")
        if entry.get("lift_weights", 0) > entry.get("max_lift_weights", math.inf):
            raise ValueError("reserve minimum lift exceeds maximum lift")
    profile_depths = settings.get("profile_depths_m", depths or NATIVE_PROFILE_DEPTHS)
    profile = model.reserve_profile(profile_depths)
    if not profile["monotonic"]:
        problems.append("native lift decreases with immersion")
    for setting, diagnostic in (("max_lift_weights", "max_lift_weights"),
            ("max_profile_lift_weights", "maximum_lift_weights"),
            ("max_lift_slope_weights_per_m", "maximum_lift_slope_weights_per_m"),
            ("max_wet_entry_jump_weights", "maximum_wet_entry_jump_weights"),
            ("max_restoring_work_j_per_kg", "restoring_work_j_per_kg")):
        if setting in settings:
            cap(profile[diagnostic], settings[setting], setting)
    for entry in settings.get("recovery_requirements", []):
        extra = finite(entry["extra_depth_m"], "recovery extra_depth_m", 0)
        rise = finite(entry["rise_ms"], "recovery rise_ms")
        forward = finite(entry.get("forward_ms", 0), "recovery forward_ms")
        minimum = entry.get("min_acceleration_ms2", None if "max_acceleration_ms2" in entry else 0)
        if minimum is not None:
            finite(minimum, "recovery min_acceleration_ms2")
        actual = model.recovery_acceleration(depth + extra, rise, forward)
        label = f"acceleration m/s2 at +{extra:g} m, vertical {rise:g} m/s, ahead {forward:g} m/s"
        if minimum is not None and actual + 1e-6 < minimum:
            problems.append(f"{label} {actual:.3f} is below {minimum:g}")
        if "max_acceleration_ms2" in entry:
            maximum = finite(entry["max_acceleration_ms2"], "recovery max_acceleration_ms2")
            if minimum is not None and maximum < minimum:
                raise ValueError("recovery minimum acceleration exceeds maximum")
            if actual > maximum + 1e-6:
                problems.append(f"{label} {actual:.3f} exceeds {maximum:g}")
    for entry in settings.get("response_requirements", []):
        label = entry.get("name", "attitude response")
        envelope = model.response_envelope(entry)
        limits = entry.get("limits", {})
        if not limits or set(limits) - set(envelope):
            raise ValueError(f"{label}: supply named response envelope limits")
        for key, limit in limits.items():
            finite(limit, f"{label} {key}")
            actual = envelope[key]
            if (key.startswith("max_") and actual > limit + 1e-6) or (key.startswith("min_") and actual < limit - 1e-6):
                problems.append(f"{label}: {key} {actual:.3f} outside {limit:g}")
    return problems


class PropulsionModel:
    """dv/dt = thrust ahead (full ahead) or minus thrust astern (full astern) - k v|v| - c v.
    fit() follows the recorded speeds and signed power of the straight manoeuvres: ahead from
    rest, the coast and the crash stop through its first stop. In waves it is an approximation
    of those traces, not a calm-water calibration."""

    def __init__(self, ahead, astern, quadratic, linear, rms=float("nan")):
        self.ahead, self.astern, self.quadratic, self.linear, self.rms = ahead, astern, quadratic, linear, rms

    @classmethod
    def fit(cls, rows):
        """The model fitted to a boat's sample rows, or None when the straight manoeuvres give
        incomplete speed or power traces. rms is the fitted speed residual in m/s."""
        if any(len(stage_rows(rows, stage)) < 2 for stage in ("AHEAD", "COAST", "CRASH_STOP")):
            return None
        try:
            native = NativePropulsion.calibrate([rows], 1.0, 1.0, 1.0, 0.0, "the recorded driving traces")
        except SystemExit:
            # Raw reporting remains available for incomplete and older captures.
            return None
        return cls(native.ahead, native.astern, native.quadratic, native.linear, native.rms) if native else None

    @classmethod
    def for_targets(cls, top_speed, coast_time, stop_distance, start_speed):
        """The model without linear drag that tops out at top_speed, coasts from start_speed to
        half of it in coast_time and stops from start_speed at full astern in stop_distance."""
        quadratic = 1 / (coast_time * start_speed)
        astern = quadratic * start_speed * start_speed / math.expm1(2 * quadratic * stop_distance)
        return cls(quadratic * top_speed * top_speed, astern, quadratic, 0.0)

    def drag(self, speed):
        return self.quadratic * speed * abs(speed) + self.linear * speed

    def terminal(self, thrust):
        """Speed at which drag equals thrust; 0 when the thrust does not overcome the drag at rest."""
        if thrust <= 0:
            return 0.0
        if self.quadratic > 1e-12:
            return (-self.linear + math.sqrt(self.linear * self.linear + 4 * self.quadratic * thrust)) / (2 * self.quadratic)
        return thrust / self.linear if self.linear > 1e-12 else float("inf")

    def advance(self, speed, thrust, seconds):
        """The distance covered and the speed reached seconds on from speed under thrust, by one
        midpoint step."""
        middle = speed + 0.5 * seconds * (thrust - self.drag(speed))
        return middle * seconds, speed + seconds * (thrust - self.drag(middle))

    def run(self, speed, thrust, until, limit=1800.0, step=0.05):
        """Integrates from speed under thrust until until(time, speed) holds; returns the time,
        the distance and the speed then, or nan past limit seconds. The step in which until starts
        to hold is bisected, so a few-second manoeuvre comes out as exactly as one of minutes."""
        time = distance = 0.0
        if until(time, speed):
            return time, distance, speed
        while time < limit:
            covered, reached = self.advance(speed, thrust, step)
            if until(time + step, reached):
                before, after = 0.0, step
                for _ in range(30):
                    middle = 0.5 * (before + after)
                    if until(time + middle, self.advance(speed, thrust, middle)[1]):
                        after = middle
                    else:
                        before = middle
                covered, reached = self.advance(speed, thrust, after)
                return time + after, distance + covered, reached
            time += step
            distance += covered
            speed = reached
        return float("nan"), float("nan"), speed

    def predictions(self, start_speed):
        top = self.terminal(self.ahead)
        ahead_time, ahead_distance = float("nan"), float("nan")
        if top > 0:
            ahead_time, ahead_distance, _ = self.run(0.0, self.ahead, lambda t, v: v >= 0.9 * top)
        coast_time, _, _ = self.run(start_speed, 0.0, lambda t, v: v <= 0.5 * start_speed)
        stop_time, stop_distance, _ = self.run(start_speed, -self.astern, lambda t, v: v <= 0)
        return {"max_speed_kn": top / KNOT, "time_to_90_percent_s": ahead_time, "distance_to_90_percent_m": ahead_distance,
                "coast_20_to_10_kn_s": coast_time, "crash_stop_distance_m": stop_distance, "crash_stop_time_s": stop_time,
                "astern_speed_kn": self.terminal(self.astern) / KNOT}

    def trace_error(self, thrust, traces):
        """Sum of the squared differences between each trace's recorded speeds and this model's,
        run from its first sample. A third sample value is the signed fraction of full thrust,
        interpolated between samples; two-value samples retain constant thrust. Infinite for
        invalid samples or a model too stiff for the integration step."""
        error = 0.0
        for trace in traces:
            if not trace:
                return math.inf
            time, speed = trace[0][:2]
            share = trace[0][2] if len(trace[0]) > 2 else 1.0
            if not all(math.isfinite(value) for value in (time, speed, share)):
                return math.inf
            for sample in trace[1:]:
                next_time, recorded = sample[:2]
                next_share = sample[2] if len(sample) > 2 else 1.0
                if not all(math.isfinite(value) for value in (next_time, recorded, next_share)) or next_time <= time:
                    return math.inf
                steps = max(1, round((next_time - time) / TRACE_STEP))
                for step in range(steps):
                    middle_share = share + (next_share - share) * (step + 0.5) / steps
                    speed = self.advance(speed, thrust * middle_share, (next_time - time) / steps)[1]
                    if not math.isfinite(speed) or abs(speed) > 1e3:
                        return math.inf
                time, share = next_time, next_share
                error += (speed - recorded) ** 2
        return error


class NativePropulsion:
    """What one unit of a hull's native propulsion settings does: the acceleration each unit of
    ThurstForward and of ThurstReverse gives at any mass, and the drag quadratic and linear in
    speed each unit of HydrodynamicScaleLinear z adds to the rigid body's LinearDamping. The
    drag per unit depends on the hull, a 6 m boat's measuring about ten times the HMAS
    Adelaide's, so calibrate() measures a new hull's from one driving session."""

    def __init__(self, ahead, astern, quadratic, linear, source):
        self.ahead, self.astern, self.quadratic, self.linear, self.source = ahead, astern, quadratic, linear, source

    def model(self, forward, reverse, linear_z, linear_damping):
        """The propulsion model a tune's thrust, drag along the hull and rigid-body damping produce."""
        return PropulsionModel(forward * self.ahead, reverse * self.astern, linear_z * self.quadratic,
                               linear_z * self.linear + linear_damping)

    def solve(self, top_speed, coast_time, stop_distance, start_speed, linear_damping):
        """(ThurstForward, ThurstReverse, HydrodynamicScaleLinear z) that top out at top_speed,
        coast from start_speed to half of it in coast_time and stop from start_speed at full
        astern in stop_distance."""
        def coast(linear_z):
            time = self.model(0, 0, linear_z, linear_damping).run(start_speed, 0.0, lambda t, v: v <= 0.5 * start_speed)[0]
            return math.inf if math.isnan(time) else time

        linear_z = decreasing_root(coast, coast_time)
        forward = self.model(0, 0, linear_z, linear_damping).drag(top_speed) / self.ahead

        def stop(reverse):
            distance = self.model(0, reverse, linear_z, linear_damping).run(start_speed, -reverse * self.astern, lambda t, v: v <= 0)[1]
            return math.inf if math.isnan(distance) else distance

        return forward, decreasing_root(stop, stop_distance), linear_z

    @classmethod
    def calibrate(cls, slots, forward, reverse, linear_z, linear_damping, source):
        """Per-unit values under which the tune a driving session ran (its thrusts, linear z and
        LinearDamping) follows the speeds its ships recorded: drag from the coasts, thrust ahead
        from the runs from rest, thrust astern through the first stop in the crash stops. Later
        sternway has additional astern drag and is outside the stopping model. Powered traces use
        recorded push_share, including engine startup and reversal waits, rather than treating an order
        as immediate full thrust. Each fits whole speed traces simulated from their first sample,
        which holds for a boat too quick for accelerations over ACCELERATION_SPAN. slots holds
        each ship's sample rows; None without a coast. Missing power telemetry requires a fresh
        capture because a settled RPM alone does not establish its fraction of peak power."""
        def traces(stage):
            found = []
            direction = {"AHEAD": 1, "CRASH_STOP": -1, "COAST": 0}[stage]
            for rows in slots:
                rows = stage_rows(rows, stage)
                if len(rows) > 1:
                    start = rows[0]["t_stage"]
                    rows = [row for row in rows if row["t_stage"] - start <= TRACE_SECONDS]
                    trace = []
                    for row in rows:
                        time, speed = row["t_stage"] - start, row["surge"]
                        share = row.get("push_share", math.nan)
                        if not all(math.isfinite(value) for value in (time, speed, share)):
                            raise SystemExit(f"Propulsion calibration requires finite {stage} speed, time and push_share samples; capture current Trials again.")
                        if abs(share) > 1.000001 or (direction and direction * share < 0) or (not direction and abs(share) > 0.000001):
                            raise SystemExit(f"Propulsion calibration found inconsistent {stage} push_share; verify the stage controls and capture again.")
                        if trace and time <= trace[-1][0]:
                            raise SystemExit(f"Propulsion calibration requires increasing {stage} sample times; capture the manoeuvres again.")
                        trace.append((time, speed, share))
                        if stage == "CRASH_STOP" and speed <= 0:
                            break
                    if len(trace) > 1:
                        if direction and not any(direction * sample[2] > 0 for sample in trace):
                            raise SystemExit(f"Propulsion calibration requires recorded thrust during {stage}; capture the powered manoeuvre again.")
                        found.append(trace)
            return found

        coasts = traces("COAST")
        if not coasts:
            return None
        ahead_traces, astern_traces = traces("AHEAD"), traces("CRASH_STOP")
        if not ahead_traces or not astern_traces:
            raise SystemExit("Propulsion calibration requires ahead and crash-stop speed traces with recorded push_share.")
        quadratic, linear = refined_minimum(lambda q, l: PropulsionModel(0, 0, q, l).trace_error(0.0, coasts),
                                            [10 ** (e / 10) for e in range(-50, 11)], [0.0] + [10 ** (e / 10) for e in range(-40, 11)])
        drag = PropulsionModel(0, 0, quadratic, linear)
        thrusts = [10 ** (e / 20) for e in range(-80, 61)]
        ahead = refined_minimum(lambda a, _: drag.trace_error(a, ahead_traces), thrusts, [0.0])[0]
        astern = refined_minimum(lambda a, _: drag.trace_error(a, astern_traces), thrusts, [0.0])[0]
        fitted = cls(ahead / forward, astern / reverse, quadratic / linear_z, max(0.0, linear - linear_damping) / linear_z, source)
        residual = drag.trace_error(0.0, coasts) + drag.trace_error(ahead, ahead_traces) + drag.trace_error(astern, astern_traces)
        fitted.rms = math.sqrt(residual / sum(len(trace) - 1 for trace in coasts + ahead_traces + astern_traces))
        return fitted


ADELAIDE_PROPULSION = NativePropulsion(NATIVE_THRUST_ACCELERATION, NATIVE_THRUST_ACCELERATION, NATIVE_QUADRATIC_DRAG, 0.0,
                                       "the HMAS Adelaide's driving trials")


def decreasing_root(function, target, low=1e-6, high=1e4):
    """The argument, searched between low and high on a log scale, at which a function that falls
    as its argument grows reaches target."""
    for _ in range(100):
        middle = math.sqrt(low * high)
        if function(middle) > target:
            low = middle
        else:
            high = middle
    return math.sqrt(low * high)


def refined_minimum(cost, firsts, seconds):
    """The (first, second) pair minimising cost, from the grid of firsts and seconds, then refined
    three times on finer grids around the best pair; a zero stays zero."""
    best = min(((first, second) for first in firsts for second in seconds), key=lambda pair: cost(*pair))
    for spread in (10 ** 0.05, 10 ** 0.0125, 10 ** 0.003):
        steps = [spread ** step for step in range(-4, 5)]
        best = min(((best[0] * a, best[1] * b) for a in steps for b in (steps if best[1] else [1])), key=lambda pair: cost(*pair))
    return best
