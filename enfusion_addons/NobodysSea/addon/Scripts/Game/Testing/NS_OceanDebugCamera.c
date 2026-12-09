// Terrain-following camera movement dereferences terrain bounds that terrain-less worlds lack.
[BaseContainerProps(), SCR_BaseManualCameraComponentTitle()]
modded class SCR_SettingsManualCameraComponent
{
	override void EOnCameraFrame(SCR_ManualCameraParam param)
	{
		super.EOnCameraFrame(param);
		if (!GetGame().GetWorldEntity() || !GetGame().GetWorldEntity().GetTerrain(0, 0))
			param.flag = param.flag & ~(EManualCameraFlag.MOVE_ATL | EManualCameraFlag.SPEED_ATL | EManualCameraFlag.ABOVE_TERRAIN);
	}
}
