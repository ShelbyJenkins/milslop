//! Exercise the selected native interaction, including its input and completion callbacks.
class CBMC_DeckInteraction
{
	static ref CBMC_DeckInteraction Active;
	bool Held;
	bool Aiming;
	vector Look;
	vector Walk;
	int WalkFrames;
	int Completed;
	protected BaseUserAction m_Action;
	protected float m_fScrollAt;
	protected bool m_bPerformed;

	void Select(Vehicle vehicle, ChimeraCharacter character, BaseUserAction action, float t)
	{
		Active = this;
		if (m_Action != action)
		{
			Held = false;
			m_Action = action;
			m_bPerformed = false;
		}
		if (m_bPerformed) return;
		SCR_InteractionHandlerComponent handler = SCR_InteractionHandlerComponent.Cast(GetGame().GetPlayerController().FindComponent(SCR_InteractionHandlerComponent));
		if (!handler || !action) return;
		BaseActionsManagerComponent manager = BaseActionsManagerComponent.Cast(vehicle.FindComponent(BaseActionsManagerComponent));
		array<UserActionContext> contexts = {};
		manager.GetContextList(contexts);
		UserActionContext target;
		float distance = float.MAX;
		foreach (UserActionContext context : contexts)
		{
			array<BaseUserAction> actions = {};
			context.GetActionsList(actions);
			if (!actions.Contains(action)) continue;
			float d = vector.Distance(character.GetOrigin(), context.GetOrigin());
			if (d < distance) { target = context; distance = d; }
		}
		if (target) Aim(character, target.GetOrigin());
		InputManager input = GetGame().GetInputManager();
		input.SetActionValue("SelectAction", 0);
		if (handler.GetSelectedAction() != action)
		{
			Held = false;
			if (t < m_fScrollAt) return;
			m_fScrollAt = t + 0.5;
			array<BaseUserAction> choices = {};
			array<bool> allowed = {};
			handler.GetFilteredActions(choices, allowed);
			int wanted = choices.Find(action);
			int selected = choices.Find(handler.GetSelectedAction());
			if (wanted >= 0 && selected >= 0)
			{
				float scroll = 1;
				if (wanted > selected) scroll = -1;
				input.SetActionValue("SelectAction", scroll);
			}
			return;
		}
		Held = action.CanBePerformed(character);
	}

	protected void Aim(ChimeraCharacter character, vector point)
	{
		CameraManager cameras = GetGame().GetCameraManager();
		if (!cameras || !cameras.CurrentCamera()) return;
		vector direction = point - cameras.CurrentCamera().GetOrigin();
		CharacterControllerComponent controller = character.GetCharacterController();
		if (!character.IsInVehicle())
		{
			vector heading = direction;
			CharacterAnimationComponent animation = character.GetAnimationComponent();
			if (animation.PhysicsIsLinked())
			{
				vector parent[4];
				animation.PhysicsGetParentTransform(parent);
				heading = Vector(vector.Dot(direction, parent[0]), vector.Dot(direction, parent[1]), vector.Dot(direction, parent[2]));
			}
			controller.SetHeadingAngle(heading.ToYaw() * Math.DEG2RAD, true);
		}
		vector error = direction.VectorToAngles() - cameras.CurrentCamera().GetYawPitchRoll();
		for (int i = 0; i < 2; i++)
		{
			while (error[i] > 180) error[i] = error[i] - 360;
			while (error[i] < -180) error[i] = error[i] + 360;
		}
		Look = controller.GetHeadAimingComponent().GetLookAngles() + error * 0.3;
		Look[0] = Math.Clamp(Look[0], -150, 150);
		Look[1] = Math.Clamp(Look[1], -80, 80);
		Look[2] = 0;
		Look *= Math.DEG2RAD;
		Aiming = true;
		controller.GetHeadAimingComponent().SetAimingRotationWanted(Look);
		controller.GetHeadAimingComponent().SetAimingRotation(Look);
	}

	void Release()
	{
		Held = false;
		Aiming = false;
		Walk = vector.Zero;
		m_Action = null;
		GetGame().GetInputManager().SetActionValue("SelectAction", 0);
		Move(null, vector.Zero);
		ChimeraCharacter character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		if (character) character.GetCharacterController().SetForcedFreeLook(false);
	}

	static void Move(IEntity character, vector direction)
	{
		if (character) direction = character.VectorToLocal(direction);
		InputManager input = GetGame().GetInputManager();
		input.SetActionValue("CharacterForward", direction[2]);
		input.SetActionValue("CharacterRight", direction[0]);
	}

	//! Feed the walk before native controls are collected; a value set after the frame is gone by then.
	static void ApplyWalk(bool frameStart)
	{
		if (!Active || !Active.Aiming) return;
		Move(SCR_PlayerController.GetLocalControlledEntity(), Active.Walk);
		if (frameStart && Active.Walk.LengthSq() > 0) Active.WalkFrames++;
	}

	void Finished(BaseUserAction action, ActionFinishReason reason)
	{
		if (action != m_Action || reason != ActionFinishReason.FINISHED) return;
		Completed++;
		m_bPerformed = true;
		Held = false;
		CBMC_Check.Log(string.Format("event=deck_mp_ui action=%1 duration=%2 completed=%3", action, action.GetActionDuration(), Completed));
	}
}

modded class SCR_InteractionHandlerComponent
{
	protected bool m_bCBMCInteractionHeld;
	override protected void OnPostFrame(IEntity owner, IEntity controlledEntity, float timeSlice)
	{
		bool held = CBMC_DeckInteraction.Active && CBMC_DeckInteraction.Active.Held;
		if (m_bCBMCInteractionHeld != held)
		{
			m_bCBMCInteractionHeld = held;
			if (held) ActionPerform(1, EActionTrigger.DOWN);
			else ActionPerform(0, EActionTrigger.UP);
		}
		super.OnPostFrame(owner, controlledEntity, timeSlice);
	}
}

modded class SCR_ActionMenuInteractionDisplay
{
	override void OnActionFinish(IEntity pUser, BaseUserAction pFinishedAction, ActionFinishReason eFinishReason)
	{
		super.OnActionFinish(pUser, pFinishedAction, eFinishReason);
		if (CBMC_DeckInteraction.Active) CBMC_DeckInteraction.Active.Finished(pFinishedAction, eFinishReason);
	}
}

modded class SCR_CharacterControllerComponent
{
	override void OnPrepareControls(IEntity owner, ActionManager am, float dt, bool player)
	{
		super.OnPrepareControls(owner, am, dt, player);
		CBMC_DeckInteraction interaction = CBMC_DeckInteraction.Active;
		if (!player || !interaction || !interaction.Aiming) return;
		SetForcedFreeLook(true);
		SetFreeLook(true, true, false);
		GetInputContext().SetFreelook(true);
		GetInputContext().SetLookAtAngles(interaction.Look);
	}
}
