[BaseContainerProps()]
class RV_RGBLayoutSettings
{
	[Attribute("0", UIWidgets.EditBox, "Metres per complete RGB cycle on closed walls. Zero fits one cycle to the boundary, or to the zone with Match Across. Straight walls retain their wall-line RGB Cycle Distance.", "0 100000 1")]
	float m_fRGBCycleDistance;
	[Attribute("0", UIWidgets.CheckBox, "Match colors across a closed zone using walking distance from its farthest end. Shared by RGB smoke, plasma and the RGB ground line.")]
	bool m_bMatchAcross;

	[Attribute("0", UIWidgets.ComboBox, "Fit RGB smoke and plasma once, or update their layouts when zone geometry changes. Moving straight walls still carry both effects with them. The RGB ground line is always fitted once.", "", ParamEnumArray.FromEnum(RV_ECurtainRainbowUpdateMode))]
	RV_ECurtainRainbowUpdateMode m_eUpdateMode;
	[Attribute("0.5", UIWidgets.EditBox, "Minimum seconds between geometry-change checks in live mode. Snapshot notifications inside this window are coalesced.", "0.05 60 0.05")]
	float m_fUpdateIntervalSeconds;
	[Attribute("1", UIWidgets.Slider, "Shared RGB saturation. One produces fully saturated hues; zero produces white.", "0 1 0.01")]
	float m_fSaturation;
	[Attribute("1", UIWidgets.Slider, "Shared RGB value/brightness. One retains full brightness; zero produces black.", "0 1 0.01")]
	float m_fValue;
}

[BaseContainerProps()]
class RV_RGBGroundLineSettings
{
	[Attribute("0", UIWidgets.CheckBox, "Draw a terrain-following RGB boundary strip. Uses RGB smoke colors when enabled, otherwise plasma colors. Fitted once and never rebuilt, so validation rejects it on a wall that moves, straight or closed.")]
	bool m_bEnabled;
	[Attribute("0", UIWidgets.ComboBox, "Curtain followed by the ground line, independent of the smoke and plasma wall selections.", "", RV_CurtainWallReferenceOptions.BoundaryWalls())]
	RV_ECurtainSmokeWallReference m_eWallReference;
	[Attribute("0.25", UIWidgets.Slider, "Near-camera transparency: zero allows full opacity, one is invisible. Native texture mip levels add fading with distance; width, viewing angle and graphics settings affect its range.", "0 1 0.01")]
	float m_fTransparency;
	[Attribute("1", UIWidgets.Slider, "Approximate fade-range multiplier: larger values keep the line visible farther away. Viewing angle, width and graphics settings still affect distance. Restart Play after editing.", "0.25 10 0.05")]
	float m_fFadeRange;
	[Attribute("1", UIWidgets.ComboBox, "Geometry built for the strip. LOD0 uses all faces, LOD1 omits the underside, and LOD2 uses only the top.", "", ParamEnumArray.FromEnum(RV_ERGBGroundLineLOD))]
	RV_ERGBGroundLineLOD m_eNearestLOD = RV_ERGBGroundLineLOD.LOD1;
	[Attribute("1", UIWidgets.EditBox, "Width across the ground in metres.", "0.01 100 0.01")]
	float m_fWidth;
	[Attribute("0.05", UIWidgets.EditBox, "Vertical thickness in metres; zero draws a flat ribbon.", "0 100 0.01")]
	float m_fThickness;
	[Attribute("0.1", UIWidgets.EditBox, "Height above terrain or water in metres.", "-100 100 0.01")]
	float m_fVerticalOffset;
	[Attribute("0", UIWidgets.EditBox, "Distance from the selected curtain in metres. Positive moves inward; negative moves outward.", "-1000 1000 0.1")]
	float m_fHorizontalOffset;
}

enum RV_ERGBGroundLineLOD
{
	LOD0,
	LOD1,
	LOD2
}

enum RV_ECurtainSmokeWallReference
{
	INNER_WALL,
	OUTER_WALL,
	MOVING_WALL
}

class RV_CurtainWallReferenceOptions
{
	static ParamEnumArray BoundaryWalls()
	{
		ParamEnumArray options = ParamEnumArray.FromEnum(RV_ECurtainSmokeWallReference);
		options.RemoveOrdered(RV_ECurtainSmokeWallReference.MOVING_WALL);
		return options;
	}
}

enum RV_ECurtainSmokeVerticalReference
{
	BOTTOM_OF_WALL,
	TOP_OF_WALL
}

