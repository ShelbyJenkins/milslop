[ComponentEditorProps(category: "GameScripted/MotorPool", description: "Light types MotorPool switches on when the spawn request also asks for engine startup.")]
class MP_SpawnLightsComponentClass : ScriptComponentClass {}

class MP_SpawnLightsComponent : ScriptComponent
{
	[Attribute(desc: "Switched on as the player's light actions would; players can switch them off, AI drivers leave them on.",uiwidget: UIWidgets.ComboBox, enums: ParamEnumArray.FromEnum(ELightType))]
	protected ref array<ELightType> m_aLightTypes;

	// Called by MotorPool on the authority once the vehicle exists.
	void SwitchOn()
	{
		IEntity owner = GetOwner();
		BaseLightManagerComponent lights = BaseLightManagerComponent.Cast(owner.FindComponent(BaseLightManagerComponent));
		foreach (ELightType type : m_aLightTypes)
		{
			if (lights)
				lights.SetLightsState(type, true);
			// A type with no light slot stays off.
			if (!lights || !lights.GetLightsState(type))
				PrintFormat(
					"MOTORPOOL_PADSPAWN event=light_unlit vehicle=%1 type=%2",
					owner.GetPrefabData().GetPrefabName(),
					typename.EnumToString(ELightType, type),
					level: LogLevel.WARNING
				);
		}
	}
}

// The native driver switches headlights off whenever it isn't dark.
modded class SCR_AIIdleBehavior_Driver
{
	override protected bool IsLightInteractionAllowed()
	{
		return (!m_Vehicle || !m_Vehicle.FindComponent(MP_SpawnLightsComponent)) && super.IsLightInteractionAllowed();
	}
}
