modded class SCR_PlayerController
{
	protected bool m_bLBR_BoostDown;
	protected bool m_bLBR_BoostHintShown;
	protected int m_iLBR_BoostDirection;
	protected bool m_bLBR_ManualGears;
	protected LBR_BoostComponent m_LBR_Boost;
	protected IEntity m_LBR_BoostDriver;

	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (!m_bIsLocalPlayerController) return;
		IEntity driver = GetControlledEntity();
		LBR_BoostComponent boost = LBR_BoostComponent.FindForDriver(driver);
		if (boost != m_LBR_Boost || driver != m_LBR_BoostDriver)
		{
			if (m_LBR_Boost) m_LBR_Boost.LeaveDriver(m_LBR_BoostDriver);
			m_LBR_Boost = boost;
			m_LBR_BoostDriver = driver;
			m_bLBR_BoostDown = false;
			m_iLBR_BoostDirection = 0;
			if (boost) boost.EnterDriver(this);
		}
		if (boost && m_bLBR_BoostDown && !boost.CheckDriverOwnership())
			LBR_SetBoost(boost, false, 0);
	}

	void LBR_UpdateBoostInput(LBR_BoostComponent boost, float timeSlice)
	{
		bool inDrivingView = !GetGame().GetMenuManager().IsAnyMenuOpen();
		if (inDrivingView && !m_bLBR_BoostHintShown)
			m_bLBR_BoostHintShown = boost.ShowBoostHint();

		InputManager input = GetGame().GetInputManager();
		bool down = inDrivingView && input.GetActionValue("LBR_Boost") > 0 && boost.CheckDriverOwnership();
		if (down && !m_bLBR_BoostDown)
			m_bLBR_ManualGears = LBR_BoostComponent.GetConfiguredDrivingAssistance() == EVehicleDrivingAssistanceMode.NONE;
		int direction;
		if (down)
		{
			bool forward = input.GetActionValue("CarThrust") > 0.001;
			bool reverse = input.GetActionValue("CarBrake") > 0.001;
			if (forward && !reverse) direction = 1;
			else if (reverse && !forward) direction = -1;
		}
		if (down != m_bLBR_BoostDown || direction != m_iLBR_BoostDirection)
			LBR_SetBoost(boost, down, direction);
	}

	protected void LBR_SetBoost(LBR_BoostComponent boost, bool down, int direction)
	{
		m_bLBR_BoostDown = down;
		m_iLBR_BoostDirection = direction;
		boost.SetHeld(m_LBR_BoostDriver, down, direction, m_bLBR_ManualGears);
		if (Replication.IsClient())
			Rpc(LBR_RpcSetBoost, Replication.FindItemId(boost), down, direction, m_bLBR_ManualGears);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void LBR_RpcSetBoost(RplId target, bool down, int direction, bool manualGears)
	{
		IEntity driver = GetControlledEntity();
		LBR_BoostComponent boost = LBR_BoostComponent.FindForDriver(driver);
		if (boost && Replication.FindItemId(boost) == target)
			boost.SetHeld(driver, down, direction, manualGears);
	}
}
