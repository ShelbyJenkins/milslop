class MS_S105SeatPromptTest
{
	static const float SEARCH_SECONDS = 20;
	protected float m_fPressDeadline;
	protected ScriptedUserAction m_PressedAction;
	protected bool m_bPressFinished;
	protected CharacterControllerComponent m_Controller;
	protected vector m_vLookCorrection;
	protected float m_fCorrectAfter;
	protected float m_fTurnUntil;
	protected vector m_vHeldAim;
	protected vector m_vHeldLook;
	protected float m_fSelectedSince;

	bool IsPressing()
	{
		return m_PressedAction != null;
	}

	protected void OnSeatAction(IEntity user, ScriptedUserAction action, EUserActionEvent eventType)
	{
		if (user == SCR_PlayerController.GetLocalControlledEntity() && action == m_PressedAction &&
			(eventType == EUserActionEvent.PerformAction || eventType == EUserActionEvent.CancelAction))
			m_bPressFinished = true;
	}

	void ResetSeatPrompt()
	{
		InputManager input = GetGame().GetInputManager();
		input.SetActionValue("PerformAction", 0);
		input.SetActionValue("SelectAction", 0);
		input.SetActionValue("Freelook", 0);
		if (m_Controller)
		{
			m_Controller.SetFreeLook(false, false, false);
			m_Controller.GetInputContext().SetFreelook(false);
			m_Controller = null;
		}
		if (m_PressedAction && m_PressedAction.GetActionsManager())
			m_PressedAction.GetActionsManager().RemoveUserActionEventListener(m_PressedAction, OnSeatAction);
		m_PressedAction = null;
		m_bPressFinished = false;
		m_vLookCorrection = vector.Zero;
		m_fCorrectAfter = 0;
		m_fTurnUntil = 0;
		m_fSelectedSince = 0;
	}

	bool PressSeatPrompt(BaseCompartmentSlot target, ChimeraCharacter player, SCR_InteractionHandlerComponent interaction, UserActionContext context, BaseUserAction action)
	{
		InputManager input = GetGame().GetInputManager();
		float now = GetGame().GetWorld().GetWorldTime();
		if (IsPressing())
		{
			if (m_bPressFinished) return true;
			if (now >= m_fPressDeadline)
			{
				PrintFormat("MS_S105_PROMPT timed out target=%1 inputActive=%2 selected=%3 canInteract=%4 menuOpen=%5", target.GetCompartmentName(), input.IsActionActive("PerformAction"), interaction.GetSelectedAction() == action, SCR_CharacterControllerComponent.Cast(m_Controller).CanInteract(), GetGame().GetMenuManager().IsAnyMenuOpen());
				return true;
			}
			if (m_Controller)
			{
				input.SetActionValue("Freelook", 1);
				CharacterInputContext held = m_Controller.GetInputContext();
				held.SetFreelook(true);
				held.SetAimingAngles(m_vHeldAim);
				held.SetLookAtAngles(m_vHeldLook);
			}
			input.SetActionValue("PerformAction", 1);
			return false;
		}

		int phase;
		if (m_fTurnUntil && now > m_fTurnUntil)
			phase = (now - m_fTurnUntil) / 650;
		IEntity owner = target.GetOwner();
		if (!context) return false;

		vector camera[4];
		owner.GetWorld().GetCurrentCamera(camera);
		vector point = context.GetOrigin();
		if (phase > 1)
		{
			// The interior point may be behind the backrest while the top or edge of its capsule is visible.
			float radius = context.GetRadius() * 0.7;
			int step = phase % 8;
			float angle = step * 45 * Math.DEG2RAD;
			point += camera[0] * (radius * Math.Sin(angle)) + camera[1] * (radius * Math.Cos(angle));
			if (context.IsCapsule() && phase % 4 >= 2) point[1] = point[1] + context.GetHeight() * 0.5;
		}
		else if (phase % 2 == 1) point[1] = point[1] + context.GetRadius() * 0.75;
		vector direction = vector.Direction(camera[3], point);
		vector parent[4];
		player.GetAnimationComponent().PhysicsGetParentTransform(parent);
		m_Controller = player.GetCharacterController();
		vector look = direction.InvMultiply3(parent).VectorToAngles();
		// Turn partway toward the next seat, then leave the weapon aimed there while looking around.
		if (!m_fTurnUntil)
		{
			m_fTurnUntil = now + 300;
			STS_Seat riding = STS_VehicleComponent.GetSeatOf(player);
			float maxTurn = 90;
			if (riding) maxTurn = riding.m_fAimYawLimit;
			float seatYaw = m_Controller.GetInputContext().GetHeadingAngle() * Math.RAD2DEG;
			float targetYaw = Math.MapAngle(look[0] - seatYaw);
			m_vHeldAim = Vector(seatYaw + Math.Clamp(targetYaw, -maxTurn, maxTurn), Math.MapAngle(look[1]) * 0.5, 0) * Math.DEG2RAD;
		}
		m_Controller.GetInputContext().SetAimingAngles(m_vHeldAim);
		if (now < m_fTurnUntil) return false;
		input.SetActionValue("Freelook", 1);
		CharacterInputContext controls = m_Controller.GetInputContext();
		bool wasLooking = m_Controller.GetFreeLookInput() && controls.CameraIsFreeLook();
		m_Controller.SetFreeLook(true, true, false);
		controls.SetFreelook(true);
		look -= controls.GetAimingAngles() * Math.RAD2DEG;
		if (!m_fCorrectAfter) m_fCorrectAfter = now + 250;
		if (now >= m_fCorrectAfter)
		{
			vector error = direction.VectorToAngles() - camera[2].VectorToAngles();
			m_vLookCorrection[0] = Math.Clamp(m_vLookCorrection[0] + Math.MapAngle(error[0]) * 0.35, -60, 60);
			m_vLookCorrection[1] = Math.Clamp(m_vLookCorrection[1] + Math.MapAngle(error[1]) * 0.35, -60, 60);
			m_fCorrectAfter = now + 70;
		}
		m_vHeldLook = (Vector(Math.MapAngle(look[0]), Math.MapAngle(look[1]), 0) + m_vLookCorrection) * Math.DEG2RAD;
		controls.SetLookAtAngles(m_vHeldLook);

		if (!wasLooking || interaction.GetCurrentContext() != context)
		{
			m_fSelectedSince = 0;
			return false;
		}
		BaseUserAction selected = interaction.GetSelectedAction();
		if (selected != action)
		{
			m_fSelectedSince = 0;
			array<BaseUserAction> actions = {};
			array<bool> available = {};
			interaction.GetFilteredActions(actions, available);
			int wanted = actions.Find(action);
			int current = actions.Find(selected);
			if (wanted >= 0 && current >= 0)
			{
				if (current < wanted) input.SetActionValue("SelectAction", -1);
				else input.SetActionValue("SelectAction", 1);
			}
			return false;
		}
		// Release in the active interaction context before starting another mapped press.
		input.SetActionValue("PerformAction", 0);
		if (!action || !action.CanBePerformed(player) || !input.IsActionActive("PerformAction") || !SCR_CharacterControllerComponent.Cast(m_Controller).CanInteract() || GetGame().GetMenuManager().IsAnyMenuOpen())
		{
			m_fSelectedSince = 0;
			return false;
		}
		if (!m_fSelectedSince) m_fSelectedSince = now;
		if (now - m_fSelectedSince < 150) return false;

		ScriptedUserAction scripted = ScriptedUserAction.Cast(action);
		if (!scripted || !scripted.GetActionsManager() || !scripted.GetActionsManager().AddUserActionEventListener(scripted, OnSeatAction))
			return false;
		m_PressedAction = scripted;
		m_fPressDeadline = now + 1000 * (Math.Max(action.GetActionDuration(), 0) + 2);
		input.SetActionValue("SelectAction", 0);
		input.SetActionValue("PerformAction", 1);
		PrintFormat("MS_S105_PROMPT pressed target=%1 context=%2 raised=%3", target.GetCompartmentName(), context.GetContextName(), m_Controller.IsWeaponRaised());
		return false;
	}
}
