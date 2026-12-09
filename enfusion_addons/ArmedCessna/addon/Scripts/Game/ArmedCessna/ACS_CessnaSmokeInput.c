modded class SCR_PlayerController
{
	protected bool m_bACSCessnaHornDown;

	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (!m_bIsLocalPlayerController)
			return;
		ACS_CessnaSmokeComponent smoke = ACS_CessnaSmokeComponent.FindForPilot(GetControlledEntity());
		if (!smoke)
		{
			m_bACSCessnaHornDown = false;
			return;
		}
		bool down = !GetGame().GetMenuManager().IsAnyMenuOpen() && GetGame().GetInputManager().GetActionValue("VehicleHorn") > 0;
		if (down == m_bACSCessnaHornDown)
			return;
		m_bACSCessnaHornDown = down;
		if (down)
			Rpc(ACS_RpcAskCessnaSmoke);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void ACS_RpcAskCessnaSmoke()
	{
		IEntity pilot = GetControlledEntity();
		ACS_CessnaSmokeComponent smoke = ACS_CessnaSmokeComponent.FindForPilot(pilot);
		if (smoke)
			smoke.ToggleSmoke(pilot);
	}
}
