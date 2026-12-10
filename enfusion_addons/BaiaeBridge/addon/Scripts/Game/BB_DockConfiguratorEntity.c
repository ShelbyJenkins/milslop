[EntityEditorProps(category: "GameScripted/Baiae Bridge", description: "Place one before Play to configure all docks. Its Mooring, Hinge and Flooding components apply authored overrides. Explicit dock and derived-prefab values win; revert them to inherit. Each dock captures settings at startup.", color: "70 180 220 255", style: "box")]
class BB_DockConfiguratorEntityClass : GenericEntityClass {}

class BB_DockConfiguratorEntity : GenericEntity
{
	[Attribute("1", UIWidgets.CheckBox, "Apply authored global overrides to docks in this world. Disable to use only per-dock overrides and prefab defaults.", category: "Configuration")]
	protected bool m_bEnabled;

	protected static ref array<BB_DockConfiguratorEntity> s_aConfigurators = {};
	// On the first enabled configurator, so each Play world reports its own duplicates.
	protected bool m_bWarnedMultiple;

	static BB_DockConfiguratorEntity FindFor(BaseWorld world)
	{
		BB_DockConfiguratorEntity found;
		foreach (BB_DockConfiguratorEntity candidate : s_aConfigurators)
		{
			if (!candidate || candidate.IsDeleted() || !candidate.m_bEnabled || candidate.GetWorld() != world)
				continue;
			if (found)
			{
				if (!found.m_bWarnedMultiple)
					Print("BB_DockConfiguratorEntity: multiple enabled configurators; disable all but one. Docks use their local settings and prefab defaults.", LogLevel.ERROR);
				found.m_bWarnedMultiple = true;
				return null;
			}
			found = candidate;
		}
		return found;
	}

	void BB_DockConfiguratorEntity(IEntitySource src, IEntity parent)
	{
		s_aConfigurators.Insert(this);
	}

	void ~BB_DockConfiguratorEntity()
	{
		s_aConfigurators.RemoveItem(this);
	}
}

[ComponentEditorProps(category: "GameScripted/Baiae Bridge", description: "Settings resolve once: explicit dock/derived-prefab override, authored global override, then dock prefab default. Zero/false are valid overrides. Revert a property to inherit again.")]
class BB_DockConfigurationComponentClass : ScriptComponentClass {}

class BB_DockConfigurationComponent : ScriptComponent
{
	static const ResourceName DOCK_DEFAULTS = "{4872D8CF4AD0BC6C}Prefabs/Props/BB_FloatingDock.et";

	[Attribute("1", UIWidgets.CheckBox, "Inherit global values for properties this dock has not overridden. Off uses only this dock's prefab and instance settings.", category: "Configuration")]
	protected bool m_bUseGlobalConfiguration;
	protected bool m_bApplied;

	static void Apply(IEntity owner)
	{
		if (!owner || SCR_Global.IsEditMode())
			return;
		BB_DockConfigurationComponent configuration = BB_DockConfigurationComponent.Cast(owner.FindComponent(BB_DockConfigurationComponent));
		if (configuration)
			configuration.ApplyOnce(owner);
	}

	protected void ApplyOnce(IEntity owner)
	{
		if (m_bApplied)
			return;
		m_bApplied = true;
		if (!m_bUseGlobalConfiguration)
			return;
		BB_DockConfiguratorEntity global = BB_DockConfiguratorEntity.FindFor(owner.GetWorld());
		if (!global)
			return;

		// Hold the shared dock resource while its components delimit local overrides.
		Resource dockResource = Resource.Load(DOCK_DEFAULTS);
		if (!dockResource || !dockResource.IsValid())
		{
			Print("BB_DockConfigurationComponent: shared defaults could not load; keeping dock settings", LogLevel.ERROR);
			return;
		}
		IEntitySource dockDefaults = dockResource.GetResource().ToEntitySource();
		PM_MooringComponent mooring = PM_MooringComponent.Cast(owner.FindComponent(PM_MooringComponent));
		BB_DockJointSolverComponent hinge = BB_DockJointSolverComponent.Cast(owner.FindComponent(BB_DockJointSolverComponent));
		BB_DockFloodingComponent flooding = BB_DockFloodingComponent.Cast(owner.FindComponent(BB_DockFloodingComponent));
		if (mooring)
			mooring.ApplySettings(Overlay(mooring, global, PM_MooringSettingsComponent, dockDefaults));
		if (hinge)
			hinge.ApplySettings(Overlay(hinge, global, BB_DockHingeSettingsComponent, dockDefaults));
		if (flooding)
			flooding.ApplySettings(Overlay(flooding, global, BB_DockFloodingSettingsComponent, dockDefaults));
	}

	protected PM_SettingsOverlay Overlay(ScriptComponent local, IEntity global, typename settingsType, IEntitySource dockDefaults)
	{
		PM_SettingsOverlay overlay = new PM_SettingsOverlay();
		overlay.m_Local = local.GetComponentSource(GetOwner());
		overlay.m_LocalDefaults = FindComponentSource(dockDefaults, local.Type().ToString());
		ScriptComponent settings = ScriptComponent.Cast(global.FindComponent(settingsType));
		if (settings)
			overlay.m_Global = settings.GetComponentSource(global);
		return overlay;
	}

	protected BaseContainer FindComponentSource(IEntitySource source, string className)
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

//! Configuration runs through the shared mooring startup; only docks with the opt-in component use it.
modded class PM_MooringComponent
{
	override protected void ResolveSettings(IEntity owner)
	{
		super.ResolveSettings(owner);
		BB_DockConfigurationComponent.Apply(owner);
	}
}
