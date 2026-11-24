[ComponentEditorProps(category: "GameScripted/RainbowVeil/Settings", description: "RGB plasma, smoke, RGB ground line, glints, shadow caster and environment probes. Each feature keeps its own controls and authored overrides.")]
class RV_EnvironmentSettingsComponentClass : RV_SettingsComponentClass
{
}

class RV_EnvironmentSettingsComponent : RV_SettingsComponent
{
	[Attribute("1", UIWidgets.CheckBox, "Enable RGB plasma, smoke, RGB flares, RGB ground line, glints, the shadow caster and environment probes in this component. Individual enable flags and tuning are retained while this is off. Physical curtains, rules and the debug ground line remain independent.", category: "General")]
	protected bool m_bEnvironmentEnabled;

	[Attribute("0", UIWidgets.EditBox, "Camera distance in metres for RGB smoke, regular smoke, plasma and glints. Active effects are removed 10% farther out. Zero keeps the whole layout active.", "0 20000 1", category: "General")]
	protected float m_fWallParticleRange;

	[Attribute("1", UIWidgets.CheckBox, "Enable RGB smoke and regular smoke occurrences. RGB plasma uses its own Enabled switch.", category: "Curtain Smoke")]
	protected bool m_bCurtainSmokeEnabled;

	[Attribute("10", UIWidgets.EditBox, "Minimum convex direction change receiving one inward-bisector corner occurrence, in degrees. Concave corners are skipped.", "0 180 1", category: "Curtain Smoke")]
	protected float m_fCornerMinimumTurnDegrees;

	[Attribute("2048", UIWidgets.EditBox, "Safety limit shared by RGB plasma, RGB smoke and regular occurrence roots on both walls. A complete closed hue cycle may raise an authored value below three to three. Particle-internal emitters do not count.", "1 8192 1", category: "Curtain Smoke")]
	protected int m_iMaximumOccurrences;

	[Attribute("16", UIWidgets.EditBox, "Occurrence roots processed per deferred spawn batch.", "1 128 1", category: "Curtain Smoke")]
	protected int m_iOccurrenceSpawnBatchSize;

	[Attribute(desc: "Shared color spacing, saturation, brightness and geometry update policy for RGB smoke, plasma and the RGB ground line.", category: "RGB Colors")]
	protected ref RV_RGBLayoutSettings m_RGBLayout;

	[Attribute(desc: "RGB boundary strip following terrain or water.", category: "RGB Ground Line")]
	protected ref RV_RGBGroundLineSettings m_RGBGroundLine;

	[Attribute(desc: "Spatial RGB plasma on the selected wall. Straight walls repeat colors over RGB Cycle Distance configured on the wall line; closed walls use shared RGB Colors settings.", category: "RGB Plasma")]
	protected ref RV_CurtainPlasmaConfiguration m_Plasma;

	[Attribute(desc: "Static TastyWax RGB smoke, fitted to the selected curtain wall independently from RGB plasma.", category: "RGB Smoke")]
	protected ref RV_CurtainRainbowSmokeConfiguration m_RainbowSmoke;

	[Attribute(desc: "TastyWax mortar flares dropped along the selected wall near players, colored by the shared RGB Colors settings.", category: "RGB Flares")]
	protected ref RV_CurtainFlareConfiguration m_Flares;

	[Attribute("", UIWidgets.Object, "Regular smoke emitters. Add or remove entries as needed; the populated list replaces an inherited list on an override. Each entry uses its own particle effect and placement settings.", category: "Regular Smoke")]
	protected ref array<ref RV_CurtainSmokeGroupConfiguration> m_aRegularSmokes;

	[Attribute("1", UIWidgets.CheckBox, "Enable boundary glints.", category: "Glints")]
	protected bool m_bGlintsEnabled;

	[Attribute("{F25571FF8F6B2501}Particles/RainbowVeil/RV_BoundaryGlints.ptc", UIWidgets.ResourceNamePicker, "Persistent boundary-glint effect.", "ptc", category: "Glints")]
	protected ResourceName m_rGlintEffect;

