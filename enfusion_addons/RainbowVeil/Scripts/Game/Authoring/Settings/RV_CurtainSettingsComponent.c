[ComponentEditorProps(category: "GameScripted/RainbowVeil/Settings", description: "General, roof, inner, outer and extra curtain wall settings. Inner faces the play area; outer faces away from it. Override only the properties that differ.")]
class RV_CurtainSettingsComponentClass : RV_SettingsComponentClass
{
}

class RV_CurtainSettingsComponent : RV_SettingsComponent
{
	[Attribute("0", UIWidgets.Slider, "Round the corners controlled by the zone's Vector Tool points. 0 keeps sharp corners; 1 rounds up to halfway along each adjoining edge. The rounded outline remains the shared boundary used by walls, smoke and rules.", "0 1 0.01", category: "Boundary")]
	protected float m_fCornerRoundness;

	[Attribute("40", UIWidgets.EditBox, "Canonical horizontal distance from the authored inner boundary to logical Outer Bounds, in metres. Percentage-based rules always derive from this value; Outer Wall is drawn at this distance.", "0.1 100000 0.1", category: "Boundary")]
	protected float m_fOuterBounds;

	[Attribute("1", UIWidgets.CheckBox, "Enable the physical inner, outer and extra walls and the optional roof: visible meshes, collision and object occluders. Turning this off preserves the logical boundary, rules and environmental effects, which still use the configured curtain paths and heights. Smoke is no longer contained by absent walls or roof.", category: "General")]
	protected bool m_bCurtainEnabled;

	[Attribute("0", UIWidgets.CheckBox, "Contain particles with a completely invisible roof between the inner and outer curtain paths at their shared top height. Uses only the Foliage collision layer, casts no shadow and leaves characters, vehicles and projectiles passable. Requires Curtain Enabled; independent of wall materials, smoke emission and the environment shadow caster.", category: "General")]
	protected bool m_bRoofEnabled;

	[Attribute("6", UIWidgets.EditBox, "Minimum distance, in metres, from the highest terrain, lake/river bound or nominal ocean level found on any curtain path up to the wall top. Every curtain top is one completely flat plane at that highest point plus this value; the ground is read only to find the highest point and the top never follows it. Occluders and collision follow the walls.", "-10000 10000 0.1", category: "General")]
	protected float m_fMinimumClearanceAboveHighestTerrain;

	[Attribute("1", UIWidgets.CheckBox, "Draw the pass-through inner wall on the authored polygon boundary plus the signed position trim.", category: "Inner Curtain")]
	protected bool m_bInnerCurtainEnabled;

	[Attribute("0", UIWidgets.EditBox, "Signed trim from the authored inner boundary to the inner curtain reference path, in metres. Positive moves outward; negative moves inward. The inner wall sits on this path and extra walls that reference the inner wall are offset from it. It remains the wall-relative smoke and annulus reference whether or not the inner wall is drawn.", "-500 500 0.1", category: "Inner Curtain")]
	protected float m_fInnerCurtainPositionOffset;

	[Attribute("{B0255D39AD19F663}Materials/RainbowVeil/RV_BoundaryCurtainVariant1.emat", UIWidgets.ResourceNamePicker, "Material drawn on the inner wall. Leave blank for a wall with no visible mesh.", "emat", category: "Inner Curtain")]
	protected ResourceName m_rInnerCurtainMaterial;

	[Attribute("1", UIWidgets.CheckBox, "Use the inner wall's own mesh for particle containment on the Foliage collision layer. Independent of smoke emission, material and object occlusion; characters, vehicles and projectiles remain passable.", category: "Inner Curtain")]
	protected bool m_bInnerCurtainParticleContainmentEnabled;

	[Attribute("1", UIWidgets.CheckBox, "Draw the skin facing away from the play area as well as the one facing it. Collision always uses the whole wall.", category: "Inner Curtain")]
	protected bool m_bInnerCurtainBackingEnabled;

	[Attribute("1", UIWidgets.CheckBox, "Draw Outer Wall at Outer Bounds.", category: "Outer Curtain")]
	protected bool m_bOuterCurtainEnabled;

	[Attribute("1", UIWidgets.CheckBox, "Enable outer-wall contact. With Soft Contact it is scripted push and damage without a collider. Otherwise straight walls use native 5 m boxes, and closed walls use their 0.05 m mesh. The inner and extra walls remain passable.", category: "Outer Curtain")]
	protected bool m_bOuterCurtainCollisionEnabled;

	[Attribute("0", UIWidgets.CheckBox, "Replace the outer-wall collider with a local lift field and one shove per contact for characters, vehicles and bodies with a BuoyancyComponent. Shove randomness is configurable below; upward lift retains +/-10% direction offsets. Force strength is preserved. Lift direction holds from field entry until the next hit. Bullets and other loose objects pass through. Crossing behind the wall remains instantly lethal. A closed zone must have no motion modifier: it advances in whole publications and supplies no closing speed.", category: "Outer Curtain - Contact")]
	protected bool m_bSoftContactEnabled;

