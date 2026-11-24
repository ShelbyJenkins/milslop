//! A light switch position: the base game's light action, which also turns m_eExclusiveWith off
//! when it turns its own light type on, so several actions on one switch act as one switch with
//! several positions. A boat's navigation and anchor lights are two such positions on Rear and
//! SearchLight: the navigation position turns the anchor light off and the other way round.
//! The light manager keeps one state per light type, whatever side an action names, so two
//! positions must be two light types.
class CBM_ExclusiveLightUserAction : LightUserAction
{
	[Attribute(defvalue: SCR_Enum.GetDefault(ELightType.NoLight), uiwidget: UIWidgets.ComboBox, desc: "Light type this position turns off when it turns its own type on.", enums: ParamEnumArray.FromEnum(ELightType))]
	protected ELightType m_eExclusiveWith;

	//------------------------------------------------------------------------------------------------
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		super.PerformAction(pOwnerEntity, pUserEntity);

		BaseLightManagerComponent lightManager = GetLightManager();
		if (!lightManager || m_eExclusiveWith == ELightType.NoLight)
			return;

		if (lightManager.GetLightsState(m_eLightType))
			lightManager.SetLightsState(m_eExclusiveWith, false);
	}
}