	[Attribute("25", UIWidgets.EditBox, "Maximum distance between glints, in metres.", "1 500 1", category: "Glints")]
	protected float m_fGlintSpacing;

	[Attribute("0.1", UIWidgets.EditBox, "Glint height above the terrain surface, in metres.", "-10 100 0.1", category: "Glints")]
	protected float m_fGlintTerrainOffset;

	[Attribute("512", UIWidgets.EditBox, "Safety limit for locally active glints.", "1 2048 1", category: "Glints")]
	protected int m_iMaximumGlints;

	[Attribute("16", UIWidgets.EditBox, "Glints spawned per deferred batch.", "1 128 1", category: "Glints")]
	protected int m_iGlintSpawnBatchSize;

	[Attribute("0", UIWidgets.CheckBox, "Enable spatial environment lighting in the curtain annulus. Volumes are owned by the zone and never follow a player or camera.", category: "Environment Probe")]
	protected bool m_bCurtainEnvironmentProbeEnabled;

	[Attribute("10", UIWidgets.EditBox, "Maximum spacing in metres on bends. Open straight walls use one long probe; long parallel sides of closed walls also share a probe.", "1 200 1", category: "Environment Probe")]
	protected float m_fCurtainEnvironmentProbeInterval;

	[Attribute("0", UIWidgets.Slider, "Shift probe volumes in metres perpendicular to the local inner wall. Negative moves inward, positive outward. An inward shift extends the outer face so the outer wall stays fully dark.", "-100 100 0.1", category: "Environment Probe")]
	protected float m_fCurtainEnvironmentProbePositionOffset;

	[Attribute("{94B6B47CDA125A62}Prefabs/Structures/Core/ProbeEnvCave_base.et", UIWidgets.ResourceNamePicker, "Environment-probe prefab shared by all generated wall volumes. The base-game cave probe darkens diffuse and reflection lighting while preserving native environment blending.", "et", category: "Environment Probe")]
	protected ResourceName m_rCurtainEnvironmentProbePrefab;

	[Attribute("5", UIWidgets.EditBox, "Native environment-probe priority. Raise this when another local or global probe wins in overlapping space.", "-128 127 1", category: "Environment Probe")]
	protected int m_iCurtainEnvironmentProbePriority;

	[Attribute("-5", UIWidgets.EditBox, "Diffuse-light exposure adjustment, in EV, at full probe strength. Each -1 EV halves diffuse ambient light.", "-20 20 0.25", category: "Environment Probe")]
	protected float m_fCurtainEnvironmentProbeDiffuseEV;

	[Attribute("-8", UIWidgets.EditBox, "Reflection exposure adjustment, in EV, at full probe strength. This primarily affects smooth and reflective surfaces.", "-20 20 0.25", category: "Environment Probe")]
	protected float m_fCurtainEnvironmentProbeReflectionEV;

	[Attribute("0", UIWidgets.CheckBox, "Draw the generated cave probe boxes in play: cyan top, magenta bottom, yellow vertical edges. Lines remain visible through terrain and objects.", category: "Environment Probe")]
	protected bool m_bCurtainEnvironmentProbeDebugBounds;

	[Attribute("0", UIWidgets.CheckBox, "Build the shadow roof: flat, invisible tiles at the wall top that shade the band between the walls, on a closed loop or a straight wall. The inner edge defaults to the exact authored play-zone boundary and the outer edge to the outer wall. Wall shadows do not depend on this.", category: "Roof Shadow Caster")]
	protected bool m_bRoofShadowCasterEnabled;

	[Attribute("Assets/Vehicles/Helicopters/Mi8/Data/Mi8_Shadowcaster.emat", UIWidgets.ResourceNamePicker, "Invisible light-blocking material of the roof tiles. The default is the base-game Mi-8 shadow-caster material. The walls' own shadow surfaces always use that default.", "emat", category: "Roof Shadow Caster")]
	protected ResourceName m_rRoofShadowCasterMaterial;