enum RV_ECurtainRainbowUpdateMode
{
	INITIAL_ONLY,
	LIVE_WHEN_GEOMETRY_CHANGES
}

[BaseContainerProps(category: "Regular Smoke")]
class RV_CurtainSmokeGroupConfiguration
{
	[Attribute("5", UIWidgets.EditBox, "Preferred distance between occurrences of this smoke entry, in metres. Fitted evenly around the complete selected wall, carrying distance across corners and rounded segments. Qualifying sharp corners add fillers. The shared occurrence budget can reduce density.", "1 100 0.25", category: "Regular Smoke")]
	protected float m_fOccurrenceDistance;

	[Attribute("1", UIWidgets.CheckBox, "Include this smoke entry at every occurrence on its selected wall.", category: "Regular Smoke")]
	protected bool m_bEnabled;

	[Attribute("", UIWidgets.ResourceNamePicker, "Particle effect spawned for this smoke entry. Missing resources fail only this entry.", "ptc", category: "Regular Smoke")]
	protected ResourceName m_rParticleEffect;

	[Attribute("0", UIWidgets.ComboBox, "Wall path from which this group's horizontal offset and occurrence fitting begin. Moving Wall follows a path zone's advancing wall.", "", ParamEnumArray.FromEnum(RV_ECurtainSmokeWallReference), category: "Regular Smoke")]
	protected RV_ECurtainSmokeWallReference m_eWallReference;

	[Attribute("0", UIWidgets.ComboBox, "Bottom uses terrain or water at the wall path, or at the offset emitter for Moving Wall. Top uses the wall's resolved solid top.", "", ParamEnumArray.FromEnum(RV_ECurtainSmokeVerticalReference), category: "Regular Smoke")]
	protected RV_ECurtainSmokeVerticalReference m_eVerticalReference;

	[Attribute("0", UIWidgets.EditBox, "Move the group origin from the selected wall along the occurrence's local Z axis, in metres. Positive moves inward and negative moves outward; particle-internal offsets remain relative to this origin.", "-500 500 0.1", category: "Regular Smoke")]
	protected float m_fHorizontalOffset;

	[Attribute("0.1", UIWidgets.EditBox, "Signed height offset from the selected wall origin. For Bottom of Wall, zero is the terrain or water surface and negative values move below it. Every emitter's internal Y offset begins at the resulting position.", "-500 500 0.1", category: "Regular Smoke")]
	protected float m_fVerticalOffset;

	float GetOccurrenceDistance() { return Math.Clamp(m_fOccurrenceDistance, 1, 100); }
	bool GetEnabled() { return m_bEnabled; }
	ResourceName GetParticleEffect() { return m_rParticleEffect; }
	RV_ECurtainSmokeWallReference GetWallReference() { return m_eWallReference; }
	RV_ECurtainSmokeVerticalReference GetVerticalReference() { return m_eVerticalReference; }
	float GetHorizontalOffset() { return m_fHorizontalOffset; }
	float GetVerticalOffset() { return m_fVerticalOffset; }
	bool GetPlaceAtCurtainTop() { return m_eVerticalReference == RV_ECurtainSmokeVerticalReference.TOP_OF_WALL; }
}

// The settings both RGB effects share, so the smoke component builds them through one code path.
class RV_CurtainRGBConfiguration
{
	ResourceName GetMasterParticleEffect() { return ""; }
	ResourceName GetPaletteDefinition() { return ""; }
	bool GetEnabled() { return false; }
	float GetSpacing() { return 0; }
	vector GetOffset() { return vector.Zero; }
	RV_ECurtainSmokeWallReference GetWallReference() { return RV_ECurtainSmokeWallReference.INNER_WALL; }
	bool GetPlaceAtCurtainTop() { return false; }
	RV_ECurtainRainbowUpdateMode GetUpdateMode()
	{
		if (m_RGBLayout)
			return m_RGBLayout.m_eUpdateMode;
		return RV_ECurtainRainbowUpdateMode.INITIAL_ONLY;
	}
	float GetUpdateIntervalSeconds()
	{
		if (m_RGBLayout)
			return Math.Max(m_RGBLayout.m_fUpdateIntervalSeconds, 0.05);
		return 0.5;
	}
	float GetSaturation()
	{
		if (m_RGBLayout)
			return Math.Clamp(m_RGBLayout.m_fSaturation, 0, 1);
		return 1;
	}
	float GetValue()
	{
		if (m_RGBLayout)
			return Math.Clamp(m_RGBLayout.m_fValue, 0, 1);
		return 1;
	}
	ref RV_RGBLayoutSettings m_RGBLayout;
	float GetRGBCycleDistance()
	{
		if (m_RGBLayout)
			return Math.Max(m_RGBLayout.m_fRGBCycleDistance, 0);
		return 0;
	}
	bool GetMatchAcross() { return m_RGBLayout && m_RGBLayout.m_bMatchAcross; }
}

