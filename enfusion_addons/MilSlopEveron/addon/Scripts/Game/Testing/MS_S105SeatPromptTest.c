class MS_S105SeatPromptTest
{
	static const float SEARCH_SECONDS = 20;
	protected float m_fSeatPromptRelease;
	protected CharacterControllerComponent m_Controller;
	protected vector m_vLookCorrection;
	protected float m_fCorrectAfter;
	protected float m_fTurnUntil;

	bool IsPressing()
	{
		return m_fSeatPromptRelease > 0;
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
		m_fSeatPromptRelease = 0;
		m_vLookCorrection = vector.Zero;
		m_fCorrectAfter = 0;
		m_fTurnUntil = 0;
	}

	bool PressSeatPrompt(BaseCompartmentSlot target, ChimeraCharacter player, SCR_InteractionHandlerComponent interaction)
	{
		InputManager input = GetGame().GetInputManager();
		float now = GetGame().GetWorld().GetWorldTime();
		if (m_fSeatPromptRelease > 0)
		{
			if (now >= m_fSeatPromptRelease) return true;
			input.SetActionValue("PerformAction", 1);
			return false;
		}

		string name = target.GetCompartmentName();
		name.ToLower();
		if (target.GetType() == ECompartmentType.PILOT) name = "driver";
		int phase;
		if (m_fTurnUntil && now > m_fTurnUntil)
		{
			phase = (now - m_fTurnUntil) / 650;
			phase = phase % 4;
		}
		if (phase >= 2)
		{
			if (name == "driver") name = "door_l01";
			else name.Replace("passenger_", "door_");
		}
		IEntity owner = target.GetOwner();
		BaseActionsManagerComponent manager = BaseActionsManagerComponent.Cast(owner.FindComponent(BaseActionsManagerComponent));
		UserActionContext context = manager.GetContext(name);
		if (!context) return false;

		vector camera[4];
		owner.GetWorld().GetCurrentCamera(camera);
		vector point = context.GetOrigin();
		if (phase % 2 == 1) point[1] = point[1] + context.GetRadius() * 0.75;
		vector direction = vector.Direction(camera[3], point);
		vector parent[4];
		player.GetAnimationComponent().PhysicsGetParentTransform(parent);
		m_Controller = player.GetCharacterController();
		vector look = direction.InvMultiply3(parent).VectorToAngles();
		// Turn partway toward the next seat, then leave the weapon aimed there while looking around.
		if (!m_fTurnUntil) m_fTurnUntil = now + 300;
		if (now < m_fTurnUntil)
		{
			float heading = m_Controller.GetInputContext().GetHeadingAngle() * Math.RAD2DEG;
			float turn = Math.Clamp(Math.MapAngle(look[0] - heading) * 0.5, -65, 65);
			m_Controller.GetInputContext().SetAimingAngles(Vector(heading + turn, Math.MapAngle(look[1]) * 0.5, 0) * Math.DEG2RAD);
			return false;
		}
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
		controls.SetLookAtAngles((Vector(Math.MapAngle(look[0]), Math.MapAngle(look[1]), 0) + m_vLookCorrection) * Math.DEG2RAD);

		if (!wasLooking || !interaction.GetCurrentContext()) return false;
		BaseUserAction action = target.GetGetInAction();
		if (player.GetCompartmentAccessComponent().IsInCompartment()) action = target.GetSwitchSeatAction();
		BaseUserAction selected = interaction.GetSelectedAction();
		if (selected != action)
		{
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
		if (!action || !action.CanBePerformed(player)) return false;

		input.SetActionValue("SelectAction", 0);
		input.SetActionValue("PerformAction", 1);
		m_fSeatPromptRelease = now + 1000 * Math.Max(action.GetActionDuration(), 0) + 100;
		PrintFormat("MS_S105_PROMPT pressed target=%1 context=%2", target.GetCompartmentName(), interaction.GetCurrentContext().GetContextName());
		return false;
	}
}