	[Attribute("0", UIWidgets.Slider, "Signed radial adjustment for the roof's inner edge, in metres. Zero uses the exact authored play-zone boundary; positive moves outward and negative moves inward. This does not move either wall.", "-50 50 0.1", category: "Roof Shadow Caster")]
	protected float m_fRoofShadowCasterInnerEdgeOffset;

	[Attribute("0", UIWidgets.Slider, "Signed radial adjustment for the roof's outer edge, in metres, relative to the outer wall. Positive moves outward and negative moves inward. This does not move either wall.", "-50 50 0.1", category: "Roof Shadow Caster")]
	protected float m_fRoofShadowCasterOuterEdgeOffset;


	[Attribute("0", UIWidgets.CheckBox, "Spawn roaming tornadoes from the TornadoAndEarthquake mod inside this veil. The mod supplies the funnel, its sound and its physics; RainbowVeil owns how many exist, how long they last and where they may go.", category: "Tornadoes")]
	protected bool m_bTornadoesEnabled;

	[Attribute("0", UIWidgets.ComboBox, "Which tornado prefab a spawn uses. Random rolls one of the three configured prefabs for every tornado, not once per match.", "", ParamEnumArray.FromEnum(RV_ETornadoVariant), category: "Tornadoes")]
	protected RV_ETornadoVariant m_eTornadoVariant;

	[Attribute("{4ADD43C932DFFAD5}Prefabs/Tornado/GM/GM_TornadoLight.et", UIWidgets.ResourceNamePicker, "Light variant prefab. Clear it to remove Light from the random roll.", "et", category: "Tornadoes")]
	protected ResourceName m_rTornadoLightPrefab;

	[Attribute("{B17A84914D8FAD56}Prefabs/Tornado/GM/GM_TornadoMedium.et", UIWidgets.ResourceNamePicker, "Medium variant prefab. Clear it to remove Medium from the random roll.", "et", category: "Tornadoes")]
	protected ResourceName m_rTornadoMediumPrefab;

	[Attribute("{C6365DFB0CC9E99C}Prefabs/Tornado/GM/GM_TornadoHeavy.et", UIWidgets.ResourceNamePicker, "Heavy variant prefab. Clear it to remove Heavy from the random roll.", "et", category: "Tornadoes")]
	protected ResourceName m_rTornadoHeavyPrefab;

	[Attribute("3", UIWidgets.EditBox, "Most tornadoes alive at once. Nothing spawns while this many are already flying, and nothing is queued for later. Zero disables the feature regardless of the enable flag.", "0 32 1", category: "Tornadoes")]
	protected int m_iTornadoMaximumCount;

	[Attribute("25", UIWidgets.Slider, "Chance that one tornado appears at a given spawn attempt. This is what stops them happening all the time: a failed roll spawns nothing and is not made up later, so quiet stretches are normal. 100 spawns on every attempt until the maximum is reached.", "0 100 1", category: "Tornadoes")]
	protected float m_fTornadoSpawnChancePercent;

	[Attribute("90", UIWidgets.EditBox, "Shortest lifetime in seconds. Each tornado rolls its own lifetime and deletes itself when it expires, replacing the prefab's authored value.", "5 3600 1", category: "Tornadoes")]
	protected float m_fTornadoMinimumLifetimeSeconds;

	[Attribute("240", UIWidgets.EditBox, "Longest lifetime in seconds.", "5 3600 1", category: "Tornadoes")]
	protected float m_fTornadoMaximumLifetimeSeconds;

	[Attribute("3", UIWidgets.EditBox, "Slowest travel speed in metres per second.", "0 60 0.1", category: "Tornadoes")]
	protected float m_fTornadoMinimumSpeed;

	[Attribute("9", UIWidgets.EditBox, "Fastest travel speed in metres per second.", "0 60 0.1", category: "Tornadoes")]
	protected float m_fTornadoMaximumSpeed;

	[Attribute("0", UIWidgets.CheckBox, "Allow tornadoes to wander into the safe play area after spawning. They always spawn along the unsafe side of the inner wall. Disabled keeps them outside the play area as the wall moves. Either way they never pass the outer wall.", category: "Tornadoes")]
	protected bool m_bTornadoAllowWanderingIntoPlayArea;