[BaseContainerProps(category: "RGB Plasma")]
class RV_CurtainPlasmaConfiguration : RV_CurtainRGBConfiguration
{
	static const ResourceName DEFAULT_MASTER_PTC = "{D9B4A1E62C73F850}Particles/RainbowVeil/RV_TWSmokeProfile_Master.ptc";
	static const string GLOWING_TRAIL_EMITTER = "trail_glow";

	[Attribute("{D9B4A1E62C73F850}Particles/RainbowVeil/RV_TWSmokeProfile_Master.ptc", UIWidgets.ResourceNamePicker, "Master PTC for the RGB plasma. Open it in Particle Editor to author behavior. Runtime-supported settings are read on the next play session; baked settings require refreshing its palette. A different master requires its own palette via TastyWax > Generate Chromatic Smoke Palettes.", "ptc", category: "RGB Plasma")]
	protected ResourceName m_rMasterParticleEffect;

	[Attribute("{C662000000000001}Configs/TW_StaticSmokePalette.conf", UIWidgets.ResourceNamePicker, "Color definition shared by the plasma hue ring and every emitter. Generate this master/definition pair and use the same assignment on its palette-source prefab for automatic rebuilds. Restart Play after editing.", "conf", category: "RGB Plasma")]
	protected ResourceName m_rPaletteDefinition;

	[Attribute("1", UIWidgets.CheckBox, "Include spatial RGB plasma on the selected curtain wall.", category: "RGB Plasma")]
	protected bool m_bEnabled;

	[Attribute("5", UIWidgets.EditBox, "Requested maximum distance between plasma emitters, in metres, subject to the occurrence limit. Straight-wall color cycles use RGB Cycle Distance on the wall line; spacing controls density, independently of color.", "0 100000 0.25", category: "RGB Plasma")]
	protected float m_fSpacing;

	[Attribute("0 0.1 0", UIWidgets.Coords, "Offset from the selected wall origin in boundary-local X/Y/Z. X follows the wall and positive Z points inward. Bottom starts at the wall's terrain or water contact; Top starts at the wall top. Y is signed, with zero on the selected surface.", category: "RGB Plasma")]
	protected vector m_vOffset;

	[Attribute("0", UIWidgets.ComboBox, "Wall path from which plasma fitting and the shared offset begin.", "", RV_CurtainWallReferenceOptions.BoundaryWalls(), category: "RGB Plasma")]
	protected RV_ECurtainSmokeWallReference m_eWallReference;

	[Attribute("0", UIWidgets.ComboBox, "Bottom sets the base origin where the selected wall meets terrain or water. Top uses the wall's resolved solid top. Authored offsets apply from that origin.", "", ParamEnumArray.FromEnum(RV_ECurtainSmokeVerticalReference), category: "RGB Plasma")]
	protected RV_ECurtainSmokeVerticalReference m_eVerticalReference;

	[Attribute("0 0 0", UIWidgets.Coords, "Launch rotation in yaw, pitch, roll degrees relative to the selected wall. Zero emits upward. Local X follows the wall, Y is up and Z points inward. Launch Cone Angles add spread around this direction. Restart Play after editing.", category: "Puff Motion")]
	protected vector m_vEmissionAngles;

	[Attribute("1", UIWidgets.CheckBox, "Collide puffs with terrain, static scenery and enabled curtain containment walls. Independent of the PTC collision flag. Trail particles are born at the puff's speed and are not collided. Restart Play after editing.", category: "Puff Motion")]
	protected bool m_bPuffCollisionsEnabled;

	[Attribute("0.25", UIWidgets.EditBox, "Collision sphere radius in metres, independent of visible smoke size. Restart Play after editing.", "0.01 10 0.01", category: "Puff Motion")]
	protected float m_fPuffCollisionRadius;

	[Attribute("0", UIWidgets.Slider, "Share of the speed into a surface that is mirrored back on contact. The puff keeps its speed either way: 0 turns it to slide on along the surface, 1 mirrors it. A square hit at 0 is mirrored. Air Resistance and Gravity Scale below still apply. Restart Play after editing.", "0 1 0.01", category: "Puff Motion")]
	protected float m_fPuffBounce;