	[Attribute("1", UIWidgets.EditBox, "Start the rebound this many metres ahead of the visible outer wall face. Contact also anticipates one movement step from closing speed. The lethal boundary remains at the outer wall reference line.", "0 20 0.1", category: "Outer Curtain - Contact")]
	protected float m_fContactLeadDistance;

	[Attribute("25", UIWidgets.EditBox, "Distance inward from the outer curtain where gravity starts weakening. Must fit inside Outer Bounds minus Inner Curtain Position Offset and exceed Liftoff Distance.", "0.1 1000 0.1", category: "Outer Curtain - Contact")]
	protected float m_fGravityStartDistance;
	[Attribute("14", UIWidgets.EditBox, "Distance inward from the outer curtain where dynamic lift starts. Inside this line net gravity is zero or upward. Outside it, gravity uses the fixed Approach Gravity Scale. Must exceed the wall half-thickness plus Contact Lead Distance and be less than Gravity Start Distance.", "0.1 1000 0.1", category: "Outer Curtain - Contact")]
	protected float m_fLiftoffDistance;
	[Attribute("0.01", UIWidgets.Slider, "Fixed downward gravity before liftoff, as a fraction of normal gravity. 0.01 means 1% gravity. Keep positive to retain ground contact. Returning bodies use this strength once outside Liftoff Distance.", "0.001 1 0.001", category: "Outer Curtain - Contact")]
	protected float m_fApproachGravityScale;
	[Attribute("2", UIWidgets.EditBox, "Distance after field entry over which normal gravity fades linearly to Approach Gravity Scale. The remaining approach zone has fixed strength. Must fit between Gravity Start Distance and Liftoff Distance.", "0.1 1000 0.1", category: "Outer Curtain - Contact")]
	protected float m_fGravityEntryFadeDistance;
	[Attribute("0.1", UIWidgets.Slider, "Continuous horizontal acceleration in m/s squared: positive pushes away from the wall, negative pulls toward it. Zero at Liftoff Distance, increasing linearly to this value at the wall. Uses mass-scaled force so all bodies receive the same acceleration. Zero disables it. Does not depend on contact or crossing events. The shove adds the speed a pull takes from the rebound before liftoff.", "-10 10 0.01", category: "Outer Curtain - Contact")]
	protected float m_fDriftAcceleration;
	[Attribute("1.5", UIWidgets.EditBox, "Target lower-bound clearance at wall contact for characters and loose buoyant bodies; vehicles use Vehicle Lift Height. Inside liftoff, current clearance, vertical velocity and speed relative to the wall recalculate lift each physics update. Inward lift can only increase. Outward lift can increase or decrease but never creates net downward gravity. Moving bodies do not become reference surfaces.", "0.1 10 0.1", category: "Outer Curtain - Contact")]
	protected float m_fLiftHeight;
	[Attribute("2", UIWidgets.EditBox, "Target vehicle clearance at the wall. Uses the same dynamic gravity calculation as Lift Height, independently at each vehicle lift point. Does not change character or loose buoyant body lift.", "0.1 10 0.1", category: "Outer Curtain - Contact")]
	protected float m_fVehicleLiftHeight;
	[Attribute("10", UIWidgets.EditBox, "Maximum predicted flight time for the single calculated shove, seconds. Rebounds at 90% of closing speed relative to the wall, increasing speed only when needed for this time limit. Aims halfway between liftoff and field start at the current terrain/water surface, using lowest-bound clearance, zero net gravity inside liftoff and fixed weak gravity beyond. Dynamic lift, native drag, rotation and collisions can change the actual landing. This does not time or clamp the flight.", "0.1 30 0.1", category: "Outer Curtain - Contact")]
	protected float m_fPushMaxFlightSeconds;
	[Attribute("0.1", UIWidgets.Slider, "Random horizontal heading for each shove. 0 keeps the calculated heading; 1 allows the full +/-180 degrees. Intermediate values scale that angle, so 0.1 allows +/-18 degrees. Independent of vertical randomness; total shove strength is preserved.", "0 1 0.01", category: "Outer Curtain - Contact")]
	protected float m_fShoveHorizontalRandomness;
	[Attribute("0.1", UIWidgets.Slider, "Random vertical elevation for each shove. 0 keeps the calculated elevation; 1 allows anything from straight down (-90 degrees) to straight up (+90 degrees). Intermediate values widen from the calculated elevation toward those limits. Independent of horizontal randomness; total shove strength is preserved.", "0 1 0.01", category: "Outer Curtain - Contact")]
	protected float m_fShoveVerticalRandomness;

