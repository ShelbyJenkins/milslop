"""Draft the real_ship section of a Catalina Boat Mixer boat's config from the real vessel's
particulars.

    python estimate_real_ship.py <Boat> [--knots 20] [--out <draft.json>]

Reads the particulars section of tools/boats/<Boat>.json and the NATO sea states and IMO
manoeuvring ceilings of seakeeping_reference.json beside this script. Prints the draft as JSON,
or writes it to a new --out file. It never writes the boat config, so a curated real_ship
survives; stderr compares the draft band by band with any real_ship the config has. The model
entry, the game hull's keel and deck heights, stays the author's.

Every band's source names its formula and inputs. The formulas estimate a large displacement
monohull; one used outside the range of ships it was drawn from is left out and named under
flags rather than extrapolated, and a band with none left is left out. --knots is the trials
component's m_fManoeuvreKnots, the speed the coast, crash stop and turn start at.

Heave and pitch in waves are the closed-form frequency responses of Jensen, Mansour and Olsen
(2004) over a Bretschneider spectrum. Beam-sea heave is their response reduced for waves short
against the beam and draught, and beam-sea roll is a one-degree-of-freedom oscillator with the
draft's own roll period and damping bands. Standard library only.
"""

import argparse
import json
import math
import sys
from pathlib import Path

from cbm_trials_model import GRAVITY, KNOT

WATER_DENSITY = 1.025
FOOT = 0.3048
PROPULSION_TYPES = ("pods", "shafts", "waterjets")
STABILISER_TYPES = ("bilge_keels", "fins")
#: Everon's own sea is state 3 and the ocean simulation stops growing in state 6; state 2
#: covers a calmer terrain.
TRIAL_SEA_STATES = (2, 3, 4, 5, 6)
HEAVE_ADDED_MASS = (0.8, 1.2)
PITCH_GYRADIUS = 0.25
WATERPLANE_GYRADIUS = (0.26, 1 / math.sqrt(12))
JMO_ZETA_SPREAD = (0.75, 1.5)
ROLL_ZETA_BILGE_KEELS = (0.05, 0.10)
ROLL_ZETA_BARE_HULL = (0.02, 0.05)
PROPULSIVE_EFFICIENCY = (0.6, 0.7)
SURGE_ADDED_MASS = 1.05
#: Crash-stop track reach in ship lengths: pods from Nowicki, TransNav 8(3) 2014; shafts twice
#: that, as Nowicki's masters and pilots put a podded crash stop at about half a conventional one.
CRASH_STOP_LENGTHS = {"pods": (2.4, 5.0), "shafts": (4.8, 10.0)}
TURN_HEEL_OVERSHOOT = (2.0, 2.5)
#: Ranges of the ships each formula was drawn from.
IS_CODE_MAX_BEAM_DRAUGHT = 6.5
IS_CODE_KG_RATIO = (-0.3, 0.5)
IS_CODE_MAX_PERIOD = 20.0
JMO_MAX_PITCH_FROUDE = 0.2
DISPLACEMENT_MAX_FROUDE = 0.4
LYSTER_KNIGHTS_LENGTH = (55.0, 350.0)
LYSTER_KNIGHTS_BLOCK = (0.56, 0.88)
LYSTER_KNIGHTS_LENGTH_BEAM = (5.56, 9.1)
FREQUENCY_COUNT = 6000
FREQUENCY_STEP = (3.0 - 0.05) / (FREQUENCY_COUNT - 1)
FREQUENCIES = [0.05 + index * FREQUENCY_STEP for index in range(FREQUENCY_COUNT)]


def band(entry):
    """(low, high) from a particulars entry whose value is a number or a [low, high] pair."""
    value = entry["value"]
    low, high = value if isinstance(value, list) else (value, value)
    assert low <= high, f"band {value} runs backwards"
    return float(low), float(high)


def rounded(value):
    return round(value) if abs(value) >= 100 else float(f"{value:.3g}")


def rounded_band(low, high):
    return [rounded(low), rounded(high)]


