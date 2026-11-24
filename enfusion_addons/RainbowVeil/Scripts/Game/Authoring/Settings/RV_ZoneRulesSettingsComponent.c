[ComponentEditorProps(category: "GameScripted/RainbowVeil/Settings", description: "Zone rules and player effects: bleed, vehicle effects, radio range, vision darkening and chromatic aberration. Vehicle impairment, damage and feedback share one tick, window and strength curve under one master flag. Each feature keeps its own controls and authored overrides.")]
class RV_ZoneRulesSettingsComponentClass : RV_SettingsComponentClass
{
}

class RV_ZoneRulesSettingsComponent : RV_SettingsComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Enable all zone rules and player effects in this component. Individual enable flags and tuning are retained while this is off. Curtains, environmental effects and the logical boundary remain independent.", category: "General")]
	protected bool m_bRulesEnabled;

	[Attribute("50", UIWidgets.EditBox, "Client-local evaluation interval in milliseconds, shared by vision darkening and chromatic aberration. Rules that start together share one local sample per interval.", "16 1000 1", category: "General")]
	protected int m_iLocalTickIntervalMs;

	[Attribute("250", UIWidgets.EditBox, "Server evaluation interval in milliseconds, shared by bleed and radio range. Rules that start together share one player pass per interval. Vehicle effects keep their own interval.", "100 5000 50", category: "General")]
	protected int m_iServerPlayerTickIntervalMs;

	[Attribute("1", UIWidgets.CheckBox, "Enable the authoritative native-bleeding rule.", category: "Bleed")]
	protected bool m_bBleedEnabled;

	[Attribute("Chest", UIWidgets.EditBox, "Central torso hit zone used as the zone bleed source.", category: "Bleed")]
	protected string m_sBleedTorsoHitZone;

	[Attribute("0", UIWidgets.CheckBox, "Master switch for every vehicle effect in this zone: impairment, damage and feedback. All three share the evaluation interval, percentage window and strength curve below. Individual enable flags and tuning are retained while this is off.", category: "Vehicle Effects")]
	protected bool m_bVehicleEffectsEnabled;

	[Attribute("250", UIWidgets.EditBox, "Server evaluation interval in milliseconds, shared by every vehicle effect. This paces boundary sampling only; impairment force is still applied every frame so it stays smooth at any interval.", "100 5000 50", category: "Vehicle Effects")]
	protected int m_iVehicleEffectsTickIntervalMs;

	[Attribute("0", UIWidgets.EditBox, "Outer Bounds percentage at which every vehicle effect begins. Raise this to leave a grace band past the boundary where nothing happens.", "0 99.9 0.1", category: "Vehicle Effects")]
	protected float m_fVehicleEffectsStartPercentage;

	[Attribute("100", UIWidgets.EditBox, "Outer Bounds percentage at which every vehicle effect reaches full strength.", "0.1 100 0.1", category: "Vehicle Effects")]
	protected float m_fVehicleEffectsEndPercentage;

	[Attribute("0.5", UIWidgets.EditBox, "Shapes how strength grows across the percentage window, for every vehicle effect. 1 is a straight line. Below 1 the effect arrives earlier and then flattens, so it is felt soon after the boundary instead of only near the far edge. Above 1 delays it. 0.5 is a square-root curve: a quarter of the way out already gives half strength.", "0.2 3 0.05", category: "Vehicle Effects")]
	protected float m_fVehicleEffectsStrengthExponent;

	[Attribute("1", UIWidgets.CheckBox, "Enable non-damaging performance loss for every drivable vehicle in the window. Opposes motion with a mass-independent deceleration, so wheeled, air and water vehicles are all covered by the same value without touching their prefabs.", category: "Vehicle Effects - Impairment")]
	protected bool m_bVehicleImpairmentEnabled;

	[Attribute("4", UIWidgets.EditBox, "Speed-proportional deceleration per metre per second of travel, before the maximum is applied. Deceleration is coefficient * strength * speed, so this governs how quickly the effect reaches its ceiling: at 4 the ceiling binds above 2 m/s and the effect reads as steady power loss at any driving speed. Lower values keep it proportional across the whole speed range.", "0 25 0.05", category: "Vehicle Effects - Impairment")]
	protected float m_fVehicleImpairmentDragCoefficient;

	[Attribute("8", UIWidgets.EditBox, "Deceleration ceiling in m/s^2 at full strength. The ceiling is scaled by strength, so half strength can never decelerate harder than half this value and the percentage window always reads as a ramp. 8 is roughly 0.8 g.", "0 30 0.1", category: "Vehicle Effects - Impairment")]
	protected float m_fVehicleImpairmentMaximumDeceleration;

	[Attribute("1", UIWidgets.CheckBox, "Also oppose upward vertical motion, so a helicopter loses climb rate as well as airspeed. Descent is never opposed, whatever this is set to: an impaired aircraft falls at its normal rate rather than being held up by the effect.", category: "Vehicle Effects - Impairment")]
	protected bool m_bVehicleImpairmentResistClimb;

	[Attribute("2.5", UIWidgets.EditBox, "Deceleration ceiling in m/s^2 for upward motion at full strength. Climb gets its own budget instead of a share of the horizontal one, so a fast-moving aircraft no longer keeps almost all of its climb rate. Keep this near a rotor's spare climb authority: a helicopter has roughly 2 m/s^2 above hover, so values in that range make climbing clearly harder while still possible, and much larger values make it impossible.", "0 15 0.1", category: "Vehicle Effects - Impairment")]
	protected float m_fVehicleImpairmentMaximumClimbDeceleration;

	[Attribute("0.5", UIWidgets.EditBox, "Strength multiplier while travelling back toward the play area, against full strength while travelling away from it. Leaving is resisted hard, returning is resisted less. Set to 1 for no directional difference, which also skips the cost of tracking it; above 1 inverts it so returning is the harder direction.", "0 2 0.05", category: "Vehicle Effects - Impairment")]
	protected float m_fVehicleImpairmentInboundScale;

	[Attribute("0", UIWidgets.CheckBox, "Enable authoritative damage-over-time for every drivable vehicle in the window, occupied or not. This destroys vehicles; impairment alone does not.", category: "Vehicle Effects - Damage")]
	protected bool m_bVehicleDamageEnabled;

	[Attribute("0.05", UIWidgets.EditBox, "Maximum fraction of the vehicle's default hit-zone health removed per second at full strength.", "0 1 0.005", category: "Vehicle Effects - Damage")]
	protected float m_fMaximumVehicleDamageFractionPerSecond;

	[Attribute("1", UIWidgets.CheckBox, "Spawn a replicated client-local corona and positional audio for every vehicle in the window. Driven by the shared strength, so this works whether or not damage and impairment are enabled.", category: "Vehicle Effects - Feedback")]
	protected bool m_bVehicleFeedbackEnabled;

	[Attribute("0 0 0", UIWidgets.Coords, "Additional vehicle-local X/Y/Z offset for the feedback anchor. The anchor sits on the vehicle's authored Engine sound point - where its own engine audio plays from - with the corona sheet offset down to the bottom of its collision geometry, the tyre line. A vehicle without an Engine point gets the anchor on the tyre line itself. The tyre line is re-evaluated on every effects tick so the sheet follows the vehicle's attitude.", category: "Vehicle Effects - Feedback")]
	protected vector m_vVehicleFeedbackLocalOffset;

	[Attribute("{6A1F3C4D5E7B8911}Particles/RainbowVeil/RV_VehicleCorona.ptc", UIWidgets.ResourceNamePicker, "Client-local corona sheet played at the tyre line while the effect is active. Its look is authored in the .ptc; only its footprint is fitted to the vehicle at runtime. Clear this link to disable the sheet without disabling audio.", "ptc", category: "Vehicle Effects - Feedback")]
	protected ResourceName m_rVehicleFeedbackCoronaParticle;

	[Attribute("", UIWidgets.ResourceNamePicker, "Optional client-local effect played on the feedback anchor itself - the vehicle's Engine sound point - alongside the static bed, as authored. Empty, the default, plays nothing there; the corona sheet and audio are unaffected either way.", "ptc", category: "Vehicle Effects - Feedback")]
	protected ResourceName m_rVehicleFeedbackEngineParticle;

	[Attribute("55", UIWidgets.EditBox, "Ceiling of the corona's random birth-rate term at full strength, in particles per second. Emitters that author a random birth term are driven from 1 at minimum positive strength up to this value at full strength; emitters without one are left as authored.", "1 1000 1", category: "Vehicle Effects - Feedback")]
	protected float m_fVehicleFeedbackMaximumRandomBirthRate;

	[Attribute("RV_VEHICLE_STATIC_", UIWidgets.EditBox, "Case-sensitive prefix of the static bed's volume-stage events. The stage number is appended, so this must match the <prefix>N events declared by the audio project on the feedback prefab.", category: "Vehicle Effects - Feedback")]
	protected string m_sVehicleFeedbackSoundEventPrefix;

	[Attribute("1", UIWidgets.Slider, "Caps how far up the static bed's volume ladder the effect may climb. Zero mutes it; 0.5 tops out halfway. Loudness is baked per stage in the audio project, so this selects a ceiling rather than attenuating a voice.", "0 1 0.05", category: "Vehicle Effects - Feedback")]
	protected float m_fVehicleFeedbackSoundVolume;

	[Attribute("{89B7631F266A4FB0}Prefabs/Presentation/RV_VehicleDamageFeedbackAnchor.et", UIWidgets.ResourceNamePicker, "Replicated anchor prefab whose graphical peers emit the corona and the positional static bed.", "et", category: "Vehicle Effects - Feedback")]
	protected ResourceName m_rVehicleFeedbackPrefab;

	[Attribute("1", UIWidgets.CheckBox, "Enable the authoritative carried-radio range rule.", category: "Radio Range")]
	protected bool m_bRadioRangeEnabled;

	[Attribute("0", UIWidgets.EditBox, "Outer Bounds percentage that maps to the radio's original transmitting range.", "0 99.9 0.1", category: "Radio Range")]
	protected float m_fRadioRangeStartPercentage;

	[Attribute("100", UIWidgets.EditBox, "Outer Bounds percentage that maps to the configured minimum transmitting range.", "0.1 100 0.1", category: "Radio Range")]
	protected float m_fRadioRangeEndPercentage;

	[Attribute("1", UIWidgets.EditBox, "Minimum transmitting range, in metres.", "1 10000 1", category: "Radio Range")]
	protected float m_fRadioMinimumRange;

	[Attribute("1", UIWidgets.CheckBox, "Enable client-local progressive vision darkening.", category: "Vision Darkening")]
	protected bool m_bVisionDarkeningEnabled;

	[Attribute("10", UIWidgets.EditBox, "Signed Outer Bounds percentage that maps to zero darkness. Negative values begin inside the play zone.", "-100 99.9 0.1", category: "Vision Darkening")]
	protected float m_fVisionDarkeningStartPercentage;

	[Attribute("90", UIWidgets.EditBox, "Signed Outer Bounds percentage that maps to full darkness and Maximum Opacity. Positive values finish outside the play zone.", "-99.9 100 0.1", category: "Vision Darkening")]
	protected float m_fVisionDarkeningEndPercentage;

	[Attribute("0.990", UIWidgets.EditBox, "Blackout-overlay opacity at 25% positional strength. It controls the early ramp independently and must remain below Midpoint Opacity.", "0 0.995 0.001", category: "Vision Darkening")]
	protected float m_fVisionDarkeningEarlyOpacity;

	[Attribute("0.993", UIWidgets.EditBox, "Blackout-overlay opacity at 50% positional strength. It must remain above Early Opacity and below Maximum Opacity.", "0.001 0.996 0.001", category: "Vision Darkening")]
	protected float m_fVisionDarkeningMidpointOpacity;

	[Attribute("0.997", UIWidgets.EditBox, "Maximum blackout-overlay opacity at full positional strength. RainbowVeil caps authoring at 0.997 because a fully opaque overlay stops rendering the scene completely.", "0.001 0.997 0.001", category: "Vision Darkening")]
	protected float m_fVisionDarkeningMaximumOpacity;

	[Attribute("0", UIWidgets.CheckBox, "Opt in to exclusive camera EV ownership. Leave disabled when weather, cutscenes, or another system adjusts exposure; the blackout overlay still supplies darkness.", category: "Vision Darkening")]
	protected bool m_bVisionDarkeningExposureAdjustmentEnabled;

	[Attribute("-4", UIWidgets.EditBox, "Relative exposure offset at full effect strength.", "-20 0 0.1", category: "Vision Darkening")]
	protected float m_fVisionDarkeningMaximumEV;

	[Attribute("{F9BFB4D6F46E51B3}UI/Layouts/RV_BoundaryBlackout.layout", UIWidgets.ResourceNamePicker, "Client-local blackout overlay layout.", "layout", category: "Vision Darkening")]
	protected ResourceName m_rVisionDarkeningBlackoutLayout;

	[Attribute("1", UIWidgets.CheckBox, "Enable client-local chromatic aberration.", category: "Chromatic Aberration")]
	protected bool m_bChromaticAberrationEnabled;

	[Attribute("-10", UIWidgets.EditBox, "Signed Outer Bounds percentage that maps to zero chromatic aberration. Negative values begin inside the play zone.", "-100 99.9 0.1", category: "Chromatic Aberration")]
	protected float m_fChromaticAberrationStartPercentage;

	[Attribute("10", UIWidgets.EditBox, "Signed Outer Bounds percentage that maps to full chromatic aberration and Maximum Power. Positive values finish outside the play zone.", "-99.9 100 0.1", category: "Chromatic Aberration")]
	protected float m_fChromaticAberrationEndPercentage;

	[Attribute("0.05", UIWidgets.EditBox, "Shader power at full strength. The native morphine material defines 0.05 as its maximum.", "0.001 0.05 0.001", category: "Chromatic Aberration")]
	protected float m_fChromaticAberrationMaximumPower;

	override void ApplyTo(notnull RV_ZoneSettings settings)
	{
		if (ShouldApply("m_bRulesEnabled", m_bApplyingOverrides))
			settings.m_bRulesEnabled = m_bRulesEnabled;
		// Lane intervals sit outside every feature group, so authoring one on an
		// override host never pulls a feature into a zone whose base lacks it.
		if (ShouldApply("m_iLocalTickIntervalMs", m_bApplyingOverrides))
			settings.m_iLocalTickIntervalMs = m_iLocalTickIntervalMs;
		if (ShouldApply("m_iServerPlayerTickIntervalMs", m_bApplyingOverrides))
			settings.m_iServerPlayerTickIntervalMs = m_iServerPlayerTickIntervalMs;
		ApplyBleed(settings);
		ApplyVehicleEffects(settings);
		ApplyRadioRange(settings);
		ApplyVisionDarkening(settings);
		ApplyChromaticAberration(settings);
	}

	protected void ApplyBleed(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_Bleed != null);
		RV_BleedSettings values = settings.m_Bleed;
		if (!inherited)
			values = new RV_BleedSettings();
		if (ShouldApply("m_bBleedEnabled", inherited))
			values.m_bBleedEnabled = m_bBleedEnabled;
		if (ShouldApply("m_sBleedTorsoHitZone", inherited))
			values.m_sBleedTorsoHitZone = m_sBleedTorsoHitZone;
		if (ShouldCommitGroup())
			settings.m_Bleed = values;
	}

	protected void ApplyVehicleEffects(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_VehicleEffects != null);
		RV_VehicleEffectsSettings values = settings.m_VehicleEffects;
		if (!inherited)
			values = new RV_VehicleEffectsSettings();
		if (ShouldApply("m_bVehicleEffectsEnabled", inherited))
			values.m_bVehicleEffectsEnabled = m_bVehicleEffectsEnabled;
		if (ShouldApply("m_iVehicleEffectsTickIntervalMs", inherited))
			values.m_iVehicleEffectsTickIntervalMs = m_iVehicleEffectsTickIntervalMs;
		if (ShouldApply("m_fVehicleEffectsStartPercentage", inherited))
			values.m_fVehicleEffectsStartPercentage = m_fVehicleEffectsStartPercentage;
		if (ShouldApply("m_fVehicleEffectsEndPercentage", inherited))
			values.m_fVehicleEffectsEndPercentage = m_fVehicleEffectsEndPercentage;
		if (ShouldApply("m_fVehicleEffectsStrengthExponent", inherited))
			values.m_fVehicleEffectsStrengthExponent = m_fVehicleEffectsStrengthExponent;
		if (ShouldApply("m_bVehicleImpairmentEnabled", inherited))
			values.m_bVehicleImpairmentEnabled = m_bVehicleImpairmentEnabled;
		if (ShouldApply("m_fVehicleImpairmentDragCoefficient", inherited))
			values.m_fVehicleImpairmentDragCoefficient = m_fVehicleImpairmentDragCoefficient;
		if (ShouldApply("m_fVehicleImpairmentMaximumDeceleration", inherited))
			values.m_fVehicleImpairmentMaximumDeceleration = m_fVehicleImpairmentMaximumDeceleration;
		if (ShouldApply("m_bVehicleImpairmentResistClimb", inherited))
			values.m_bVehicleImpairmentResistClimb = m_bVehicleImpairmentResistClimb;
		if (ShouldApply("m_fVehicleImpairmentMaximumClimbDeceleration", inherited))
			values.m_fVehicleImpairmentMaximumClimbDeceleration = m_fVehicleImpairmentMaximumClimbDeceleration;
		if (ShouldApply("m_fVehicleImpairmentInboundScale", inherited))
			values.m_fVehicleImpairmentInboundScale = m_fVehicleImpairmentInboundScale;
		if (ShouldApply("m_bVehicleDamageEnabled", inherited))
			values.m_bVehicleDamageEnabled = m_bVehicleDamageEnabled;
		if (ShouldApply("m_fMaximumVehicleDamageFractionPerSecond", inherited))
			values.m_fMaximumVehicleDamageFractionPerSecond = m_fMaximumVehicleDamageFractionPerSecond;
		if (ShouldApply("m_bVehicleFeedbackEnabled", inherited))
			values.m_bVehicleFeedbackEnabled = m_bVehicleFeedbackEnabled;
		if (ShouldApply("m_vVehicleFeedbackLocalOffset", inherited))
			values.m_vVehicleFeedbackLocalOffset = m_vVehicleFeedbackLocalOffset;
		if (ShouldApply("m_rVehicleFeedbackCoronaParticle", inherited))
			values.m_rVehicleFeedbackCoronaParticle = m_rVehicleFeedbackCoronaParticle;
		if (ShouldApply("m_rVehicleFeedbackEngineParticle", inherited))
			values.m_rVehicleFeedbackEngineParticle = m_rVehicleFeedbackEngineParticle;
		if (ShouldApply("m_fVehicleFeedbackMaximumRandomBirthRate", inherited))
			values.m_fVehicleFeedbackMaximumRandomBirthRate = m_fVehicleFeedbackMaximumRandomBirthRate;
		if (ShouldApply("m_sVehicleFeedbackSoundEventPrefix", inherited))
			values.m_sVehicleFeedbackSoundEventPrefix = m_sVehicleFeedbackSoundEventPrefix;
		if (ShouldApply("m_fVehicleFeedbackSoundVolume", inherited))
			values.m_fVehicleFeedbackSoundVolume = m_fVehicleFeedbackSoundVolume;
		if (ShouldApply("m_rVehicleFeedbackPrefab", inherited))
			values.m_rVehicleFeedbackPrefab = m_rVehicleFeedbackPrefab;
		if (ShouldCommitGroup())
			settings.m_VehicleEffects = values;
	}

	protected void ApplyRadioRange(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_RadioRange != null);
		RV_RadioRangeSettings values = settings.m_RadioRange;
		if (!inherited)
			values = new RV_RadioRangeSettings();
		if (ShouldApply("m_bRadioRangeEnabled", inherited))
			values.m_bRadioRangeEnabled = m_bRadioRangeEnabled;
		if (ShouldApply("m_fRadioRangeStartPercentage", inherited))
			values.m_fRadioRangeStartPercentage = m_fRadioRangeStartPercentage;
		if (ShouldApply("m_fRadioRangeEndPercentage", inherited))
			values.m_fRadioRangeEndPercentage = m_fRadioRangeEndPercentage;
		if (ShouldApply("m_fRadioMinimumRange", inherited))
			values.m_fRadioMinimumRange = m_fRadioMinimumRange;
		if (ShouldCommitGroup())
			settings.m_RadioRange = values;
	}

	protected void ApplyVisionDarkening(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_VisionDarkening != null);
		RV_VisionDarkeningSettings values = settings.m_VisionDarkening;
		if (!inherited)
			values = new RV_VisionDarkeningSettings();
		if (ShouldApply("m_bVisionDarkeningEnabled", inherited))
			values.m_bVisionDarkeningEnabled = m_bVisionDarkeningEnabled;
		if (ShouldApply("m_fVisionDarkeningStartPercentage", inherited))
			values.m_fVisionDarkeningStartPercentage = m_fVisionDarkeningStartPercentage;
		if (ShouldApply("m_fVisionDarkeningEndPercentage", inherited))
			values.m_fVisionDarkeningEndPercentage = m_fVisionDarkeningEndPercentage;
		if (ShouldApply("m_fVisionDarkeningEarlyOpacity", inherited))
			values.m_fVisionDarkeningEarlyOpacity = m_fVisionDarkeningEarlyOpacity;
		if (ShouldApply("m_fVisionDarkeningMidpointOpacity", inherited))
			values.m_fVisionDarkeningMidpointOpacity = m_fVisionDarkeningMidpointOpacity;
		if (ShouldApply("m_fVisionDarkeningMaximumOpacity", inherited))
			values.m_fVisionDarkeningMaximumOpacity = m_fVisionDarkeningMaximumOpacity;
		if (ShouldApply("m_bVisionDarkeningExposureAdjustmentEnabled", inherited))
			values.m_bVisionDarkeningExposureAdjustmentEnabled = m_bVisionDarkeningExposureAdjustmentEnabled;
		if (ShouldApply("m_fVisionDarkeningMaximumEV", inherited))
			values.m_fVisionDarkeningMaximumEV = m_fVisionDarkeningMaximumEV;
		if (ShouldApply("m_rVisionDarkeningBlackoutLayout", inherited))
			values.m_rVisionDarkeningBlackoutLayout = m_rVisionDarkeningBlackoutLayout;
		if (ShouldCommitGroup())
			settings.m_VisionDarkening = values;
	}

	protected void ApplyChromaticAberration(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_ChromaticAberration != null);
		RV_ChromaticAberrationSettings values = settings.m_ChromaticAberration;
		if (!inherited)
			values = new RV_ChromaticAberrationSettings();
		if (ShouldApply("m_bChromaticAberrationEnabled", inherited))
			values.m_bChromaticAberrationEnabled = m_bChromaticAberrationEnabled;
		if (ShouldApply("m_fChromaticAberrationStartPercentage", inherited))
			values.m_fChromaticAberrationStartPercentage = m_fChromaticAberrationStartPercentage;
		if (ShouldApply("m_fChromaticAberrationEndPercentage", inherited))
			values.m_fChromaticAberrationEndPercentage = m_fChromaticAberrationEndPercentage;
		if (ShouldApply("m_fChromaticAberrationMaximumPower", inherited))
			values.m_fChromaticAberrationMaximumPower = m_fChromaticAberrationMaximumPower;
		if (ShouldCommitGroup())
			settings.m_ChromaticAberration = values;
	}
}
