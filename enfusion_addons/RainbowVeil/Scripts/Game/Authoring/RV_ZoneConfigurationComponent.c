// One authored zone owns its geometry and its settings. A per-match override is
// any other entity carrying settings components, selected by the play-zone
// provider; the zone never scans for overrides itself.

[ComponentEditorProps(category: "GameScripted/RainbowVeil", description: "Zone identity. Tune the zone through its Settings child; per-match overrides are entities the consuming mode selects.")]
class RV_ZoneConfigurationComponentClass : ScriptComponentClass
{
}

class RV_ZoneConfigurationComponent : ScriptComponent
{
	// Vector-tool authoring entities are editor/runtime entities but do not own
	// a physics or render object, so spatial world queries do not enumerate them.
	// Configuration components therefore maintain the narrow runtime registry.
	// Filtering by BaseWorld prevents stale Play/Stop instances from leaking into
	// the next loaded world even if engine teardown callbacks arrive late.
	protected static ref array<RV_ZoneConfigurationComponent> s_aRuntimeConfigurations = {};

	[Attribute("", UIWidgets.EditBox, "Stable play-zone identifier: lowercase ASCII letters/digits, with dashes or underscores after the first character. Zones are compiled when a consumer requests them.", category: "General")]
	protected string m_sZoneId;

	protected ref RV_ZoneSettings m_Settings;
	protected ref RV_ZoneSettings m_SelectedOverride;
	protected IEntity m_SelectedOverrideHost;