	[Attribute("0", UIWidgets.CheckBox, "Choose a random hue for each new puff at the configured saturation and brightness. All hues share the point's puff limit.", category: "RGB Plasma")]
	protected bool m_bRandomHuePerPuff;

	[Attribute("1", UIWidgets.EditBox, "Maximum puffs still emitting at each plasma point, per color unless Random Hue Per Puff is enabled. Puffs past their lifetime keep fading without counting. Restart Play after editing.", "1 256 1", category: "Puff Motion")]
	protected int m_iMaxPhysicsPuffs;

	[Attribute("1", UIWidgets.EditBox, "Puffs launched per second at each plasma point. Each point starts at a random point of its first interval, so points do not launch together. Restart Play after editing.", "0 100 0.01", category: "Puff Motion")]
	protected float m_fPuffsPerSecond;

	[Attribute("1", UIWidgets.EditBox, "Random extra puffs per second, between zero and this value, drawn once per launch and held until the next. Restart Play after editing.", "0 100 0.01", category: "Puff Motion")]
	protected float m_fPuffsPerSecondRandom;

	[Attribute("33", UIWidgets.EditBox, "Launch speed in metres per second. Restart Play after editing.", "0 1000 0.1", category: "Puff Motion")]
	protected float m_fPuffLaunchSpeed;

	[Attribute("11", UIWidgets.EditBox, "Random extra launch speed per puff, between zero and this value. Restart Play after editing.", "0 1000 0.1", category: "Puff Motion")]
	protected float m_fPuffLaunchSpeedRandom;

	[Attribute("360 0 11", UIWidgets.Coords, "Random launch spread in yaw, pitch, roll degrees. Each axis turns the launch direction by up to plus or minus its value. Restart Play after editing.", category: "Puff Motion")]
	protected vector m_vPuffLaunchConeAngles;

	[Attribute("3 3 3", UIWidgets.Coords, "Size in metres of the box around each plasma point in which puffs start. Restart Play after editing.", category: "Puff Motion")]
	protected vector m_vPuffSpawnBoxSize;

	[Attribute("-0.008", UIWidgets.EditBox, "Multiplier on world gravity. Negative values make puffs rise. Restart Play after editing.", "-10 10 0.001", category: "Puff Motion")]
	protected float m_fPuffGravityScale;

	[Attribute("-0.001", UIWidgets.EditBox, "Random extra gravity multiplier per puff, between zero and this value. Restart Play after editing.", "-10 10 0.001", category: "Puff Motion")]
	protected float m_fPuffGravityScaleRandom;

	[Attribute("0.001", UIWidgets.EditBox, "Air resistance: exponential velocity decay rate per second. Restart Play after editing.", "0 100 0.001", category: "Puff Motion")]
	protected float m_fPuffAirResistance;

	[Attribute("0.001", UIWidgets.EditBox, "Random extra air resistance per puff, between zero and this value. Restart Play after editing.", "0 100 0.001", category: "Puff Motion")]
	protected float m_fPuffAirResistanceRandom;

	[Attribute("30", UIWidgets.EditBox, "Seconds each puff emits. Its attached particles and trail then fade out over their own lifetime. Restart Play after editing.", "0 600 0.1", category: "Puff Motion")]
	protected float m_fPuffLifetime;

	[Attribute("30", UIWidgets.EditBox, "Random extra seconds of emission per puff, between zero and this value. Restart Play after editing.", "0 600 0.1", category: "Puff Motion")]
	protected float m_fPuffLifetimeRandom;

	[Attribute("60", UIWidgets.EditBox, "Radius in metres of a point light at each puff's centre, in the puff's color. Zero adds no light. The light fades out with the puff's smoke after it stops emitting. Restart Play after editing.", "0 1000 0.1", category: "Puff Light")]
	protected float m_fPuffLightRadius;

	[Attribute("5", UIWidgets.EditBox, "Puff light brightness in EV; each step up doubles it. Restart Play after editing.", "-10 20 0.1", category: "Puff Light")]
	protected float m_fPuffLightLV;

	[Attribute("1", UIWidgets.CheckBox, "Play the master's trail_glow emitter, the glow that trails each puff. It is the only part of a puff that shows through water-material walls, so puffs behind one are hidden while it is off. Off leaves the smoke and the puff light unchanged. Restart Play after editing.", category: "Puff Light")]
	protected bool m_bGlowingTrailEnabled;

