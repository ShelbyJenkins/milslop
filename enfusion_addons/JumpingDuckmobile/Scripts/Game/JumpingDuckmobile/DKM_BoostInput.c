modded class SCR_PlayerController
{
	protected bool m_bDKMBoostDown;
	protected int m_iDKMBoostDirection;
	protected bool m_bDKMManualGears;
	protected bool m_bDKMJumpDown;
	protected DKM_JumpBoostComponent m_DKMBoost;
	protected IEntity m_DKMBoostDriver;

	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (m_bIsLocalPlayerController && m_DKMBoost && !DKM_JumpBoostComponent.FindForDriver(GetControlledEntity()))
			DKM_UpdateBoostInput();
	}

	void DKM_UpdateBoostInput()
	{
		if (!m_bIsLocalPlayerController)
			return;
		IEntity driver = GetControlledEntity();
		DKM_JumpBoostComponent boost = DKM_JumpBoostComponent.FindForDriver(driver);
		if (boost != m_DKMBoost || driver != m_DKMBoostDriver)
		{
			if (m_DKMBoost && Replication.IsClient()) m_DKMBoost.SetHeld(m_DKMBoostDriver, false);
			m_DKMBoost = boost;
			m_DKMBoostDriver = driver;
			m_bDKMBoostDown = false;
			m_bDKMJumpDown = false;
		}
		bool active = boost && !GetGame().GetMenuManager().IsAnyMenuOpen();
		InputManager input = GetGame().GetInputManager();

		// The server runs the RPCs itself; only a client also acts locally.
		bool jump = active && input.GetActionValue("DKM_Jump") > 0;
		if (jump && !m_bDKMJumpDown)
		{
			if (Replication.IsClient())
				boost.Jump(driver);
			Rpc(DKM_RpcJump);
		}
		m_bDKMJumpDown = jump;

		bool down = active && input.GetActionValue("DKM_Boost") > 0;
		if (down && !m_bDKMBoostDown)
		{
			EVehicleDrivingAssistanceMode mode = BaseVehicleControllerComponent.GetDrivingAssistanceMode();
			BaseContainer settings = GetGame().GetGameUserSettings().GetModule("SCR_GameplaySettings");
			if (settings) settings.Get("m_eDrivingAssistance", mode);
			m_bDKMManualGears = mode == EVehicleDrivingAssistanceMode.NONE;
		}
		int direction;
		bool forward = input.GetActionValue("CarThrust") > 0.001;
		bool reverse = input.GetActionValue("CarBrake") > 0.001;
		if (down && forward && !reverse) direction = 1;
		if (down && reverse && !forward) direction = -1;
		if (down == m_bDKMBoostDown && direction == m_iDKMBoostDirection)
			return;
		m_bDKMBoostDown = down;
		m_iDKMBoostDirection = direction;
		if (boost && Replication.IsClient())
			boost.SetHeld(driver, down, direction, m_bDKMManualGears);
		Rpc(DKM_RpcSetBoost, down, direction, m_bDKMManualGears);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void DKM_RpcSetBoost(bool down, int direction, bool manualGears)
	{
		IEntity driver = GetControlledEntity();
		DKM_JumpBoostComponent boost = DKM_JumpBoostComponent.FindForDriver(driver);
		if (boost)
			boost.SetHeld(driver, down, direction, manualGears);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void DKM_RpcJump()
	{
		IEntity driver = GetControlledEntity();
		DKM_JumpBoostComponent boost = DKM_JumpBoostComponent.FindForDriver(driver);
		if (boost)
			boost.Jump(driver);
	}
}