	override protected void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (s_aRuntimeConfigurations.Find(this) == -1)
			s_aRuntimeConfigurations.Insert(this);
	}

	override void OnDelete(IEntity owner)
	{
		int index = s_aRuntimeConfigurations.Find(this);
		if (index != -1)
			s_aRuntimeConfigurations.Remove(index);
		m_SelectedOverride = null;
		m_SelectedOverrideHost = null;
		super.OnDelete(owner);
	}

	static int CollectRegisteredConfigurations(BaseWorld world,
		notnull array<RV_ZoneConfigurationComponent> outConfigurations)
	{
		outConfigurations.Clear();
		for (int index = s_aRuntimeConfigurations.Count() - 1; index >= 0; index--)
		{
			RV_ZoneConfigurationComponent configuration = s_aRuntimeConfigurations[index];
			IEntity owner;
			if (configuration)
				owner = configuration.GetOwner();
			if (!owner || owner.IsDeleted())
			{
				s_aRuntimeConfigurations.Remove(index);
				continue;
			}
			if (world && owner.GetWorld() != world)
				continue;
			outConfigurations.Insert(configuration);
		}
		return outConfigurations.Count();
	}

	IEntity GetZoneOwner()
	{
		IEntity owner = GetOwner();
		if (owner && owner.IsDeleted())
			return null;
		return owner;
	}

	bool GetRulesEnabled()
	{
		return GetResolvedSettings().m_bRulesEnabled;
	}

	int GetLocalTickIntervalMs()
	{
		return GetResolvedSettings().m_iLocalTickIntervalMs;
	}

	int GetServerPlayerTickIntervalMs()
	{
		return GetResolvedSettings().m_iServerPlayerTickIntervalMs;
	}

	bool GetEnvironmentEnabled()
	{
		return GetResolvedSettings().m_bEnvironmentEnabled;
	}

	string GetZoneId() { return m_sZoneId; }

	// A path zone sets its own outer wall offset, which replaces Outer Bounds.
	float GetOuterBounds(RV_BoundarySettings boundary = null)
	{
		RV_PathZoneConfigurationComponent path = GetPathSettings();
		if (path)
			return path.GetOuterWallOffset();
		if (boundary)
			return boundary.m_fOuterBounds;
		// In Edit mode the freshly resolved boundary has no cached owner.
		RV_BoundarySettings resolvedBoundary = GetBoundarySettings();
		return resolvedBoundary.m_fOuterBounds;
	}

	// The closest a path zone's outer wall may stand to its boundary where two
	// stretches leave no room for the full offset. Zero for a zone whose outer
	// wall never stands closer than Outer Bounds.
	float GetOuterWallMinimum()
	{
		RV_PathZoneConfigurationComponent path = GetPathSettings();
		if (path)
			return path.GetMinimumOuterWallOffset();
		return 0;
	}

	protected RV_PathZoneConfigurationComponent GetPathSettings()
	{
		IEntity owner = GetZoneOwner();
		if (!owner)
			return null;
		return RV_PathZoneConfigurationComponent.Cast(owner.FindComponent(RV_PathZoneConfigurationComponent));
	}

	bool GetCurtainEnabled()
	{
		return GetCurtainSettings().m_bCurtainEnabled;
	}

	bool GetRoofEnabled()
	{
		return GetCurtainSettings().m_bRoofEnabled;
	}

	// Distance from the highest terrain or water on any curtain path up to the
	// one flat wall top plane. Not a wall height: the wall is taller wherever
	// the ground is lower.
	float GetMinimumClearanceAboveHighestTerrain()
	{
		return GetCurtainSettings().m_fMinimumClearanceAboveHighestTerrain;
	}

	bool GetInnerCurtainEnabled()
	{
		return GetInnerCurtainSettings().m_bInnerCurtainEnabled;
	}

	bool GetOuterCurtainEnabled()
	{
		return GetOuterCurtainSettings().m_bOuterCurtainEnabled;
	}

	bool GetOuterCurtainCollisionEnabled()
	{
		return GetOuterCurtainSettings().m_bOuterCurtainCollisionEnabled;
	}

	float GetInnerCurtainPositionOffset()
	{
		return GetInnerCurtainSettings().m_fInnerCurtainPositionOffset;
	}

	// The inner wall when it is enabled, or always for startup validation, then
	// every enabled extra wall in authored order. The layout orders them by
	// position. An extra wall keeps its authored list index in its label, so
	// disabling one leaves the others' log labels unchanged.
	void ResolvePassThroughWalls(notnull array<ref RV_PassThroughWall> outWalls, bool includeDisabledInner = false)
	{
		outWalls.Clear();
		RV_InnerCurtainSettings inner = GetInnerCurtainSettings();
		if (inner.m_bInnerCurtainEnabled || includeDisabledInner)
		{
			outWalls.Insert(RV_PassThroughWall.Create("inner", RV_ECurtainSmokeWallReference.INNER_WALL, 0,
				inner.m_rInnerCurtainMaterial, inner.m_bInnerCurtainParticleContainmentEnabled,
				inner.m_bInnerCurtainBackingEnabled));
		}

		RV_CurtainSettings curtain = GetCurtainSettings();
		if (!curtain.m_aExtraWalls)
			return;
		foreach (int index, RV_CurtainExtraWallConfiguration extraWall : curtain.m_aExtraWalls)
		{
			if (!extraWall || !extraWall.GetEnabled())
				continue;

			outWalls.Insert(RV_PassThroughWall.Create("extra_" + index, extraWall.GetWallReference(),
				extraWall.GetHorizontalOffset(), extraWall.GetMaterial(), extraWall.GetParticleContainmentEnabled(),
				extraWall.GetBackingEnabled(), extraWall.GetCastShadowEnabled()));
		}
	}

	ResourceName GetOuterCurtainMaterial()
	{
		return GetOuterCurtainSettings().m_rOuterCurtainMaterial;
	}

	// Optional effect groups: null when the resolved settings carry none.
	RV_ShadowCasterSettings GetShadowCaster() { return GetResolvedSettings().m_ShadowCaster; }
	RV_EnvironmentProbeSettings GetEnvironmentProbe() { return GetResolvedSettings().m_EnvironmentProbe; }
	RV_GlintsSettings GetGlints() { return GetResolvedSettings().m_Glints; }
	// The director treats null as "feature absent" rather than substituting defaults.
	RV_TornadoSettings GetTornado() { return GetResolvedSettings().m_Tornado; }
	RV_VisionDarkeningSettings GetVisionDarkening() { return GetResolvedSettings().m_VisionDarkening; }
	RV_ChromaticAberrationSettings GetChromaticAberration() { return GetResolvedSettings().m_ChromaticAberration; }
	RV_RadioRangeSettings GetRadioRange() { return GetResolvedSettings().m_RadioRange; }
	RV_BleedSettings GetBleed() { return GetResolvedSettings().m_Bleed; }
	RV_VehicleEffectsSettings GetVehicleEffects() { return GetResolvedSettings().m_VehicleEffects; }

	bool GetTornadoesEnabled()
	{
		RV_TornadoSettings effect = GetTornado();
		return effect && effect.m_bTornadoesEnabled;
	}

	RV_CurtainSmokeConfiguration GetCurtainSmoke()
	{
		RV_ZoneSettings settings = GetResolvedSettings();
		if (!settings.m_CurtainSmoke)
			settings.m_CurtainSmoke = RV_CurtainSmokeConfiguration.CreateRuntimeDefaults();
		return settings.m_CurtainSmoke;
	}

	bool GetRGBGroundLineEnabled()
	{
		RV_RGBGroundLineSettings line = GetCurtainSmoke().m_RGBGroundLine;
		return GetEnvironmentEnabled() && line && line.m_bEnabled && line.m_fTransparency < 1;
	}

	RV_GroundLineSettings GetGroundLine()
	{
		RV_ZoneSettings settings = GetResolvedSettings();
		if (!settings.m_GroundLine)
			settings.m_GroundLine = RV_GroundLineSettings.CreateRuntimeDefaults();
		return settings.m_GroundLine;
	}

	float GetCornerRoundness()
	{
		return Math.Clamp(GetBoundarySettings().m_fCornerRoundness, 0, 1);
	}

	// Treat this resolved snapshot as read-only, as with the typed getters.
	RV_ZoneSettings GetResolvedSettings()
	{
		if (m_SelectedOverride)
			return m_SelectedOverride;
#ifdef WORKBENCH
		if (SCR_Global.IsEditMode())
			return BuildBaseSettings();
#endif
		if (!m_Settings)
			m_Settings = BuildBaseSettings();
		return m_Settings;
	}

	void ReadAuthoredBoundary(IEntity overrideHost, out float roundness, out float outerBounds)
	{
		RV_ZoneSettings settings = BuildBaseSettings(RV_CurtainSettingsComponent);
		RV_ZoneSettings.ApplyOverrideHost(overrideHost, settings, RV_CurtainSettingsComponent);
		RV_BoundarySettings boundary = settings.m_Boundary;
		if (!boundary) boundary = RV_BoundarySettings.CreateRuntimeDefaults();
		roundness = Math.Clamp(boundary.m_fCornerRoundness, 0, 1);
		outerBounds = GetOuterBounds(boundary);
	}

	protected RV_ZoneSettings BuildBaseSettings(typename componentType = RV_SettingsComponent)
	{
		IEntity owner = GetZoneOwner();
		RV_ZoneSettingsEntity settingsEntity = RV_ZoneSettingsEntity.FindChild(owner);
		if (!settingsEntity)
			return RV_ZoneSettings.FromEntity(owner, componentType);
		RV_ZoneSettings settings = RV_ZoneSettings.FromEntity(settingsEntity, componentType);
		RV_ZoneSettings.ApplyEntity(owner, settings, true, componentType);
		return settings;
	}

	// A host can carry its own Settings child, be that child, or carry the
	// settings components directly. A zone's base Settings must never act as an
	// override.
	bool ValidateOverrideHost(IEntity host, out string failure)
	{
		failure = "";
		if (!host || host.IsDeleted())
		{
			failure = "override_host_missing";
			return false;
		}
		IEntity parent = host.GetParent();
		bool zoneSettings = RV_ZoneSettingsEntity.Cast(host) && parent
			&& parent.FindComponent(RV_ZoneConfigurationComponent);
		if (host == GetZoneOwner() || zoneSettings || host.FindComponent(RV_ZoneConfigurationComponent))
		{
			failure = "override_host_is_zone_base";
			return false;
		}
		return RV_ZoneSettingsEntity.ValidateChildren(host, failure);
	}

	IEntity GetSelectedOverrideHost()
	{
		if (m_SelectedOverrideHost && m_SelectedOverrideHost.IsDeleted())
			m_SelectedOverrideHost = null;
		return m_SelectedOverrideHost;
	}

	// Validate each authored matchup with the runtime's own settings and shape
	// resolution, without publishing a selection or retaining its overrides.
	bool ValidateCurtainForOverride(RV_CompiledVeilDescriptor veil, IEntity host, out string failure)
	{
		RV_ZoneSettings previousSettings = m_SelectedOverride;
		IEntity previousHost = m_SelectedOverrideHost;
		bool valid = SelectOverrideHost(host);
		// Edit mode rebuilds unselected settings on every getter. Keep one
		// resolved snapshot alive for the entire boundary validation.
		if (valid && !host) m_SelectedOverride = BuildBaseSettings();
		if (valid)
			valid = RV_CurtainLayoutResolver.ValidateAuthoredConfiguration(this, veil, failure)
				&& RV_VeilMotionComponent.ValidateMotion(veil, this, failure);
		else
			failure = "invalid_override_host";
		// The RGB ground line is fitted once per zone and never rebuilt, so a
		// veil that moves cannot carry it.
		if (valid && GetRGBGroundLineEnabled() && veil && veil.HasMotion())
		{
			failure = "rgb_ground_line_requires_static_veil";
			valid = false;
		}
		m_SelectedOverride = previousSettings;
		m_SelectedOverrideHost = previousHost;
		if (valid && veil && veil.m_MovingWall)
			valid = ValidateLinkedWall(veil.m_MovingWall, failure);
		return valid;
	}

	// A path zone's moving wall runs as its own zone under its own Settings,
	// moved every frame, which a native blocking collider cannot follow.
	protected static bool ValidateLinkedWall(notnull RV_CompiledVeilDescriptor wall, out string failure)
	{
		RV_StraightWallPathEntity path = RV_StraightWallPathEntity.Cast(wall.m_MotionEntity);
		IEntity owner;
		if (path)
			owner = path.GetStraightWall();
		RV_ZoneConfigurationComponent configuration;
		if (owner)
			configuration = RV_ZoneConfigurationComponent.Cast(owner.FindComponent(RV_ZoneConfigurationComponent));
		if (!configuration)
		{
			failure = "linked_wall_configuration_unavailable";
			return false;
		}
		if (configuration.GetCurtainEnabled() && configuration.GetOuterCurtainCollisionEnabled()
			&& !configuration.GetOuterCurtainSettings().m_bSoftContactEnabled)
		{
			failure = "linked_wall:native_collision_unsupported:enable_soft_contact_or_disable_outer_curtain_collision";
			return false;
		}
		if (configuration.ValidateCurtainForOverride(wall, null, failure))
			return true;
		failure = "linked_wall:" + failure;
		return false;
	}

	// Called by the play-zone provider before it publishes the settings change.
	// A null host clears the override.
	bool SelectOverrideHost(IEntity host)
	{
		if (!host)
		{
			m_SelectedOverride = null;
			m_SelectedOverrideHost = null;
			return true;
		}
		string failure;
		if (!ValidateOverrideHost(host, failure))
			return false;
		// Resolve from fresh authoring data. A selected override must never write
		// through to the cached base or leak values into the next selection.
		m_SelectedOverride = BuildBaseSettings();
		RV_ZoneSettings.ApplyOverrideHost(host, m_SelectedOverride);
		m_SelectedOverrideHost = host;
		return true;
	}

	protected RV_BoundarySettings GetBoundarySettings()
	{
		RV_ZoneSettings settings = GetResolvedSettings();
		if (!settings.m_Boundary)
			settings.m_Boundary = RV_BoundarySettings.CreateRuntimeDefaults();
		return settings.m_Boundary;
	}

	protected RV_CurtainSettings GetCurtainSettings()
	{
		RV_ZoneSettings settings = GetResolvedSettings();
		if (!settings.m_Curtain)
			settings.m_Curtain = RV_CurtainSettings.CreateRuntimeDefaults();
		return settings.m_Curtain;
	}

	protected RV_InnerCurtainSettings GetInnerCurtainSettings()
	{
		RV_ZoneSettings settings = GetResolvedSettings();
		if (!settings.m_InnerCurtain)
			settings.m_InnerCurtain = RV_InnerCurtainSettings.CreateRuntimeDefaults();
		return settings.m_InnerCurtain;
	}

	RV_OuterCurtainSettings GetOuterCurtainSettings()
	{
		RV_ZoneSettings settings = GetResolvedSettings();
		if (!settings.m_OuterCurtain)
			settings.m_OuterCurtain = RV_OuterCurtainSettings.CreateRuntimeDefaults();
		return settings.m_OuterCurtain;
	}
}