	// An instance of a fresh container carries every [Attribute] default.
	static RV_CurtainPlasmaConfiguration CreateRuntimeDefaults()
	{
		Resource holder = BaseContainerTools.CreateContainer("RV_CurtainPlasmaConfiguration");
		Managed defaults = BaseContainerTools.CreateInstanceFromContainer(holder.GetResource().ToBaseContainer());
		return RV_CurtainPlasmaConfiguration.Cast(defaults);
	}

	TW_SmokePuffFlight CreatePuffFlight()
	{
		TW_SmokePuffFlight flight = new TW_SmokePuffFlight();
		flight.RandomHuePerPuff = m_bRandomHuePerPuff;
		flight.PuffsPerSecond = m_fPuffsPerSecond;
		flight.PuffsPerSecondRandom = m_fPuffsPerSecondRandom;
		flight.LaunchSpeed = m_fPuffLaunchSpeed;
		flight.LaunchSpeedRandom = m_fPuffLaunchSpeedRandom;
		flight.LaunchConeAngles = m_vPuffLaunchConeAngles;
		flight.SpawnBoxSize = m_vPuffSpawnBoxSize;
		flight.GravityScale = m_fPuffGravityScale;
		flight.GravityScaleRandom = m_fPuffGravityScaleRandom;
		flight.AirResistance = m_fPuffAirResistance;
		flight.AirResistanceRandom = m_fPuffAirResistanceRandom;
		flight.Lifetime = m_fPuffLifetime;
		flight.LifetimeRandom = m_fPuffLifetimeRandom;
		return flight;
	}

	override ResourceName GetMasterParticleEffect() { return m_rMasterParticleEffect; }
	override ResourceName GetPaletteDefinition() { return TW_StaticSmokePalette.NormalizeDefinition(m_rPaletteDefinition); }
	override bool GetEnabled() { return m_bEnabled; }
	override float GetSpacing() { return m_fSpacing; }
	override vector GetOffset() { return m_vOffset; }
	override RV_ECurtainSmokeWallReference GetWallReference() { return m_eWallReference; }
	RV_ECurtainSmokeVerticalReference GetVerticalReference() { return m_eVerticalReference; }
	override bool GetPlaceAtCurtainTop() { return m_eVerticalReference == RV_ECurtainSmokeVerticalReference.TOP_OF_WALL; }
	vector GetEmissionAngles() { return m_vEmissionAngles; }
	bool GetPuffCollisionsEnabled() { return m_bPuffCollisionsEnabled; }
	float GetPuffCollisionRadius() { return Math.Clamp(m_fPuffCollisionRadius, 0.01, 10.0); }
	float GetPuffBounce() { return Math.Clamp(m_fPuffBounce, 0.0, 1.0); }
	int GetMaxPhysicsPuffs() { return Math.Clamp(m_iMaxPhysicsPuffs, 1, 256); }
	float GetPuffLightRadius() { return Math.Max(m_fPuffLightRadius, 0.0); }
	float GetPuffLightLV() { return m_fPuffLightLV; }
	bool GetGlowingTrailEnabled() { return m_bGlowingTrailEnabled; }
}

[BaseContainerProps(category: "RGB Smoke")]
class RV_CurtainRainbowSmokeConfiguration : RV_CurtainRGBConfiguration
{
	[Attribute("{C5043DDB85084702}Particles/RainbowVeil/RV_TWRGBSmoke_Master.ptc", UIWidgets.ResourceNamePicker, "Master PTC for the static RGB smoke. Generate its TastyWax palette after editing baked particle properties.", "ptc", category: "RGB Smoke")]
	protected ResourceName m_rMasterParticleEffect;

	[Attribute("{C662000000000001}Configs/TW_StaticSmokePalette.conf", UIWidgets.ResourceNamePicker, "Color definition for the static RGB smoke palette.", "conf", category: "RGB Smoke")]
	protected ResourceName m_rPaletteDefinition;

	[Attribute("0", UIWidgets.CheckBox, "Include spatial RGB smoke on the selected wall.", category: "RGB Smoke")]
	protected bool m_bEnabled;

	[Attribute("5", UIWidgets.EditBox, "Maximum distance between RGB smoke emitters, in metres, subject to the shared occurrence limit.", "0 100000 0.25", category: "RGB Smoke")]
	protected float m_fSpacing;