def bretschneider(frequency, significant_height, peak_period):
    peak = 2 * math.pi / peak_period
    return 5 / 16 * significant_height ** 2 * peak ** 4 / frequency ** 5 * math.exp(-1.25 * (peak / frequency) ** 4)


def spectrum(significant_height, peak_period):
    values = [bretschneider(frequency, significant_height, peak_period) for frequency in FREQUENCIES]
    variance = sum(values) * FREQUENCY_STEP
    assert abs(variance / (significant_height ** 2 / 16) - 1) < 0.02, f"frequency grid misses the spectrum at {peak_period} s"
    return values


def spectral_rms(responses, values):
    return math.sqrt(sum(response * response * value for response, value in zip(responses, values)) * FREQUENCY_STEP)


class Hull:
    """The real vessel from its particulars, and the estimates made from them; each returns its
    real_ship entries less bands no formula holds for and flags each formula left out."""

    def __init__(self, particulars, reference, knots):
        self.length = band(particulars["lpp_m"])[0]
        self.beam = band(particulars["waterline_beam_m"])[0]
        self.draught = band(particulars["draught_m"])[0]
        self.displacement = band(particulars["displacement_t"])[0]
        self.max_speed = band(particulars["max_speed_kn"])
        self.service_speed = band(particulars["service_speed_kn"])[0]
        self.power_kw = band(particulars["propulsion_power_kw"])[0]
        self.propulsion = particulars["propulsion"]["value"]
        self.stabilisers = particulars["stabilisers"]["value"]
        self.deck_height = band(particulars["deck_height_m"])[0]
        self.deck_half_beam = band(particulars["deck_half_beam_m"])[0]
        assert self.propulsion in PROPULSION_TYPES, f"propulsion {self.propulsion} is not one of {PROPULSION_TYPES}"
        assert all(kind in STABILISER_TYPES for kind in self.stabilisers), f"stabilisers {self.stabilisers} not in {STABILISER_TYPES}"
        if "gm_m" in particulars:
            self.gm = band(particulars["gm_m"])
            self.gm_source = f"GM {self.gm[0]:g} to {self.gm[1]:g} m"
        else:
            self.gm = (0.05 * self.beam, 0.08 * self.beam)
            self.gm_source = f"GM {self.gm[0]:.2f} to {self.gm[1]:.2f} m, 5 to 8 percent of the beam (USNA EN400)"
        self.kg = band(particulars["kg_m"]) if "kg_m" in particulars else None
        self.knots = knots
        self.reference = reference
        self.block = self.displacement / (WATER_DENSITY * self.length * self.beam * self.draught)
        assert 0.3 < self.block < 1, f"block coefficient {self.block:.3f}: the particulars disagree"
        schneekluth = (1 + 2 * self.block) / 3
        self.waterplane = (schneekluth, min(1.0, schneekluth + 0.1))
        self.flags = []

    def froude(self, knots):
        return knots * KNOT / math.sqrt(GRAVITY * self.length)

    def flag(self, key, reason):
        self.flags.append(f"{key}: {reason}")

    def hydrostatics(self):
        low, high = self.draught * 0.98, self.draught * 1.02
        tonnes_per_cm = [WATER_DENSITY * coefficient * self.length * self.beam / 100 for coefficient in self.waterplane]
        heel = [math.degrees(math.atan(self.deck_half_beam / (self.displacement * gm))) for gm in reversed(self.gm)]
        return {
            "displacement_t": {"value": rounded(self.displacement), "source": "Particulars."},
            "draught_m": {"value": rounded_band(low, high), "source": f"Particulars: {self.draught:g} m, pass band plus or minus 2 percent."},
            "freeboard_m": {
                "value": rounded_band(self.deck_height - high, self.deck_height - low),
                "source": f"Estimated: deck height above the keel, {self.deck_height:g} m, less the draught band.",
            },
            "sag_cm_per_t": {
                "value": rounded_band(1 / tonnes_per_cm[1], 1 / tonnes_per_cm[0]),
                "source": f"Estimated: 1 / TPC, TPC = rho Cwp L B / 100 = {tonnes_per_cm[0]:.1f} to {tonnes_per_cm[1]:.1f} t/cm with Cb {self.block:.3f}, "
                          f"Cwp {self.waterplane[0]:.3f} to {self.waterplane[1]:.3f} (Schneekluth (1 + 2 Cb) / 3, and 0.1 more for a wide transom), "
                          f"L {self.length:g} m, B {self.beam:g} m.",
            },
            "heel_deg_per_t_at_deck_edge": {
                "value": rounded_band(*heel),
                "source": f"Estimated: tan(heel) = w y / (displacement GM) for 1 t at the deck edge, y {self.deck_half_beam:g} m, "
                          f"displacement {self.displacement:g} t, {self.gm_source}.",
            },
        }

    def heave_period_band(self, waterplane):
        return [2 * math.pi * math.sqrt((1 + added) * self.block * self.draught / (coefficient * GRAVITY))
                for added in HEAVE_ADDED_MASS for coefficient in waterplane]

    def jmo_zeta(self):
        """Damping ratio at heave resonance in the Jensen, Mansour and Olsen box model: the
        box's beam is B Cb and its resonance wavenumber 1 / (2 d)."""
        box_beam = self.beam * self.block
        wavenumber = 1 / (2 * self.draught)
        amplitude = 2 * math.sin(0.5 * wavenumber * box_beam) * math.exp(-wavenumber * self.draught)
        return amplitude ** 2 / (2 * wavenumber * box_beam)

    def heave(self):
        periods = self.heave_period_band(self.waterplane)
        box = 2 * math.pi * math.sqrt(2 * self.draught / GRAVITY)
        zeta = self.jmo_zeta()
        return {
            "period_s": rounded_band(min(periods + [box]), max(periods + [box])),
            "zeta": rounded_band(zeta * JMO_ZETA_SPREAD[0], zeta * JMO_ZETA_SPREAD[1]),
            "source": f"Estimated: T = 2 pi sqrt((1 + a33/m) Cb d / (Cwp g)) with Cb {self.block:.3f}, Cwp {self.waterplane[0]:.3f} to "
                      f"{self.waterplane[1]:.3f} and a33/m 0.8 to 1.2 gives {min(periods):.2f} to {max(periods):.2f} s; the Jensen, Mansour and "
                      f"Olsen (2004) box 2 pi sqrt(2 d / g) gives {box:.2f} s. Damping 0.75 to 1.5 times their {zeta:.3f} of critical at "
                      f"resonance, A^2 / (2 k B Cb).",
        }

    def pitch(self):
        middle = sum(self.waterplane) / 2
        heave = self.heave_period_band((middle,))
        gyradius = [min(heave) * PITCH_GYRADIUS / WATERPLANE_GYRADIUS[1], max(heave) * PITCH_GYRADIUS / WATERPLANE_GYRADIUS[0]]
        dnv = 1.8 * math.sqrt(self.length / GRAVITY)
        sandia = 2.44 + 0.032 * self.length - 0.000036 * self.length ** 2
        periods = gyradius + [dnv, sandia]
        zeta = self.jmo_zeta()
        return {
            "period_s": rounded_band(min(periods), max(periods)),
            "zeta": rounded_band(zeta * JMO_ZETA_SPREAD[0], zeta * JMO_ZETA_SPREAD[1]),
            "source": f"Estimated: T_heave k_yy / k_wp with k_yy 0.25 L (ITTC), k_wp 0.26 L to L / sqrt(12) and T_heave at Cwp {middle:.2f} gives "
                      f"{gyradius[0]:.2f} to {gyradius[1]:.2f} s; the DNV rule 1.8 sqrt(L / g) gives {dnv:.2f} s; Sandia SAND2008-1020's fit "
                      f"2.44 + 0.032 L - 0.000036 L^2 gives {sandia:.2f} s. Damping as heave, which shares the Jensen, Mansour and Olsen response.",
        }

    def roll(self):
        coefficients = [("DNV, kr 0.39 B", 0.39), ("Grin, IMDC 2024", 0.40)]
        is_code = 0.373 + 0.023 * self.beam / self.draught - 0.043 * self.length / 100
        is_code_periods = [2 * is_code * self.beam / math.sqrt(gm) for gm in self.gm]
        reasons = []
        if self.beam / self.draught >= IS_CODE_MAX_BEAM_DRAUGHT:
            reasons.append(f"B/d under {IS_CODE_MAX_BEAM_DRAUGHT:g}, this hull's is {self.beam / self.draught:.2f}")
        if max(is_code_periods) >= IS_CODE_MAX_PERIOD:
            reasons.append(f"roll periods under {IS_CODE_MAX_PERIOD:g} s, this hull's reach {max(is_code_periods):.1f} s")
        if self.kg is not None:
            ratio = [kg / self.draught - 1 for kg in self.kg]
            if ratio[0] < IS_CODE_KG_RATIO[0] or ratio[1] > IS_CODE_KG_RATIO[1]:
                reasons.append(f"KG/d - 1 between {IS_CODE_KG_RATIO[0]:g} and {IS_CODE_KG_RATIO[1]:g}, this hull's is {ratio[0]:.2f} to {ratio[1]:.2f}")
        if reasons:
            self.flag("roll.period_s", "the IMO IS Code roll coefficient is left out; its ships have " + " and ".join(reasons) + " (MSIS43 2.3.5)")
        else:
            coefficients.append(("IMO IS Code, 0.373 + 0.023 B/d - 0.043 L/100 with L for the waterline length", is_code))
        periods = [2 * coefficient * self.beam / math.sqrt(gm) for _, coefficient in coefficients for gm in self.gm]
        bilge_keels = "bilge_keels" in self.stabilisers
        zeta = ROLL_ZETA_BILGE_KEELS if bilge_keels else ROLL_ZETA_BARE_HULL
        damping = ("with bilge keels (Jiang et al. 2020 via JOET: 9 percent for a Panamax with them, 3.3 percent without)" if bilge_keels
                   else "for a bare hull (Jiang et al. 2020 via JOET; ShipCalculators: 2 to 5 percent)")
        fins = " Fins act only underway and are left out." if "fins" in self.stabilisers else ""
        named = [f"{coefficient:.3f} ({name})" for name, coefficient in coefficients]
        named = ", ".join(named[:-1]) + " and " + named[-1]
        return {
            "period_s": rounded_band(min(periods), max(periods)),
            "zeta": list(zeta),
            "source": f"Estimated: T = 2 C B / sqrt(GM) with B {self.beam:g} m, {self.gm_source} and C {named}. Damping {zeta[0]:g} to "
                      f"{zeta[1]:g} of critical for the ship stopped {damping}.{fins}",
        }

    def jmo_response(self, frequency, knots, heading_deg):
        """Heave in m and pitch in rad per metre of wave amplitude, Jensen, Mansour and Olsen
        (2004) equations for a homogeneously loaded box of beam B Cb."""
        box_beam = self.beam * self.block
        wavenumber = frequency ** 2 / GRAVITY
        heading = math.radians(heading_deg)
        alpha = 1 - self.froude(knots) * math.sqrt(wavenumber * self.length) * math.cos(heading)
        effective = abs(wavenumber * math.cos(heading))
        amplitude = 2 * math.sin(0.5 * wavenumber * box_beam * alpha ** 2) * math.exp(-wavenumber * self.draught * alpha ** 2)
        restoring = math.sqrt((1 - wavenumber * self.draught) ** 2 + (amplitude ** 2 / (wavenumber * box_beam * alpha ** 3)) ** 2)
        smith = math.exp(-effective * self.draught)
        half_length = effective * self.length / 2
        if half_length > 1e-6:
            heave_factor = math.sin(half_length) / half_length
            pitch_factor = 24 / ((effective * self.length) ** 2 * self.length) * (math.sin(half_length) - half_length * math.cos(half_length))
        else:
            heave_factor, pitch_factor = 1.0, effective
        dynamic = 1 / math.sqrt((1 - 2 * wavenumber * self.draught * alpha ** 2) ** 2 + (amplitude ** 2 / (wavenumber * box_beam * alpha ** 2)) ** 2)
        return dynamic * smith * restoring * heave_factor, dynamic * smith * restoring * pitch_factor

    def sea_states(self, roll):
        states = {entry["state"]: entry for entry in self.reference["sea_states"]["states"]}
        for entry in states.values():
            assert entry["hs_m"] == [None if feet is None else round(feet * FOOT, 2) for feet in entry["hs_ft"]], f"sea state {entry['label']} hs_m"
        head_speeds = [0.0, self.service_speed]
        pitch_speeds = head_speeds
        if self.froude(self.service_speed) > JMO_MAX_PITCH_FROUDE:
            pitch_speeds = [0.0]
            self.flag("sea_states head pitch", f"the service speed's Froude number {self.froude(self.service_speed):.2f} is over {JMO_MAX_PITCH_FROUDE:g}, "
                                               "where the Jensen, Mansour and Olsen pitch is too large; the band is at rest only")
        head = {knots: [self.jmo_response(frequency, knots, 180.0) for frequency in FREQUENCIES] for knots in head_speeds}
        assert abs(head[0.0][0][0] - 1) < 0.01, "a long wave must lift the hull by its own height"
        beam = [self.jmo_response(frequency, 0.0, 90.0)[0] for frequency in FREQUENCIES]
        wavenumbers = [frequency ** 2 / GRAVITY for frequency in FREQUENCIES]
        half_beams = [k * self.beam / 2 for k in wavenumbers]
        heave_reduction = [math.exp(-k * self.draught) * math.sin(x) / x for k, x in zip(wavenumbers, half_beams)]
        roll_reduction = [3 * (math.sin(x) - x * math.cos(x)) / x ** 3 * math.exp(-k * self.draught) for k, x in zip(wavenumbers, half_beams)]
        assert all(abs(value) <= 1 for value in heave_reduction + roll_reduction)
        roll_periods = [roll["period_s"][0] + (roll["period_s"][1] - roll["period_s"][0]) * step / 10 for step in range(11)]
        output = []
        for number in TRIAL_SEA_STATES:
            state = states[number]
            height = state["hs_mean_m"]
            periods = (state["modal_period_most_probable_s"], state["modal_period_s"][1])
            spectra = [spectrum(height, period) for period in periods]
            heave_sig = [2 * spectral_rms([value[0] for value in head[knots]], values) for knots in head_speeds for values in spectra]
            pitch_sig = [2 * math.degrees(spectral_rms([value[1] for value in head[knots]], values)) for knots in pitch_speeds for values in spectra]
            reduced = [2 * spectral_rms([value * factor for value, factor in zip(beam, heave_reduction)], values) for values in spectra]
            unreduced = [2 * spectral_rms(beam, values) for values in spectra]
            roll_rms = []
            for period in roll_periods:
                natural = 2 * math.pi / period
                for zeta in roll["zeta"]:
                    response = [k / math.sqrt((1 - (frequency / natural) ** 2) ** 2 + (2 * zeta * frequency / natural) ** 2)
                                for k, frequency in zip(wavenumbers, FREQUENCIES)]
                    roll_rms.append(math.degrees(spectral_rms([value * factor for value, factor in zip(response, roll_reduction)], spectra[0])))
                    roll_rms.append(math.degrees(spectral_rms(response, spectra[0])))
            output.append({
                "state": number,
                "hs_m": state["hs_band_m"],
                "head": {"heave_sig_m": rounded_band(min(heave_sig), max(heave_sig)), "pitch_sig_deg": rounded_band(min(pitch_sig), max(pitch_sig))},
                "beam": {"heave_sig_m": rounded_band(min(reduced), max(max(reduced), min(max(unreduced), height / 2))),
                         "roll_rms_deg": rounded_band(min(roll_rms), max(roll_rms))},
            })
        speeds = " and ".join(f"{knots:g} kn" for knots in head_speeds)
        return {
            "note": f"Estimated for this hull with a Bretschneider spectrum at each NATO sea state's mean significant wave height and at its most "
                    f"probable modal period and the top of its period range, and the Jensen, Mansour and Olsen (2004) heave and pitch responses in "
                    f"head seas at {speeds}. Beam-sea heave runs between their response reduced by exp(-kd) sin(kB/2) / (kB/2) and the unreduced "
                    f"one held to half the wave height. Beam-sea roll, at the modal period only, is a one-degree-of-freedom oscillator with this "
                    f"draft's roll period {roll['period_s'][0]:g} to {roll['period_s'][1]:g} s and damping {roll['zeta'][0]:g} to {roll['zeta'][1]:g}, "
                    f"from the response reduced by 3 (sin x - x cos x) / x^3 exp(-kd), x = kB/2, up to the unreduced one. Heave and pitch are "
                    f"significant single amplitudes, twice the RMS; roll is RMS. Head seas are waves within 30 degrees of the bow or stern, beam "
                    f"seas within 30 degrees of abeam.",
            "source": f"{self.reference['sea_states']['source']}, {self.reference['sea_states']['url']}; Jensen, Mansour and Olsen, Ocean "
                      f"Engineering 31 (2004).",
            "states": output,
        }

    def manoeuvring(self):
        imo = self.reference["msc_137"]
        start = self.knots * KNOT
        entries = {
            "note": f"Calm water, full load, estimated for this hull. The coast, crash stop and turn start at {self.knots:g} kn. Astern speed and "
                    f"rotation on the spot have no estimate; take them from published data.",
            "max_speed_kn": {"value": list(self.max_speed), "source": "Particulars."},
        }
        top_speeds = [knots * KNOT for knots in self.max_speed]
        if self.froude(self.max_speed[1]) > DISPLACEMENT_MAX_FROUDE:
            self.flag("manoeuvring acceleration and coast", f"the Froude number at full speed, {self.froude(self.max_speed[1]):.2f}, is over "
                                                            f"{DISPLACEMENT_MAX_FROUDE:g}, the hull speed, past which drag is not quadratic in speed")
        else:
            mass = SURGE_ADDED_MASS * self.displacement * 1000
            cases = [(top, efficiency) for top in top_speeds for efficiency in PROPULSIVE_EFFICIENCY]
            constants = [mass * top ** 2 / (efficiency * self.power_kw * 1000) for top, efficiency in cases]
            rise = math.atanh(0.9)
            model = (f"constant thrust eta P / Vmax against drag k V^2 balanced at Vmax, tau = 1.05 m Vmax^2 / (eta P) with 5 percent surge "
                     f"added mass, P {self.power_kw:g} kW, eta 0.6 to 0.7 and Vmax {self.max_speed[0]:g} to {self.max_speed[1]:g} kn")
            times = [tau * rise for tau in constants]
            distances = [tau * top * math.log(math.cosh(rise)) for tau, (top, _) in zip(constants, cases)]
            entries["time_to_90_percent_s"] = {"value": rounded_band(min(times), max(times)), "source": f"Estimated: t = tau atanh(0.9), {model}."}
            entries["distance_to_90_percent_m"] = {"value": rounded_band(min(distances), max(distances)),
                                                   "source": f"Estimated: x = tau Vmax ln cosh(atanh 0.9), {model}."}
            if self.knots > self.max_speed[1]:
                self.flag("manoeuvring.coast_20_to_10_kn_s", f"--knots {self.knots:g} is over the maximum speed")
            else:
                coasts = [mass * top ** 3 / (efficiency * self.power_kw * 1000 * start) for top, efficiency in cases]
                entries["coast_20_to_10_kn_s"] = {"value": rounded_band(min(coasts), max(coasts)),
                                                  "source": f"Estimated: from {self.knots:g} kn to half with the thrust off, t = 1.05 m / (k V0), "
                                                            f"k = eta P / Vmax^3, {model}."}
        if self.knots > self.max_speed[1]:
            self.flag("manoeuvring crash stop and turn", f"--knots {self.knots:g} is over the maximum speed")
            return entries
        if self.length < imo["min_length_m"]:
            self.flag("manoeuvring crash stop and turn", f"the ship is shorter than the {imo['min_length_m']} m that IMO MSC.137(76) and the ABS "
                                                         "turning ratings, and the podded crash stops, are drawn from")
            return entries
        if self.propulsion not in CRASH_STOP_LENGTHS:
            self.flag("manoeuvring crash stop", f"no crash-stop track reach is on record for {self.propulsion}")
        else:
            lengths = CRASH_STOP_LENGTHS[self.propulsion]
            ceiling = imo["stopping_track_reach_max_lengths"]
            reach = [min(length, ceiling) * self.length for length in lengths]
            basis = ("pods, from 2.4 L, Elation's trial with the pods deflected, to 5 L, above the 2.7 L of Nowicki's model with the pods "
                     "turned 180 degrees and its 4.4 L with the propellers reversed (TransNav 8(3) 2014, from 12 kn)" if self.propulsion == "pods"
                     else "propellers reversed, twice the podded 2.4 to 5 L, since masters and pilots put a podded crash stop at about half a "
                          "conventional one (Nowicki, TransNav 8(3) 2014)")
            entries["crash_stop_distance_m"] = {"value": rounded_band(*reach),
                                                "source": f"Estimated: {basis}, L {self.length:g} m, under the IMO MSC.137(76) ceiling of {ceiling} L."}
            entries["crash_stop_time_s"] = {"value": rounded_band(*(2 * distance / start for distance in reach)),
                                            "source": f"Estimated: t = 2 d / V0 at constant deceleration from {self.knots:g} kn."}
        weight = 1.62e-6 * self.displacement
        ratios = [min(4.26 - weight, imo["tactical_diameter_max_lengths"]), 2.16 - weight]
        entries["tactical_diameter_m"] = {
            "value": rounded_band(ratios[1] * self.length, ratios[0] * self.length),
            "source": f"Estimated: ABS Guide for Vessel Maneuverability eq. 2.2, ratings 4 to 2 of sea-trial statistics, (2.16 to 4.26 - 1.62e-6 "
                      f"displacement) L with displacement {self.displacement:g} t and L {self.length:g} m, under the IMO MSC.137(76) ceiling of "
                      f"{imo['tactical_diameter_max_lengths']} L.",
        }
        outside = []
        for name, value, (low, high) in (("L", self.length, LYSTER_KNIGHTS_LENGTH), ("Cb", self.block, LYSTER_KNIGHTS_BLOCK),
                                         ("L/B", self.length / self.beam, LYSTER_KNIGHTS_LENGTH_BEAM)):
            if not low <= value <= high:
                outside.append(f"{name} {low:g} to {high:g}, this hull's is {value:.3g}")
        if outside:
            self.flag("manoeuvring turn rate and speed", "Lyster and Knights' ships have " + " and ".join(outside) + " (ABS guide appendix 4 table 1)")
        else:
            steady = [(ratio - 0.424 * self.knots / math.sqrt(self.length) - 0.675) / 0.910 for ratio in ratios]
            speed_ratios = [0.074 * ratio + 0.149 for ratio in ratios]
            if min(steady) <= 0:
                self.flag("manoeuvring turn rate", "the tactical diameter is too small for Lyster and Knights' steady diameter at this speed")
            else:
                rates = [math.degrees(fraction * start / (diameter * self.length / 2)) for fraction, diameter in zip(speed_ratios, steady)]
                entries["turn_rate_deg_s"] = {
                    "value": rounded_band(min(rates), max(rates)),
                    "source": f"Estimated: r = VT / (STD / 2) at full helm from {self.knots:g} kn over the tactical-diameter band, STD / L = "
                              f"(TD / L - 0.424 Vs / sqrt(L) - 0.675) / 0.910 and VT / Vs from Lyster and Knights (1979, ABS guide eq. A4.2 and "
                              f"A4.5), which come from single-screw merchant ships.",
                }
            entries["turn_speed_ratio"] = {
                "value": rounded_band(min(speed_ratios), max(speed_ratios)),
                "source": "Estimated: VT / Vs = 0.074 TD / L + 0.149 over the tactical-diameter band (Lyster and Knights 1979, ABS guide eq. A4.5), "
                          "from single-screw merchant ships.",
            }
        if self.kg is None:
            self.flag("manoeuvring turn heel", "the IMO IS Code heel in a turn needs kg_m in the particulars")
        else:
            heel = [math.degrees(math.atan(0.2 * start ** 2 * (kg - self.draught / 2) / (self.length * GRAVITY * gm)))
                    for kg, gm in ((self.kg[0], self.gm[1]), (self.kg[1], self.gm[0]))]
            entries["turn_heel_steady_deg"] = {
                "value": rounded_band(*heel),
                "source": f"Estimated: IMO IS Code 3.1.2, tan(heel) = 0.2 V0^2 (KG - d/2) / (L g GM) at {self.knots:g} kn with KG {self.kg[0]:g} to "
                          f"{self.kg[1]:g} m, {self.gm_source} and L for the waterline length.",
            }
            entries["turn_heel_initial_deg"] = {
                "value": rounded_band(heel[0] * TURN_HEEL_OVERSHOOT[0], heel[1] * TURN_HEEL_OVERSHOOT[1]),
                "source": "Estimated: the first swing reaches 2 to 2.5 times the steady heel (Hinz et al., ISSW 2022).",
            }
        return entries

    def real_ship(self, name):
        draft = {"ship": name, **self.hydrostatics(), "heave": self.heave(), "roll": self.roll(), "pitch": self.pitch()}
        return {**draft, "sea_states": self.sea_states(draft["roll"]), "manoeuvring": self.manoeuvring(), "flags": self.flags}


