// Runtime value objects filled by the settings components for the zone
// defaults and playlist overrides; nothing authors them. CreateRuntimeDefaults
// supplies a group that no settings component filled.

class RV_BoundarySettings
{
	float m_fCornerRoundness;
	float m_fOuterBounds;

	static RV_BoundarySettings CreateRuntimeDefaults()
	{
		RV_BoundarySettings settings = new RV_BoundarySettings();
		settings.m_fOuterBounds = 40;
		return settings;
	}
}

class RV_CurtainSettings
{
	bool m_bCurtainEnabled;
	bool m_bRoofEnabled;

	// The wall top is one flat plane this far above the highest terrain or
	// water on any curtain path. It is a clearance, not a wall height.
	float m_fMinimumClearanceAboveHighestTerrain;

	// Absent or empty means no extra walls.
	ref array<ref RV_CurtainExtraWallConfiguration> m_aExtraWalls;

	static RV_CurtainSettings CreateRuntimeDefaults()
	{
		RV_CurtainSettings settings = new RV_CurtainSettings();
		settings.m_bCurtainEnabled = true;
		settings.m_fMinimumClearanceAboveHighestTerrain = 6;
		return settings;
	}
}

class RV_InnerCurtainSettings
{
	bool m_bInnerCurtainEnabled;

	float m_fInnerCurtainPositionOffset;

	// Blank draws no visible mesh.
	ResourceName m_rInnerCurtainMaterial;

	bool m_bInnerCurtainParticleContainmentEnabled;

	bool m_bInnerCurtainBackingEnabled;

	static RV_InnerCurtainSettings CreateRuntimeDefaults()
	{
		RV_InnerCurtainSettings settings = new RV_InnerCurtainSettings();
		settings.m_bInnerCurtainEnabled = true;
		settings.m_rInnerCurtainMaterial = "{B0255D39AD19F663}Materials/RainbowVeil/RV_BoundaryCurtainVariant1.emat";
		settings.m_bInnerCurtainParticleContainmentEnabled = true;
		settings.m_bInnerCurtainBackingEnabled = true;
		return settings;
	}
}

class RV_OuterCurtainSettings
{
	bool m_bOuterCurtainEnabled;

	bool m_bOuterCurtainCollisionEnabled;
	bool m_bSoftContactEnabled;
	float m_fContactLeadDistance;
	float m_fGravityStartDistance;
	float m_fLiftoffDistance;
	float m_fApproachGravityScale;
	float m_fGravityEntryFadeDistance;
	float m_fDriftAcceleration;
	float m_fLiftHeight;
	float m_fVehicleLiftHeight;
	float m_fPushMaxFlightSeconds;
	float m_fMovingWallPushFraction;
	float m_fShoveHorizontalRandomness;
	float m_fShoveVerticalRandomness;
	float m_fContactDamageFraction;
	ResourceName m_rWallContactSoundProject;
	string m_sWallContactSoundEvent;
	ResourceName m_rWallDeathSoundProject;
	string m_sWallDeathSoundEvent;

	// Blank draws no visible mesh; collision is independent.
	ResourceName m_rOuterCurtainMaterial;
	// Drawn on the wall a Movement Path moves through a path zone.
	ResourceName m_rMovingWallMaterial;

	// Shape policy, not an authored setting. Rendering, occlusion and collision
	// all use the same centred wall thickness.
	static float ResolveThickness(RV_ZoneShape shape)
	{
		if (shape && shape.HasOpenBoundary())
			return 5;
		return 0.05;
	}

	float GetContactDistance(RV_ZoneShape shape)
	{
		return ResolveThickness(shape) * 0.5 + m_fContactLeadDistance;
	}

	static RV_OuterCurtainSettings CreateRuntimeDefaults()
	{
		RV_OuterCurtainSettings settings = new RV_OuterCurtainSettings();
		settings.m_bOuterCurtainEnabled = true;
		settings.m_bOuterCurtainCollisionEnabled = true;
		settings.m_bSoftContactEnabled = false;
		settings.m_fContactLeadDistance = 0.5;
		settings.m_fGravityStartDistance = 25;
		settings.m_fLiftoffDistance = 14;
		settings.m_fApproachGravityScale = 0.01;
		settings.m_fGravityEntryFadeDistance = 2;
		settings.m_fDriftAcceleration = 0.1;
		settings.m_fLiftHeight = 1.5;
		settings.m_fVehicleLiftHeight = 2;
		settings.m_fPushMaxFlightSeconds = 10;
		settings.m_fMovingWallPushFraction = 0.25;
		settings.m_fShoveHorizontalRandomness = 0.1;
		settings.m_fShoveVerticalRandomness = 0.1;
		settings.m_fContactDamageFraction = 0.1;
		settings.m_rWallContactSoundProject = "{586B5A2044A2CE5B}Sounds/Structures/BuildingParts/Electrical/TransmitterControlPanel_02/Structures_TransmitterControlPanel_02_Sparks.acp";
		settings.m_sWallContactSoundEvent = "SOUND_SPARKLES";
		settings.m_rWallDeathSoundProject = "{E59C77F94B1AE155}Sounds/Character/Character_Jump_Landing.acp";
		settings.m_sWallDeathSoundEvent = "SOUND_BODYFALL_TERMINAL";
		settings.m_rOuterCurtainMaterial = "{8E3D72C1A64F9B05}Materials/RainbowVeil/RV_BoundaryCurtainVariant2.emat";
		settings.m_rMovingWallMaterial = "{0BDC7455F836B8AC}Materials/RainbowVeil/RV_BoundaryCurtainRainbow.emat";
		return settings;
	}