	[Attribute("0 0.1 0", UIWidgets.Coords, "Offset from the selected wall origin in boundary-local X/Y/Z.", category: "RGB Smoke")]
	protected vector m_vOffset;

	[Attribute("0", UIWidgets.ComboBox, "Wall path used for RGB smoke fitting and placement.", "", RV_CurtainWallReferenceOptions.BoundaryWalls(), category: "RGB Smoke")]
	protected RV_ECurtainSmokeWallReference m_eWallReference;

	[Attribute("0", UIWidgets.ComboBox, "Bottom uses terrain or water contact; Top uses the resolved wall top.", "", ParamEnumArray.FromEnum(RV_ECurtainSmokeVerticalReference), category: "RGB Smoke")]
	protected RV_ECurtainSmokeVerticalReference m_eVerticalReference;

	static RV_CurtainRainbowSmokeConfiguration CreateRuntimeDefaults()
	{
		Resource holder = BaseContainerTools.CreateContainer("RV_CurtainRainbowSmokeConfiguration");
		Managed defaults = BaseContainerTools.CreateInstanceFromContainer(holder.GetResource().ToBaseContainer());
		return RV_CurtainRainbowSmokeConfiguration.Cast(defaults);
	}

	override ResourceName GetMasterParticleEffect() { return m_rMasterParticleEffect; }
	override ResourceName GetPaletteDefinition() { return TW_StaticSmokePalette.NormalizeDefinition(m_rPaletteDefinition); }
	override bool GetEnabled() { return m_bEnabled; }
	override float GetSpacing() { return m_fSpacing; }
	override vector GetOffset() { return m_vOffset; }
	override RV_ECurtainSmokeWallReference GetWallReference() { return m_eWallReference; }
	RV_ECurtainSmokeVerticalReference GetVerticalReference() { return m_eVerticalReference; }
	override bool GetPlaceAtCurtainTop() { return m_eVerticalReference == RV_ECurtainSmokeVerticalReference.TOP_OF_WALL; }
}

[BaseContainerProps(category: "RGB Flares")]
class RV_CurtainFlareConfiguration : RV_CurtainRGBConfiguration
{
	[Attribute("0", UIWidgets.CheckBox, "Drop TastyWax mortar flares along the selected wall, each lit in the RGB color of its wall position. The server drops them, so every player sees the same flares.", category: "RGB Flares")]
	protected bool m_bEnabled;

	[Attribute("100", UIWidgets.EditBox, "Maximum distance between flare points, in metres.", "0 100000 0.25", category: "RGB Flares")]
	protected float m_fSpacing;

	[Attribute("0 75 0", UIWidgets.Coords, "Where each flare ignites, as an offset from the selected wall origin in boundary-local X/Y/Z. X follows the wall and positive Z points inward. The flare then descends on its parachute.", category: "RGB Flares")]
	protected vector m_vOffset;

	[Attribute("0", UIWidgets.ComboBox, "Wall path used for flare fitting and placement.", "", RV_CurtainWallReferenceOptions.BoundaryWalls(), category: "RGB Flares")]
	protected RV_ECurtainSmokeWallReference m_eWallReference;

	[Attribute("0", UIWidgets.ComboBox, "Bottom uses terrain or water contact; Top uses the resolved wall top.", "", ParamEnumArray.FromEnum(RV_ECurtainSmokeVerticalReference), category: "RGB Flares")]
	protected RV_ECurtainSmokeVerticalReference m_eVerticalReference;

	[Attribute("60", UIWidgets.EditBox, "Seconds between drops at each point. A flare burns for about 60 seconds. Zero drops one flare per point.", "0 3600 1", category: "RGB Flares")]
	protected float m_fRefreshIntervalSeconds;

	[Attribute("500", UIWidgets.EditBox, "A point drops only while a live player is within this many metres of it, measured horizontally and counting a player riding in a vehicle. Zero drops at every point, which a server without players needs.", "0 20000 10", category: "RGB Flares")]
	protected float m_fPlayerRangeMetres;

	static RV_CurtainFlareConfiguration CreateRuntimeDefaults()
	{
		Resource holder = BaseContainerTools.CreateContainer("RV_CurtainFlareConfiguration");
		Managed defaults = BaseContainerTools.CreateInstanceFromContainer(holder.GetResource().ToBaseContainer());
		return RV_CurtainFlareConfiguration.Cast(defaults);
	}