	[Attribute("15", UIWidgets.EditBox, "Spawn distance outside the inner wall in metres; a positive inner curtain offset plus this clearance must be less than Outer Bounds. Also the minimum clearance from the play area when wandering into it is disabled.", "0 500 0.5", category: "Tornadoes")]
	protected float m_fTornadoWallClearance;

	[Attribute("120", UIWidgets.EditBox, "Minimum distance in metres between two tornadoes at spawn. Use zero to allow them to stack.", "0 2000 1", category: "Tornadoes")]
	protected float m_fTornadoMinimumSeparation;

	[Attribute("500", UIWidgets.EditBox, "Only spawn a tornado this close to a live player. A big arena has corners nobody ever walks into, and a funnel out there costs the server a full entity for something no one sees or hears. Measured from the spawn position to the nearest player, counting a player riding in a vehicle. Zero allows spawns anywhere along the wall, which is what an empty server or a headless test needs.", "0 20000 10", category: "Tornadoes")]
	protected float m_fTornadoPlayerProximityMetres;

	[Attribute("20", UIWidgets.EditBox, "Seconds between spawn attempts. Each attempt rolls Spawn Chance once, so this and the chance together set how often funnels arrive: a 20 s attempt at 25 percent averages one every 80 s.", "1 600 0.5", category: "Tornadoes")]
	protected float m_fTornadoSpawnAttemptSeconds;

	override void ApplyTo(notnull RV_ZoneSettings settings)
	{
		if (ShouldApply("m_bEnvironmentEnabled", m_bApplyingOverrides))
			settings.m_bEnvironmentEnabled = m_bEnvironmentEnabled;
		if (ShouldApply("m_fWallParticleRange", m_bApplyingOverrides))
			settings.m_fWallParticleRange = Math.Max(m_fWallParticleRange, 0);
		ApplyCurtainSmoke(settings);
		ApplyGlints(settings);
		ApplyEnvironmentProbe(settings);
		ApplyShadowCaster(settings);
		ApplyTornadoes(settings);
	}