	bool IsLiftValid(RV_ZoneShape shape, float curtainWidth, out string failureReason = "")
	{
		failureReason = "";
		if (!(m_fContactLeadDistance >= 0))
			failureReason = string.Format("Contact Lead Distance is %1 m; it must be at least 0 m", m_fContactLeadDistance);
		else if (!(m_fLiftoffDistance > GetContactDistance(shape)))
			failureReason = string.Format("Liftoff Distance is %1 m; it must exceed wall half-thickness (%2 m) + Contact Lead Distance (%3 m) = %4 m", m_fLiftoffDistance, ResolveThickness(shape) * 0.5, m_fContactLeadDistance, GetContactDistance(shape));
		else if (!(m_fGravityStartDistance > m_fLiftoffDistance))
			failureReason = string.Format("Gravity Start Distance is %1 m; it must exceed Liftoff Distance (%2 m)", m_fGravityStartDistance, m_fLiftoffDistance);
		else if (!(curtainWidth >= m_fGravityStartDistance))
			failureReason = string.Format("Gravity Start Distance is %1 m; it must fit within curtain width %2 m (Outer Bounds - Inner Curtain Position Offset)", m_fGravityStartDistance, curtainWidth);
		else if (!(m_fApproachGravityScale > 0 && m_fApproachGravityScale <= 1))
			failureReason = string.Format("Approach Gravity Scale is %1; it must be greater than 0 and at most 1", m_fApproachGravityScale);
		else if (!(m_fGravityEntryFadeDistance > 0))
			failureReason = string.Format("Gravity Entry Fade Distance is %1 m; it must be greater than 0 m", m_fGravityEntryFadeDistance);
		else if (!(m_fGravityEntryFadeDistance <= m_fGravityStartDistance - m_fLiftoffDistance))
			failureReason = string.Format("Gravity Entry Fade Distance is %1 m; it must fit between Gravity Start Distance (%2 m) and Liftoff Distance (%3 m), a gap of approximately %4 m. Reduce the fade distance or increase that gap", m_fGravityEntryFadeDistance, m_fGravityStartDistance, m_fLiftoffDistance, m_fGravityStartDistance - m_fLiftoffDistance);
		else if (!(m_fLiftHeight > 0))
			failureReason = string.Format("Lift Height is %1 m; it must be greater than 0 m", m_fLiftHeight);
		else if (!(m_fVehicleLiftHeight > 0))
			failureReason = string.Format("Vehicle Lift Height is %1 m; it must be greater than 0 m", m_fVehicleLiftHeight);
		else if (!(m_fPushMaxFlightSeconds > 0))
			failureReason = string.Format("Push Max Flight Seconds is %1 s; it must be greater than 0 s", m_fPushMaxFlightSeconds);
		else if (!(m_fMovingWallPushFraction >= 0 && m_fMovingWallPushFraction <= 1))
			failureReason = "Moving Wall Push Fraction must be between 0 and 1";
		else if (!(m_fShoveHorizontalRandomness >= 0 && m_fShoveHorizontalRandomness <= 1))
			failureReason = "Shove Horizontal Randomness must be between 0 and 1";
		else if (!(m_fShoveVerticalRandomness >= 0 && m_fShoveVerticalRandomness <= 1))
			failureReason = "Shove Vertical Randomness must be between 0 and 1";
		if (failureReason.IsEmpty())
			return true;
		failureReason = "Settings > Curtain > Outer Curtain - Contact: " + failureReason;
		return false;
	}
}

class RV_GroundLineSettings
{
	bool m_bGroundLineEnabled;

	float m_fGroundLineSegmentLength;

	float m_fGroundLineTerrainOffset;

	float m_fGroundLineWidth;

	ref Color m_GroundLineColor;

	int m_iMaximumGroundLineSegments;

	static RV_GroundLineSettings CreateRuntimeDefaults()
	{
		RV_GroundLineSettings settings = new RV_GroundLineSettings();
		settings.m_bGroundLineEnabled = true;
		settings.m_fGroundLineSegmentLength = 2;
		settings.m_fGroundLineTerrainOffset = 0.05;
		settings.m_fGroundLineWidth = 0.5;
		settings.m_GroundLineColor = new Color(0.706, 0.314, 1, 1);
		settings.m_iMaximumGroundLineSegments = 4096;
		return settings;
	}
}