	override bool GetEnabled() { return m_bEnabled; }
	override float GetSpacing() { return m_fSpacing; }
	override vector GetOffset() { return m_vOffset; }
	override RV_ECurtainSmokeWallReference GetWallReference() { return m_eWallReference; }
	override bool GetPlaceAtCurtainTop() { return m_eVerticalReference == RV_ECurtainSmokeVerticalReference.TOP_OF_WALL; }
	float GetRefreshIntervalSeconds() { return Math.Max(m_fRefreshIntervalSeconds, 0); }
	float GetPlayerRange() { return Math.Max(m_fPlayerRangeMetres, 0); }
}

// Runtime snapshot of one zone's RGB effects and its regular smoke list.
class RV_CurtainSmokeConfiguration
{
	ref RV_RGBLayoutSettings m_RGBLayout;
	ref RV_RGBGroundLineSettings m_RGBGroundLine;
	bool m_bEnabled;
	float m_fCornerMinimumTurnDegrees;
	int m_iMaximumOccurrences;
	int m_iOccurrenceSpawnBatchSize;
	ref RV_CurtainPlasmaConfiguration m_Plasma;
	ref RV_CurtainRainbowSmokeConfiguration m_RainbowSmoke;
	ref RV_CurtainFlareConfiguration m_Flares;
	ref array<ref RV_CurtainSmokeGroupConfiguration> m_aRegularSmokes;

	static RV_CurtainSmokeConfiguration CreateRuntimeDefaults()
	{
		RV_CurtainSmokeConfiguration configuration = new RV_CurtainSmokeConfiguration();
		configuration.m_RGBLayout = new RV_RGBLayoutSettings();
		configuration.m_RGBLayout.m_fUpdateIntervalSeconds = 0.5;
		configuration.m_RGBLayout.m_fSaturation = 1;
		configuration.m_RGBLayout.m_fValue = 1;
		configuration.m_RGBGroundLine = new RV_RGBGroundLineSettings();
		configuration.m_RGBGroundLine.m_fTransparency = 0.25;
		configuration.m_RGBGroundLine.m_fWidth = 1;
		configuration.m_RGBGroundLine.m_fThickness = 0.05;
		configuration.m_RGBGroundLine.m_fVerticalOffset = 0.1;
		configuration.m_bEnabled = true;
		configuration.m_fCornerMinimumTurnDegrees = 10;
		configuration.m_iMaximumOccurrences = 2048;
		configuration.m_iOccurrenceSpawnBatchSize = 16;
		configuration.m_Plasma = RV_CurtainPlasmaConfiguration.CreateRuntimeDefaults();
		configuration.m_RainbowSmoke = RV_CurtainRainbowSmokeConfiguration.CreateRuntimeDefaults();
		configuration.m_Flares = RV_CurtainFlareConfiguration.CreateRuntimeDefaults();
		configuration.m_aRegularSmokes = {};
		return configuration;
	}

	bool GetEnabled() { return m_bEnabled; }
	float GetCornerMinimumTurnDegrees() { return m_fCornerMinimumTurnDegrees; }
	int GetMaximumOccurrences() { return m_iMaximumOccurrences; }
	int GetOccurrenceSpawnBatchSize() { return m_iOccurrenceSpawnBatchSize; }
	RV_CurtainPlasmaConfiguration GetPlasma()
	{
		if (m_Plasma)
			m_Plasma.m_RGBLayout = m_RGBLayout;
		return m_Plasma;
	}
	RV_CurtainRainbowSmokeConfiguration GetRainbowSmoke()
	{
		if (m_RainbowSmoke)
			m_RainbowSmoke.m_RGBLayout = m_RGBLayout;
		return m_RainbowSmoke;
	}
	RV_CurtainFlareConfiguration GetFlares()
	{
		if (m_Flares)
			m_Flares.m_RGBLayout = m_RGBLayout;
		return m_Flares;
	}
	array<ref RV_CurtainSmokeGroupConfiguration> GetRegularSmokes() { return m_aRegularSmokes; }
}

// One extra curtain wall, placed from the inner or the outer wall path.
//
// Extra walls let particle colliders and additional visible walls sit beside
// either wall, not only the inner one. Like the inner wall they never block
// characters, vehicles or projectiles.
[BaseContainerProps(category: "Extra Walls")]
class RV_CurtainExtraWallConfiguration
{
	[Attribute("0", UIWidgets.ComboBox, "Wall path this wall's horizontal offset is measured from.", "", RV_CurtainWallReferenceOptions.BoundaryWalls(), category: "Extra Walls")]
	protected RV_ECurtainSmokeWallReference m_eWallReference;

