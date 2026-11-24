// Settings components contain authoring values only. The shared runtime
// consumes snapshots resolved from defaults, arena properties and the selected
// per-match override host.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Settings", description: "Base for RainbowVeil settings components")]
class RV_SettingsComponentClass : ScriptComponentClass
{
}

class RV_SettingsComponent : ScriptComponent
{
	protected bool m_bApplyingOverrides;
	protected bool m_bGroupAuthored;
	protected BaseContainer m_OverrideDefaults;

	void ApplyTo(notnull RV_ZoneSettings settings)
	{
	}

	// The editor's authored-property state is the override mask. This includes
	// explicit false, zero and empty resources. Native empty arrays need their
	// group's explicit replacement control. Clearing a property in Workbench
	// resumes inheritance; equality with a default is irrelevant.
	void ApplyOverridesTo(notnull RV_ZoneSettings settings, BaseContainer defaults = null)
	{
		m_bApplyingOverrides = true;
		m_OverrideDefaults = defaults;
		ApplyTo(settings);
		m_bApplyingOverrides = false;
		m_OverrideDefaults = null;
	}

	protected bool BeginGroup(bool hasBlock)
	{
		m_bGroupAuthored = false;
		return m_bApplyingOverrides && hasBlock;
	}

	protected bool ShouldApply(string property, bool inherited)
	{
		if (!m_bApplyingOverrides)
			return true;
		if (IsOverrideAuthored(property))
		{
			m_bGroupAuthored = true;
			return true;
		}
		return !inherited;
	}

	// A grouped override must not introduce defaults for an untouched feature
	// that is absent from the arena's base configuration.
	protected bool ShouldCommitGroup()
	{
		return !m_bApplyingOverrides || m_bGroupAuthored;
	}

	protected bool IsOverrideAuthored(string property)
	{
		return IsAuthored(GetComponentSource(GetOwner()), property, m_OverrideDefaults);
	}

	// A matchup Settings child reuses RV_DefaultSettings.et. Stop at that
	// shared prefab: its values already entered the arena's base and must not
	// overwrite arena edits. Matchup-specific prefab layers still apply.
	static bool IsAuthored(BaseContainer source, string property, BaseContainer defaults = null)
	{
		while (source && source != defaults)
		{
			if (source.IsVariableSetDirectly(property))
				return true;
			source = source.GetAncestor();
		}
		return false;
	}

	protected BaseContainer GetNestedSource(string property, bool inherited)
	{
		if (!inherited)
			return null;
		BaseContainer source = GetComponentSource(GetOwner());
		if (source)
			return source.GetObject(property);
		return null;
	}

	protected BaseContainer GetNestedDefaults(string property)
	{
		if (m_OverrideDefaults)
			return m_OverrideDefaults.GetObject(property);
		return null;
	}

	// Smoke's named subgroups merge their scalar fields independently. Clone
	// before applying a patch so selecting a playlist never mutates the arena
	// or another playlist. Lists are replaced as one property by their owner.
	static Managed MergeSmokeGroup(Managed inherited, Managed authored, BaseContainer source, BaseContainer defaults = null)
	{
		if (!source || !inherited || !authored)
			return authored;
		Resource holder = BaseContainerTools.CreateContainerFromInstance(inherited);
		if (!holder || !holder.IsValid())
			return authored;
		BaseContainer target = holder.GetResource().ToBaseContainer();
		for (int index = 0; index < source.GetNumVars(); index++)
		{
			string property = source.GetVarName(index);
			if (!IsAuthored(source, property, defaults))
				continue;
			switch (source.GetDataVarType(index))
			{
				case DataVarType.BOOLEAN:
					bool booleanValue;
					if (source.Get(property, booleanValue)) target.Set(property, booleanValue);
					break;
				case DataVarType.INTEGER:
					int integerValue;
					if (source.Get(property, integerValue)) target.Set(property, integerValue);
					break;
				case DataVarType.SCALAR:
					float scalarValue;
					if (source.Get(property, scalarValue)) target.Set(property, scalarValue);
					break;
				case DataVarType.VECTOR3:
					vector vectorValue;
					if (source.Get(property, vectorValue)) target.Set(property, vectorValue);
					break;
				case DataVarType.STRING:
				case DataVarType.RESOURCE_NAME:
					string stringValue;
					if (source.Get(property, stringValue)) target.Set(property, stringValue);
					break;
			}
		}
		return BaseContainerTools.CreateInstanceFromContainer(target);
	}

	// Matchups can use the same Settings child as arenas. Direct components
	// remain supported for existing authored matchups and other consumers.
	static bool HasAny(IEntity entity)
	{
		if (!entity || entity.IsDeleted())
			return false;
		if (RV_ZoneSettingsEntity.Cast(entity) || RV_ZoneSettingsEntity.FindChild(entity))
			return true;
		array<Managed> components = {};
		entity.FindComponents(RV_SettingsComponent, components);
		return !components.IsEmpty();
	}

	static bool ValidateOwner(IEntity owner, out string failure)
	{
		failure = "";
		if (!owner)
		{
			failure = "settings_owner_missing";
			return false;
		}
		array<Managed> components = {};
		array<typename> types = {};
		owner.FindComponents(RV_SettingsComponent, components);
		foreach (Managed component : components)
		{
			typename componentType = component.Type();
			if (types.Contains(componentType))
			{
				failure = "settings_component_duplicate:" + componentType.ToString();
				return false;
			}
			types.Insert(componentType);
		}
		return true;
	}
}
