// Boundary is on Curtain and Ground Line is on Debug.
[EntityEditorProps(category: "GameScripted/RainbowVeil", description: "Settings for an arena or matchup. Rules, Curtain, Environment and Debug live on the grouped components. Only properties authored below the shared defaults override an arena; reset them to resume inheritance.")]
class RV_ZoneSettingsEntityClass : GenericEntityClass
{
}

class RV_ZoneSettingsEntity : GenericEntity
{
	static RV_ZoneSettingsEntity FindChild(IEntity owner)
	{
		if (!owner)
			return null;
		IEntity child = owner.GetChildren();
		while (child)
		{
			RV_ZoneSettingsEntity settings = RV_ZoneSettingsEntity.Cast(child);
			if (settings)
				return settings;
			child = child.GetSibling();
		}
		return null;
	}

	static bool ValidateChildren(IEntity owner, out string failure)
	{
		if (!RV_SettingsComponent.ValidateOwner(owner, failure))
			return false;
		int count;
		IEntity child = owner.GetChildren();
		while (child)
		{
			if (RV_ZoneSettingsEntity.Cast(child))
			{
				count++;
				if (count > 1 || child.FindComponent(RV_ZoneConfigurationComponent))
				{
					failure = "zone_settings_invalid_or_duplicate";
					return false;
				}
				if (!RV_SettingsComponent.ValidateOwner(child, failure))
					return false;
			}
			child = child.GetSibling();
		}
		return true;
	}
}