	[Attribute("0", UIWidgets.EditBox, "Signed horizontal offset from the selected wall path, in metres. Positive moves inward and negative moves outward, as for the smoke groups. Walls that are not exactly coincident must be more than 0.1 m from every other wall, the outer wall included, or the curtain fails its nesting check.", "-500 500 0.01", category: "Extra Walls")]
	protected float m_fHorizontalOffset;

	[Attribute("1", UIWidgets.CheckBox, "Use this wall's own mesh for particle containment on the Foliage collision layer. Characters, vehicles and projectiles still pass through.", category: "Extra Walls")]
	protected bool m_bParticleContainmentEnabled;

	[Attribute("{B0255D39AD19F663}Materials/RainbowVeil/RV_BoundaryCurtainVariant1.emat", UIWidgets.ResourceNamePicker, "Material drawn on this wall. Leave blank for a wall with no visible mesh, such as a particle collider on its own.", "emat", category: "Extra Walls")]
	protected ResourceName m_rMaterial;

	[Attribute("1", UIWidgets.CheckBox, "Generate this wall. A disabled wall costs nothing and keeps its authored values.", category: "Extra Walls")]
	protected bool m_bEnabled;

	[Attribute("1", UIWidgets.CheckBox, "Draw the skin facing away from the play area as well as the one facing it. Collision always uses the whole wall.", category: "Extra Walls")]
	protected bool m_bBackingEnabled;

	[Attribute("0", UIWidgets.CheckBox, "Cast this wall's shadow through an invisible shadow-caster surface and far-shadow stand-ins. Off leaves only the material's own CastShadow. A wall with no material casts nothing.", category: "Extra Walls")]
	protected bool m_bCastShadowEnabled;

	RV_ECurtainSmokeWallReference GetWallReference() { return m_eWallReference; }
	float GetHorizontalOffset() { return m_fHorizontalOffset; }
	bool GetParticleContainmentEnabled() { return m_bParticleContainmentEnabled; }
	ResourceName GetMaterial() { return m_rMaterial; }
	bool GetEnabled() { return m_bEnabled; }
	bool GetBackingEnabled() { return m_bBackingEnabled; }
	bool GetCastShadowEnabled() { return m_bCastShadowEnabled; }
}

// The inner wall or one extra wall after resolution. Runtime consumes only
// this form; it never reads the authored containers directly.
class RV_PassThroughWall
{
	// "inner", or "extra_" plus the authored list index.
	string Label;
	RV_ECurtainSmokeWallReference WallReference;
	// Metres from the WallReference path; positive is inward.
	float HorizontalOffset;
	// Blank draws no visible mesh.
	ResourceName MaterialResource;
	bool ParticleContainmentEnabled;
	bool BackingEnabled;
	// The caster surface and far-shadow stand-ins of a wall with a material.
	bool CastShadowEnabled;

	static RV_PassThroughWall Create(
		string label,
		RV_ECurtainSmokeWallReference wallReference,
		float horizontalOffset,
		ResourceName materialResource,
		bool particleContainmentEnabled,
		bool backingEnabled,
		bool castShadowEnabled = true)
	{
		RV_PassThroughWall wall = new RV_PassThroughWall();
		wall.Label = label;
		wall.WallReference = wallReference;
		wall.HorizontalOffset = horizontalOffset;
		wall.MaterialResource = materialResource;
		wall.ParticleContainmentEnabled = particleContainmentEnabled;
		wall.BackingEnabled = backingEnabled;
		wall.CastShadowEnabled = castShadowEnabled;
		return wall;
	}

	// Signed distance from the authored boundary, positive outward. The inner
	// and outer paths sit at their own signed distances from that boundary.
	float ResolveBoundaryOffset(float innerPositionOffset, float outerBounds)
	{
		if (WallReference == RV_ECurtainSmokeWallReference.OUTER_WALL)
			return outerBounds - HorizontalOffset;
		return innerPositionOffset - HorizontalOffset;
	}

	bool Matches(notnull RV_PassThroughWall other)
	{
		return Label == other.Label && WallReference == other.WallReference && HorizontalOffset == other.HorizontalOffset
			&& MaterialResource == other.MaterialResource && ParticleContainmentEnabled == other.ParticleContainmentEnabled
			&& BackingEnabled == other.BackingEnabled && CastShadowEnabled == other.CastShadowEnabled;
	}
}