def compared(draft, curated, path=""):
    """(path, draft, curated, largest relative difference of either end) for every number or
    band the draft and the curated section both hold; sea states pair by their number."""
    if isinstance(draft, dict) and isinstance(curated, dict):
        return [row for key in draft if key in curated and key not in ("source", "note", "ship", "flags", "state")
                for row in compared(draft[key], curated[key], f"{path}.{key}".lstrip("."))]
    if isinstance(draft, list) and draft and isinstance(draft[0], dict):
        by_state = {entry["state"]: entry for entry in curated}
        return [row for entry in draft if entry["state"] in by_state
                for row in compared(entry, by_state[entry["state"]], f"{path}[{entry['state']}]")]
    ours, theirs = (value if isinstance(value, list) else [value] for value in (draft, curated))
    if len(ours) != len(theirs) or not all(isinstance(value, (int, float)) for value in ours + theirs):
        return []
    difference = max(abs(mine - other) / abs(other) if other else abs(mine) for mine, other in zip(ours, theirs))
    return [(path, draft, curated, difference)]


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("boat", help="the boat's config name, tools/boats/<Boat>.json")
    parser.add_argument("--knots", type=float, default=20.0, help="speed the coast, crash stop and turn start at (default 20)")
    parser.add_argument("--out", type=Path, help="new file to write the draft to instead of stdout")
    arguments = parser.parse_args()
    tools = Path(__file__).resolve().parent
    config_path = tools / "boats" / f"{arguments.boat}.json"
    config = json.loads(config_path.read_text(encoding="utf-8"))
    if "particulars" not in config:
        raise SystemExit(f"{config_path} has no particulars section")
    reference = json.loads((tools / "seakeeping_reference.json").read_text(encoding="utf-8"))
    hull = Hull(config["particulars"], reference, arguments.knots)
    draft = hull.real_ship(config.get("boat", arguments.boat))
    if "real_ship" in config:
        print(f"Draft against the real_ship of {config_path.name}, largest difference of either end:", file=sys.stderr)
        for path, mine, theirs, difference in compared(draft, config["real_ship"]):
            print(f"  {'*' if difference > 0.05 else ' '} {path}: {mine} against {theirs}, {100 * difference:.1f} percent", file=sys.stderr)
    for flag in hull.flags:
        print(f"flag {flag}", file=sys.stderr)
    text = json.dumps(draft, indent=2) + "\n"
    if arguments.out is None:
        sys.stdout.write(text)
        return
    try:
        with arguments.out.open("x", encoding="utf-8", newline="\n") as handle:
            handle.write(text)
    except FileExistsError:
        raise SystemExit(f"{arguments.out} exists; the draft never replaces a file")


if __name__ == "__main__":
    main()