	protected void ApplyCurtainSmoke(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_CurtainSmoke != null);
		RV_CurtainSmokeConfiguration values = settings.m_CurtainSmoke;
		if (!inherited)
			values = RV_CurtainSmokeConfiguration.CreateRuntimeDefaults();
		if (ShouldApply("m_bCurtainSmokeEnabled", inherited))
			values.m_bEnabled = m_bCurtainSmokeEnabled;
		if (ShouldApply("m_fCornerMinimumTurnDegrees", inherited))
			values.m_fCornerMinimumTurnDegrees = m_fCornerMinimumTurnDegrees;
		if (ShouldApply("m_iMaximumOccurrences", inherited))
			values.m_iMaximumOccurrences = m_iMaximumOccurrences;
		if (ShouldApply("m_iOccurrenceSpawnBatchSize", inherited))
			values.m_iOccurrenceSpawnBatchSize = m_iOccurrenceSpawnBatchSize;
		if (ShouldApply("m_RGBLayout", inherited) && m_RGBLayout)
			values.m_RGBLayout = RV_RGBLayoutSettings.Cast(MergeSmokeGroup(values.m_RGBLayout, m_RGBLayout, GetNestedSource("m_RGBLayout", inherited), GetNestedDefaults("m_RGBLayout")));
		if (ShouldApply("m_RGBGroundLine", inherited) && m_RGBGroundLine)
			values.m_RGBGroundLine = RV_RGBGroundLineSettings.Cast(MergeSmokeGroup(values.m_RGBGroundLine, m_RGBGroundLine, GetNestedSource("m_RGBGroundLine", inherited), GetNestedDefaults("m_RGBGroundLine")));
		if (ShouldApply("m_Plasma", inherited) && (m_Plasma || inherited))
			values.m_Plasma = RV_CurtainPlasmaConfiguration.Cast(
				MergeSmokeGroup(values.m_Plasma, m_Plasma, GetNestedSource("m_Plasma", inherited), GetNestedDefaults("m_Plasma")));
		if (ShouldApply("m_RainbowSmoke", inherited) && (m_RainbowSmoke || inherited))
			values.m_RainbowSmoke = RV_CurtainRainbowSmokeConfiguration.Cast(
				MergeSmokeGroup(values.m_RainbowSmoke, m_RainbowSmoke, GetNestedSource("m_RainbowSmoke", inherited), GetNestedDefaults("m_RainbowSmoke")));
		if (ShouldApply("m_Flares", inherited) && (m_Flares || inherited))
			values.m_Flares = RV_CurtainFlareConfiguration.Cast(
				MergeSmokeGroup(values.m_Flares, m_Flares, GetNestedSource("m_Flares", inherited), GetNestedDefaults("m_Flares")));
		if (ShouldApply("m_aRegularSmokes", inherited))
			values.m_aRegularSmokes = m_aRegularSmokes;
		if (ShouldCommitGroup())
			settings.m_CurtainSmoke = values;
	}

	protected void ApplyGlints(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_Glints != null);
		RV_GlintsSettings values = settings.m_Glints;
		if (!inherited)
			values = new RV_GlintsSettings();
		if (ShouldApply("m_bGlintsEnabled", inherited))
			values.m_bGlintsEnabled = m_bGlintsEnabled;
		if (ShouldApply("m_rGlintEffect", inherited))
			values.m_rGlintEffect = m_rGlintEffect;
		if (ShouldApply("m_fGlintSpacing", inherited))
			values.m_fGlintSpacing = m_fGlintSpacing;
		if (ShouldApply("m_fGlintTerrainOffset", inherited))
			values.m_fGlintTerrainOffset = m_fGlintTerrainOffset;
		if (ShouldApply("m_iMaximumGlints", inherited))
			values.m_iMaximumGlints = m_iMaximumGlints;
		if (ShouldApply("m_iGlintSpawnBatchSize", inherited))
			values.m_iGlintSpawnBatchSize = m_iGlintSpawnBatchSize;
		if (ShouldCommitGroup())
			settings.m_Glints = values;
	}

	protected void ApplyEnvironmentProbe(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_EnvironmentProbe != null);
		RV_EnvironmentProbeSettings values = settings.m_EnvironmentProbe;
		if (!inherited)
			values = new RV_EnvironmentProbeSettings();
		if (ShouldApply("m_fCurtainEnvironmentProbeInterval", inherited))
			values.m_fCurtainEnvironmentProbeInterval = m_fCurtainEnvironmentProbeInterval;
		if (ShouldApply("m_fCurtainEnvironmentProbePositionOffset", inherited))
			values.m_fCurtainEnvironmentProbePositionOffset = m_fCurtainEnvironmentProbePositionOffset;
		if (ShouldApply("m_bCurtainEnvironmentProbeDebugBounds", inherited))
			values.m_bCurtainEnvironmentProbeDebugBounds = m_bCurtainEnvironmentProbeDebugBounds;
		if (ShouldApply("m_bCurtainEnvironmentProbeEnabled", inherited))
			values.m_bCurtainEnvironmentProbeEnabled = m_bCurtainEnvironmentProbeEnabled;
		if (ShouldApply("m_rCurtainEnvironmentProbePrefab", inherited))
			values.m_rCurtainEnvironmentProbePrefab = m_rCurtainEnvironmentProbePrefab;
		if (ShouldApply("m_iCurtainEnvironmentProbePriority", inherited))
			values.m_iCurtainEnvironmentProbePriority = m_iCurtainEnvironmentProbePriority;
		if (ShouldApply("m_fCurtainEnvironmentProbeDiffuseEV", inherited))
			values.m_fCurtainEnvironmentProbeDiffuseEV = m_fCurtainEnvironmentProbeDiffuseEV;
		if (ShouldApply("m_fCurtainEnvironmentProbeReflectionEV", inherited))
			values.m_fCurtainEnvironmentProbeReflectionEV = m_fCurtainEnvironmentProbeReflectionEV;
		if (ShouldCommitGroup())
			settings.m_EnvironmentProbe = values;
	}

	protected void ApplyShadowCaster(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_ShadowCaster != null);
		RV_ShadowCasterSettings values = settings.m_ShadowCaster;
		if (!inherited)
			values = new RV_ShadowCasterSettings();
		if (ShouldApply("m_bRoofShadowCasterEnabled", inherited))
			values.m_bShadowCasterEnabled = m_bRoofShadowCasterEnabled;
		if (ShouldApply("m_rRoofShadowCasterMaterial", inherited))
			values.m_rShadowCasterMaterial = m_rRoofShadowCasterMaterial;
		if (ShouldApply("m_fRoofShadowCasterInnerEdgeOffset", inherited))
			values.m_fShadowCasterInnerEdgeOffset = m_fRoofShadowCasterInnerEdgeOffset;
		if (ShouldApply("m_fRoofShadowCasterOuterEdgeOffset", inherited))
			values.m_fShadowCasterOuterEdgeOffset = m_fRoofShadowCasterOuterEdgeOffset;
		if (ShouldCommitGroup())
			settings.m_ShadowCaster = values;
	}

	protected void ApplyTornadoes(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_Tornado != null);
		RV_TornadoSettings values = settings.m_Tornado;
		if (!inherited)
			values = new RV_TornadoSettings();
		if (ShouldApply("m_bTornadoesEnabled", inherited))
			values.m_bTornadoesEnabled = m_bTornadoesEnabled;
		if (ShouldApply("m_eTornadoVariant", inherited))
			values.m_eTornadoVariant = m_eTornadoVariant;
		if (ShouldApply("m_rTornadoLightPrefab", inherited))
			values.m_rTornadoLightPrefab = m_rTornadoLightPrefab;
		if (ShouldApply("m_rTornadoMediumPrefab", inherited))
			values.m_rTornadoMediumPrefab = m_rTornadoMediumPrefab;
		if (ShouldApply("m_rTornadoHeavyPrefab", inherited))
			values.m_rTornadoHeavyPrefab = m_rTornadoHeavyPrefab;
		if (ShouldApply("m_iTornadoMaximumCount", inherited))
			values.m_iTornadoMaximumCount = m_iTornadoMaximumCount;
		if (ShouldApply("m_fTornadoSpawnChancePercent", inherited))
			values.m_fTornadoSpawnChancePercent = m_fTornadoSpawnChancePercent;
		if (ShouldApply("m_fTornadoMinimumLifetimeSeconds", inherited))
			values.m_fTornadoMinimumLifetimeSeconds = m_fTornadoMinimumLifetimeSeconds;
		if (ShouldApply("m_fTornadoMaximumLifetimeSeconds", inherited))
			values.m_fTornadoMaximumLifetimeSeconds = m_fTornadoMaximumLifetimeSeconds;
		if (ShouldApply("m_fTornadoMinimumSpeed", inherited))
			values.m_fTornadoMinimumSpeed = m_fTornadoMinimumSpeed;
		if (ShouldApply("m_fTornadoMaximumSpeed", inherited))
			values.m_fTornadoMaximumSpeed = m_fTornadoMaximumSpeed;
		if (ShouldApply("m_bTornadoAllowWanderingIntoPlayArea", inherited))
			values.m_bTornadoAllowWanderingIntoPlayArea = m_bTornadoAllowWanderingIntoPlayArea;
		if (ShouldApply("m_fTornadoWallClearance", inherited))
			values.m_fTornadoWallClearance = m_fTornadoWallClearance;
		if (ShouldApply("m_fTornadoMinimumSeparation", inherited))
			values.m_fTornadoMinimumSeparation = m_fTornadoMinimumSeparation;
		if (ShouldApply("m_fTornadoPlayerProximityMetres", inherited))
			values.m_fTornadoPlayerProximityMetres = m_fTornadoPlayerProximityMetres;
		if (ShouldApply("m_fTornadoSpawnAttemptSeconds", inherited))
			values.m_fTornadoSpawnAttemptSeconds = m_fTornadoSpawnAttemptSeconds;
		if (ShouldCommitGroup())
			settings.m_Tornado = values;
	}
}
