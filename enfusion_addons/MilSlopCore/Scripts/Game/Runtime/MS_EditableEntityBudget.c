modded class SCR_EditableEntityComponent
{
	private bool m_bMS_BudgetRegistered;

	bool MS_TrySetBudgetRegistered(bool registered)
	{
		// A deferred add can outlive an unregister or a full unregister/register cycle.
		if (registered != IsRegistered() || registered == m_bMS_BudgetRegistered)
			return false;

		m_bMS_BudgetRegistered = registered;
		return true;
	}
}

[BaseContainerProps(configRoot: true)]
modded class SCR_EditableEntityCore
{
	override protected void UpdateBudgetForEntity(SCR_EditableEntityComponent entity, bool added, IEntity owner)
	{
		if (entity && entity.MS_TrySetBudgetRegistered(added))
			super.UpdateBudgetForEntity(entity, added, owner);
	}
}
