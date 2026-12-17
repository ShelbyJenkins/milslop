modded class SCR_PlayerController
{
	protected bool m_bLBR_BoostDown;
	protected bool m_bLBR_BoostHintShown;
	protected int m_iLBR_BoostDirection;
	protected EVehicleDrivingAssistanceMode m_eLBR_Assistance;
	protected LBR_BoostComponent m_LBR_Boost;
	protected IEntity m_LBR_BoostDriver;

	static IEntity LBR_GetDrivenVehicle(IEntity driver)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(driver);
		if (!character || !character.GetCharacterController() || character.GetCharacterController().IsDead() || !character.GetCompartmentAccessComponent())
			return null;
		BaseCompartmentSlot seat = character.GetCompartmentAccessComponent().GetCompartment();
		if (!seat || seat.GetType() != ECompartmentType.PILOT) return null;
		return seat.GetVehicle();
	}

	// A reliable input can precede its buffered vehicle move. Use the nearest physics step.
	static bool LBR_IsAheadOfMove(Physics body, vector position, float timeSlice)
	{
		vector velocity = body.GetVelocity();
		float speedSq = velocity.LengthSq();
		if (speedSq < 1) return false;
		vector pose[4];
		body.GetWorldTransform(pose);
		return vector.Dot(position - pose[3], velocity) > 0.5 * timeSlice * speedSq;
	}

	override void OnUpdate(float timeSlice)
	{
		super.OnUpdate(timeSlice);
		if (!m_bIsLocalPlayerController) return;
		IEntity driver = GetControlledEntity();
		if (GetGame().GetInputManager().GetActionTriggered("LBR_Jump") && !GetGame().GetMenuManager().IsAnyMenuOpen())
		{
			LBR_JumpComponent jump = LBR_JumpComponent.FindForDriver(driver);
			if (jump && jump.GetOwner().GetPhysics())
			{
				RplId target = Replication.FindItemId(jump);
				if (Replication.IsClient() && target.IsValid())
				{
					vector pose[4];
					jump.GetOwner().GetPhysics().GetWorldTransform(pose);
					bool predicted = jump.Jump();
					Rpc(LBR_RpcJump, target, pose[3], predicted);
				}
				else jump.Jump();
			}
		}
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
		if (boost) boost.UpdateProxyDriverInput(timeSlice);
	}

	void LBR_UpdateBoostInput(LBR_BoostComponent boost, float timeSlice)
	{
		bool inDrivingView = !GetGame().GetMenuManager().IsAnyMenuOpen();
		if (inDrivingView && !m_bLBR_BoostHintShown)
			m_bLBR_BoostHintShown = boost.ShowBoostHint();

		InputManager input = GetGame().GetInputManager();
		bool down = inDrivingView && input.GetActionValue("LBR_Boost") > 0;
		if (down && !m_bLBR_BoostDown)
			m_eLBR_Assistance = LBR_BoostComponent.GetConfiguredDrivingAssistance();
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
		boost.SetHeld(m_LBR_BoostDriver, down, direction, m_eLBR_Assistance);
		if (!Replication.IsClient()) return;
		Physics body;
		if (LBR_SiroccoBoostComponent.Cast(boost)) body = boost.GetOwner().GetPhysics();
		if (body)
		{
			vector pose[4];
			body.GetWorldTransform(pose);
			Rpc(LBR_RpcSiroccoBoost, Replication.FindItemId(boost), down, direction, m_eLBR_Assistance, boost.GetSupplyFraction(), pose[3]);
		}
		else
			Rpc(LBR_RpcSetBoost, Replication.FindItemId(boost), down, direction, m_eLBR_Assistance);
	}

	void LBR_SendSiroccoCharge(LBR_SiroccoBoostComponent boost, float supply, vector position)
	{
		Rpc(LBR_RpcSiroccoCharge, Replication.FindItemId(boost), supply, position);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void LBR_RpcJump(RplId target, vector position, bool predicted)
	{
		IEntity driver = GetControlledEntity();
		LBR_JumpComponent jump = LBR_JumpComponent.FindForDriver(driver);
		if (jump && Replication.FindItemId(jump) == target) jump.RequestJump(driver, position, predicted);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void LBR_RpcSetBoost(RplId target, bool down, int direction, EVehicleDrivingAssistanceMode assistance)
	{
		IEntity driver = GetControlledEntity();
		LBR_BoostComponent boost = LBR_BoostComponent.FindForDriver(driver);
		if (boost && Replication.FindItemId(boost) == target)
			boost.SetHeld(driver, down, direction, assistance);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void LBR_RpcSiroccoBoost(RplId target, bool down, int direction, EVehicleDrivingAssistanceMode assistance, float supplyFraction, vector position)
	{
		IEntity driver = GetControlledEntity();
		LBR_SiroccoBoostComponent boost = LBR_SiroccoBoostComponent.Cast(LBR_BoostComponent.FindForDriver(driver));
		if (boost && Replication.FindItemId(boost) == target)
			boost.QueueInput(driver, down, direction, assistance, supplyFraction, position);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void LBR_RpcSiroccoCharge(RplId target, float supply, vector position)
	{
		IEntity driver = GetControlledEntity();
		LBR_SiroccoBoostComponent boost = LBR_SiroccoBoostComponent.Cast(LBR_BoostComponent.FindForDriver(driver));
		if (boost && Replication.FindItemId(boost) == target)
			boost.QueueCharge(driver, supply, position);
	}
}
