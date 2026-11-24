// Runtime settings collected from the Settings entity and grouped components.
class RV_ZoneSettings
{
	static const ResourceName SHARED_DEFAULTS = "{52D07498F34648C6}Prefabs/Authoring/RV_DefaultSettings.et";
	// Masters gate their consumers without overwriting individual feature values.
	bool m_bRulesEnabled = true;
	bool m_bEnvironmentEnabled = true;
	float m_fWallParticleRange;
	// One interval per membership lane with more than one consumer, so the
	// consumers of a lane can share its pass.
	int m_iLocalTickIntervalMs = 50;
	int m_iServerPlayerTickIntervalMs = 250;
	ref RV_BoundarySettings m_Boundary;
	ref RV_CurtainSettings m_Curtain;
	ref RV_InnerCurtainSettings m_InnerCurtain;
	ref RV_OuterCurtainSettings m_OuterCurtain;
	ref RV_GroundLineSettings m_GroundLine;
	ref RV_CurtainSmokeConfiguration m_CurtainSmoke;
	ref RV_ShadowCasterSettings m_ShadowCaster;
	ref RV_EnvironmentProbeSettings m_EnvironmentProbe;
	ref RV_GlintsSettings m_Glints;
	ref RV_TornadoSettings m_Tornado;
	ref RV_VisionDarkeningSettings m_VisionDarkening;
	ref RV_ChromaticAberrationSettings m_ChromaticAberration;
	ref RV_RadioRangeSettings m_RadioRange;
	ref RV_BleedSettings m_Bleed;
	ref RV_VehicleEffectsSettings m_VehicleEffects;

	static RV_ZoneSettings FromEntity(IEntity owner, typename componentType = RV_SettingsComponent)
	{
		RV_ZoneSettings settings = new RV_ZoneSettings();
		ApplyEntity(owner, settings, false, componentType);
		return settings;
	}

	static void ApplyEntity(IEntity owner, notnull RV_ZoneSettings settings, bool overridesOnly = false, typename componentType = RV_SettingsComponent)
	{
		if (!owner)
			return;
		// Keep the resource alive while its component and nested sources
		// delimit the authored override chain. The Settings entity has no
		// fields of its own.
		Resource defaultsResource;
		IEntitySource defaults;
		if (RV_ZoneSettingsEntity.Cast(owner) && overridesOnly)
		{
			defaultsResource = Resource.Load(SHARED_DEFAULTS);
			if (defaultsResource && defaultsResource.IsValid())
				defaults = defaultsResource.GetResource().ToEntitySource();
		}
		array<Managed> components = {};
		owner.FindComponents(componentType, components);
		foreach (Managed entry : components)
		{
			RV_SettingsComponent component = RV_SettingsComponent.Cast(entry);
			if (!component)
				continue;
			if (overridesOnly)
				component.ApplyOverridesTo(settings, FindComponentSource(defaults, component.Type().ToString()));
			else
				component.ApplyTo(settings);
		}
	}

	static void ApplyOverrideHost(IEntity host, notnull RV_ZoneSettings settings, typename componentType = RV_SettingsComponent)
	{
		RV_ZoneSettingsEntity child = RV_ZoneSettingsEntity.FindChild(host);
		if (child)
			ApplyEntity(child, settings, true, componentType);
		// Explicit components on an existing host retain their precedence over
		// the neutral Settings child newly inherited from the matchup starter.
		ApplyEntity(host, settings, true, componentType);
	}

	protected static BaseContainer FindComponentSource(IEntitySource source, string className)
	{
		if (!source)
			return null;
		for (int index = 0; index < source.GetComponentCount(); index++)
		{
			IEntityComponentSource component = source.GetComponent(index);
			if (component.GetClassName() == className)
				return component;
		}
		return null;
	}
}