	[Attribute("0.1", UIWidgets.EditBox, "Fraction of maximum health removed on contact with the safe side of the outer wall. A new touch hits immediately; remaining in contact repeats at the 50 ms target cadence. Trapped subjects die rapidly. Vehicles and occupants also receive native crash damage based on closing speed. Crossing behind the wall still kills instantly. Zero disables this fixed contact hit only; independent of Rules Enabled.", "0 1 0.01", category: "Outer Curtain - Contact")]
	protected float m_fContactDamageFraction;

	[Attribute("{586B5A2044A2CE5B}Sounds/Structures/BuildingParts/Electrical/TransmitterControlPanel_02/Structures_TransmitterControlPanel_02_Sparks.acp", UIWidgets.ResourceNamePicker, "Spatial sound project for each soft contact damage hit. Remaining trapped produces repeated, overlapping zaps at the damage cadence. Leave blank to disable.", "acp", category: "Outer Curtain - Sound")]
	protected ResourceName m_rWallContactSoundProject;

	[Attribute("SOUND_SPARKLES", UIWidgets.EditBox, "Event in Contact Sound Project. The default is the base-game electrical spark burst.", category: "Outer Curtain - Sound")]
	protected string m_sWallContactSoundEvent;

	[Attribute("{E59C77F94B1AE155}Sounds/Character/Character_Jump_Landing.acp", UIWidgets.ResourceNamePicker, "Spatial sound project when a character, including a vehicle occupant, dies after crossing behind the outer wall. Leave blank to disable.", "acp", category: "Outer Curtain - Sound")]
	protected ResourceName m_rWallDeathSoundProject;

	[Attribute("SOUND_BODYFALL_TERMINAL", UIWidgets.EditBox, "Event in Death Sound Project. The default combines the base-game bone breaks and fatal body impact.", category: "Outer Curtain - Sound")]
	protected string m_sWallDeathSoundEvent;

	[Attribute("{8E3D72C1A64F9B05}Materials/RainbowVeil/RV_BoundaryCurtainVariant2.emat", UIWidgets.ResourceNamePicker, "Material drawn on Outer Wall. Leave blank for no visible mesh. Ordinary collision is independently controlled.", "emat", category: "Outer Curtain")]
	protected ResourceName m_rOuterCurtainMaterial;

	[Attribute("{0BDC7455F836B8AC}Materials/RainbowVeil/RV_BoundaryCurtainRainbow.emat", UIWidgets.ResourceNamePicker, "Material drawn on the wall a Movement Path moves through a path zone. Leave blank for no visible mesh; the wall still pushes and kills.", "emat", category: "Path Moving Wall")]
	protected ResourceName m_rMovingWallMaterial;

	[Attribute("", UIWidgets.Object, "Extra pass-through walls, each placed from the inner or the outer wall path with its own material, particle containment and backing. A populated list replaces the inherited list on a polygon or playlist override; author a wall disabled there to drop the inherited ones.", category: "Extra Walls")]
	protected ref array<ref RV_CurtainExtraWallConfiguration> m_aExtraWalls;

	override void ApplyTo(notnull RV_ZoneSettings settings)
	{
		ApplyBoundary(settings);
		ApplyCurtain(settings);
		ApplyInnerCurtain(settings);
		ApplyOuterCurtain(settings);
	}

