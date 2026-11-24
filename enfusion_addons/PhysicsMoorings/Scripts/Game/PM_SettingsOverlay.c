//! A sparse, per-property overlay. Explicit zero, false and empty resources are overrides too.
//! The shared local prefab container marks where dock overrides stop and defaults begin.
class PM_SettingsOverlay
{
	BaseContainer m_Local;
	BaseContainer m_LocalDefaults;
	BaseContainer m_Global;

	static bool IsAuthored(BaseContainer source, BaseContainer defaults, string property)
	{
		while (source && source != defaults)
		{
			if (source.IsVariableSetDirectly(property))
				return true;
			source = source.GetAncestor();
		}
		return false;
	}

	protected BaseContainer SourceFor(string property)
	{
		if (IsAuthored(m_Local, m_LocalDefaults, property))
			return m_Local;
		if (IsAuthored(m_Global, null, property))
			return m_Global;
		return null;
	}

	float ReadFloat(string property, float fallback)
	{
		BaseContainer source = SourceFor(property);
		if (source)
			source.Get(property, fallback);
		return fallback;
	}

	vector ReadVector(string property, vector fallback)
	{
		BaseContainer source = SourceFor(property);
		if (source)
			source.Get(property, fallback);
		return fallback;
	}

	bool ReadBool(string property, bool fallback)
	{
		BaseContainer source = SourceFor(property);
		if (source)
			source.Get(property, fallback);
		return fallback;
	}

	ResourceName ReadResource(string property, ResourceName fallback)
	{
		BaseContainer source = SourceFor(property);
		if (source)
			source.Get(property, fallback);
		return fallback;
	}

	string ReadString(string property, string fallback)
	{
		BaseContainer source = SourceFor(property);
		if (source)
			source.Get(property, fallback);
		return fallback;
	}

	//! Merge effect fields individually, preserving an explicit clear of the entire effect.
	PM_BreakEffect ReadEffect(string property, PM_BreakEffect fallback)
	{
		BaseContainer source = SourceFor(property);
		if (!source)
			return fallback;
		BaseContainer effect = source.GetObject(property);
		if (!effect)
			return null;
		PM_SettingsOverlay nested = new PM_SettingsOverlay();
		if (m_Local)
			nested.m_Local = m_Local.GetObject(property);
		if (m_LocalDefaults)
			nested.m_LocalDefaults = m_LocalDefaults.GetObject(property);
		if (m_Global)
			nested.m_Global = m_Global.GetObject(property);
		if (!fallback)
			fallback = PM_BreakEffect.Cast(BaseContainerTools.CreateInstanceFromContainer(effect));
		if (!fallback)
			return null;
		return fallback.WithOverrides(nested);
	}
}
