// Adds shared smoke/flare color controls to the stock bottom-left available-actions
// display. This keeps the hints in the same HUD slot and honors the same
// gameplay setting as the controls shown for stock weapons.

class TW_SmokeGrenadeAvailableActionContext : SCR_AvailableActionContext
{
	void Configure(string actionName, string uiName, string tag)
	{
		m_bEnabled = true;
		m_sAction = actionName;
		m_sName = uiName;
		m_sTag = tag;
	}

	override bool IsAvailable(
		notnull SCR_AvailableActionsConditionData data,
		float timeSlice)
	{
		IEntity weaponEntity = data.GetCurrentWeaponEntity();
		if (!weaponEntity) return false;
		TW_ColorSelectableWeaponComponent selection = TW_ColorSelectableWeaponComponent.Cast(
			weaponEntity.FindComponent(TW_ColorSelectableWeaponComponent));
		return selection && !selection.IsColorLocked();
	}
}

modded class SCR_AvailableActionsDisplay
{
	protected bool m_bTWSmokeGrenadeActionsAdded;

	override event void DisplayStartDraw(IEntity owner)
	{
		TW_AddSmokeGrenadeActions();
		super.DisplayStartDraw(owner);
	}

	protected void TW_AddSmokeGrenadeActions()
	{
		if (m_bTWSmokeGrenadeActionsAdded)
			return;

		m_bTWSmokeGrenadeActionsAdded = true;
		if (!m_aActions)
		{
			m_aActions =
				new array<ref SCR_AvailableActionContext>();
		}

		TW_AddSmokeGrenadeAction(
			"Freelook",
			"Hold + look: change color",
			"TW_SMOKE_COLOR"
		);
		TW_AddSmokeGrenadeAction(
			"MouseWheel",
			"With Freelook: adjust saturation",
			"TW_SMOKE_SATURATION"
		);
		TW_AddSmokeGrenadeAction(
			"CharacterSprint",
			"With Freelook + mouse wheel: adjust brightness",
			"TW_SMOKE_BRIGHTNESS"
		);
	}

	protected void TW_AddSmokeGrenadeAction(
		string actionName,
		string uiName,
		string tag)
	{
		TW_SmokeGrenadeAvailableActionContext action =
			new TW_SmokeGrenadeAvailableActionContext();
		action.Configure(actionName, uiName, tag);
		m_aActions.Insert(action);
	}
}