	protected void ApplyBoundary(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_Boundary != null);
		RV_BoundarySettings values = settings.m_Boundary;
		if (!inherited)
			values = RV_BoundarySettings.CreateRuntimeDefaults();
		if (ShouldApply("m_fCornerRoundness", inherited))
			values.m_fCornerRoundness = m_fCornerRoundness;
		if (ShouldApply("m_fOuterBounds", inherited))
			values.m_fOuterBounds = m_fOuterBounds;
		if (ShouldCommitGroup())
			settings.m_Boundary = values;
	}

	protected void ApplyCurtain(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_Curtain != null);
		RV_CurtainSettings values = settings.m_Curtain;
		if (!inherited)
			values = RV_CurtainSettings.CreateRuntimeDefaults();
		if (ShouldApply("m_bCurtainEnabled", inherited))
			values.m_bCurtainEnabled = m_bCurtainEnabled;
		if (ShouldApply("m_bRoofEnabled", inherited))
			values.m_bRoofEnabled = m_bRoofEnabled;
		if (ShouldApply("m_fMinimumClearanceAboveHighestTerrain", inherited))
			values.m_fMinimumClearanceAboveHighestTerrain = m_fMinimumClearanceAboveHighestTerrain;
		if (ShouldApply("m_aExtraWalls", inherited))
			values.m_aExtraWalls = m_aExtraWalls;
		if (ShouldCommitGroup())
			settings.m_Curtain = values;
	}

	protected void ApplyInnerCurtain(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_InnerCurtain != null);
		RV_InnerCurtainSettings values = settings.m_InnerCurtain;
		if (!inherited)
			values = RV_InnerCurtainSettings.CreateRuntimeDefaults();
		if (ShouldApply("m_bInnerCurtainEnabled", inherited))
			values.m_bInnerCurtainEnabled = m_bInnerCurtainEnabled;
		if (ShouldApply("m_fInnerCurtainPositionOffset", inherited))
			values.m_fInnerCurtainPositionOffset = m_fInnerCurtainPositionOffset;
		if (ShouldApply("m_rInnerCurtainMaterial", inherited))
			values.m_rInnerCurtainMaterial = m_rInnerCurtainMaterial;
		if (ShouldApply("m_bInnerCurtainParticleContainmentEnabled", inherited))
			values.m_bInnerCurtainParticleContainmentEnabled = m_bInnerCurtainParticleContainmentEnabled;
		if (ShouldApply("m_bInnerCurtainBackingEnabled", inherited))
			values.m_bInnerCurtainBackingEnabled = m_bInnerCurtainBackingEnabled;
		if (ShouldCommitGroup())
			settings.m_InnerCurtain = values;
	}

	protected void ApplyOuterCurtain(notnull RV_ZoneSettings settings)
	{
		bool inherited = BeginGroup(settings.m_OuterCurtain != null);
		RV_OuterCurtainSettings values = settings.m_OuterCurtain;
		if (!inherited)
			values = RV_OuterCurtainSettings.CreateRuntimeDefaults();
		if (ShouldApply("m_bOuterCurtainEnabled", inherited))
			values.m_bOuterCurtainEnabled = m_bOuterCurtainEnabled;
		if (ShouldApply("m_bOuterCurtainCollisionEnabled", inherited))
			values.m_bOuterCurtainCollisionEnabled = m_bOuterCurtainCollisionEnabled;
		if (ShouldApply("m_bSoftContactEnabled", inherited))
			values.m_bSoftContactEnabled = m_bSoftContactEnabled;
		if (ShouldApply("m_fContactLeadDistance", inherited))
			values.m_fContactLeadDistance = m_fContactLeadDistance;
		if (ShouldApply("m_fGravityStartDistance", inherited))
			values.m_fGravityStartDistance = m_fGravityStartDistance;
		if (ShouldApply("m_fLiftoffDistance", inherited))
			values.m_fLiftoffDistance = m_fLiftoffDistance;
		if (ShouldApply("m_fApproachGravityScale", inherited))
			values.m_fApproachGravityScale = m_fApproachGravityScale;
		if (ShouldApply("m_fGravityEntryFadeDistance", inherited))
			values.m_fGravityEntryFadeDistance = m_fGravityEntryFadeDistance;
		if (ShouldApply("m_fDriftAcceleration", inherited))
			values.m_fDriftAcceleration = m_fDriftAcceleration;
		if (ShouldApply("m_fLiftHeight", inherited))
			values.m_fLiftHeight = m_fLiftHeight;
		if (ShouldApply("m_fVehicleLiftHeight", inherited))
			values.m_fVehicleLiftHeight = m_fVehicleLiftHeight;
		if (ShouldApply("m_fPushMaxFlightSeconds", inherited))
			values.m_fPushMaxFlightSeconds = m_fPushMaxFlightSeconds;
		if (ShouldApply("m_fShoveHorizontalRandomness", inherited))
			values.m_fShoveHorizontalRandomness = m_fShoveHorizontalRandomness;
		if (ShouldApply("m_fShoveVerticalRandomness", inherited))
			values.m_fShoveVerticalRandomness = m_fShoveVerticalRandomness;
		if (ShouldApply("m_fContactDamageFraction", inherited))
			values.m_fContactDamageFraction = m_fContactDamageFraction;
		if (ShouldApply("m_rWallContactSoundProject", inherited))
			values.m_rWallContactSoundProject = m_rWallContactSoundProject;
		if (ShouldApply("m_sWallContactSoundEvent", inherited))
			values.m_sWallContactSoundEvent = m_sWallContactSoundEvent;
		if (ShouldApply("m_rWallDeathSoundProject", inherited))
			values.m_rWallDeathSoundProject = m_rWallDeathSoundProject;
		if (ShouldApply("m_sWallDeathSoundEvent", inherited))
			values.m_sWallDeathSoundEvent = m_sWallDeathSoundEvent;
		if (ShouldApply("m_rOuterCurtainMaterial", inherited))
			values.m_rOuterCurtainMaterial = m_rOuterCurtainMaterial;
		if (ShouldApply("m_rMovingWallMaterial", inherited))
			values.m_rMovingWallMaterial = m_rMovingWallMaterial;
		if (ShouldCommitGroup())
			settings.m_OuterCurtain = values;
	}
}
