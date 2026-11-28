modded class SCR_PlayerController
{
	protected bool m_bMSVehicleBoostDown;
	protected int m_iMSVehicleBoostDirection;
	protected bool m_bMSVehicleManualGears;
	protected MS_BoatBoostComponent m_MSVehicleBoost;
	protected IEntity m_MSVehicleBoostDriver;

	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (m_bIsLocalPlayerController && m_MSVehicleBoost && !MS_BoatBoostComponent.FindForDriver(GetControlledEntity()))
			MS_UpdateVehicleBoostInput();
	}

	void MS_UpdateVehicleBoostInput()
	{
		if (!m_bIsLocalPlayerController)
			return;
		IEntity driver = GetControlledEntity();
		MS_BoatBoostComponent boost = MS_BoatBoostComponent.FindForDriver(driver);
		if (boost != m_MSVehicleBoost || driver != m_MSVehicleBoostDriver)
		{
			if (m_MSVehicleBoost && Replication.IsClient()) m_MSVehicleBoost.SetHeld(m_MSVehicleBoostDriver, false);
			m_MSVehicleBoost = boost;
			m_MSVehicleBoostDriver = driver;
			m_bMSVehicleBoostDown = false;
		}

		InputManager input = GetGame().GetInputManager();
		bool down = boost && !GetGame().GetMenuManager().IsAnyMenuOpen() && input.GetActionValue("MS_VehicleBoost") > 0;
		if (down && !m_bMSVehicleBoostDown)
		{
			EVehicleDrivingAssistanceMode mode = BaseVehicleControllerComponent.GetDrivingAssistanceMode();
			BaseContainer settings = GetGame().GetGameUserSettings().GetModule("SCR_GameplaySettings");
			if (settings) settings.Get("m_eDrivingAssistance", mode);
			m_bMSVehicleManualGears = mode == EVehicleDrivingAssistanceMode.NONE;
		}
		int direction;
		if (down) direction = boost.ReadDriveInput(input);
		if (down == m_bMSVehicleBoostDown && direction == m_iMSVehicleBoostDirection)
			return;
		m_bMSVehicleBoostDown = down;
		m_iMSVehicleBoostDirection = direction;
		// The server runs the RPC itself; only a client also acts locally.
		if (boost && Replication.IsClient())
			boost.SetHeld(driver, down, direction, m_bMSVehicleManualGears);
		Rpc(MS_RpcSetVehicleBoost, down, direction, m_bMSVehicleManualGears);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void MS_RpcSetVehicleBoost(bool down, int direction, bool manualGears)
	{
		IEntity driver = GetControlledEntity();
		MS_BoatBoostComponent boost = MS_BoatBoostComponent.FindForDriver(driver);
		if (boost)
			boost.SetHeld(driver, down, direction, manualGears);
	}
}
