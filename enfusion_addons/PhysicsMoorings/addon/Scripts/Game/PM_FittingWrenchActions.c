//! Held repair-wrench work, checked on the server at each completed loop.
//! Derived actions supply target eligibility and work; animation runs on the user's machine.
class PM_WrenchAction : SCR_ScriptedUserAction
{
	[Attribute("3", UIWidgets.EditBox, "Maximum distance in metres from the user to this action's local use point. Rechecked on the server when each hold loop completes.", params: "0 inf", category: "Reach")]
	protected float m_fUseRange;
	[Attribute("0 0 0", UIWidgets.EditBox, "Local interaction point for the reach check. Match the action context's use point.", category: "Reach")]
	protected vector m_vUseOffset;
	[Attribute("1", UIWidgets.EditBox, "Animation the held wrench plays on the user while the work is held. 1 is the base game's repair; -1 plays none.", category: "Animation")]
	protected int m_iWrenchAnimationCommand;
	// Cancellation must stop the started gadget even after a tool switch.
	protected SCR_SupportStationGadgetComponent m_AnimatingWrench;
	protected IEntity m_AnimatingUser;

	protected bool IsUserAble(IEntity user)
	{
		if (!user || user.IsDeleted())
			return false;
		ChimeraCharacter character = ChimeraCharacter.Cast(user);
		if (!character)
			return false;
		CharacterControllerComponent controller = character.GetCharacterController();
		return controller && !controller.IsDead() && !controller.IsUnconscious();
	}

	protected bool HasWrench(IEntity user)
	{
		// Stock repair eligibility requires the gadget in hand, rather than inventory.
		return user && SCR_SupportStationGadgetComponent.GetHeldSupportStationGadget(ESupportStationType.REPAIR, user);
	}

	protected bool IsWithinReach(IEntity user)
	{
		IEntity owner = GetOwner();
		return owner && !owner.IsDeleted() && user && m_fUseRange > 0 && vector.DistanceSq(user.GetOrigin(), owner.CoordToParent(m_vUseOffset)) <= m_fUseRange * m_fUseRange;
	}

	//! Whether the target can take one loop of work now.
	protected bool CanWork()
	{
		return false;
	}

	//! Server: one loop of work on the target.
	protected void DoWork()
	{
	}

	//! The reason shown when the target no longer needs the work.
	protected string GetNoWorkReason()
	{
		return "This no longer needs this work";
	}

	override bool CanBeShownScript(IEntity user)
	{
		if (!super.CanBeShownScript(user) || !IsUserAble(user) || !HasWrench(user) || !IsWithinReach(user))
			return false;
		return CanWork();
	}

	override bool CanBePerformedScript(IEntity user)
	{
		if (!super.CanBeShownScript(user) || !IsUserAble(user))
		{
			SetCannotPerformReason("You cannot use the wrench right now");
			return false;
		}
		if (!HasWrench(user))
		{
			SetCannotPerformReason("Hold a repair wrench");
			return false;
		}
		if (!IsWithinReach(user))
		{
			SetCannotPerformReason("Move closer");
			return false;
		}
		if (!CanWork())
		{
			SetCannotPerformReason(GetNoWorkReason());
			return false;
		}
		SetCannotPerformReason(string.Empty);
		return true;
	}

	//! Animate only on the user's machine, as stock repair does.
	protected SCR_SupportStationGadgetComponent GetAnimatingWrench(IEntity user)
	{
		if (m_iWrenchAnimationCommand < 0 || !user || SCR_PlayerController.GetLocalControlledEntity() != user)
			return null;
		return SCR_SupportStationGadgetComponent.GetHeldSupportStationGadget(ESupportStationType.REPAIR, user);
	}

	override void OnActionStart(IEntity pUserEntity)
	{
		super.OnActionStart(pUserEntity);
		SCR_SupportStationGadgetComponent wrench = GetAnimatingWrench(pUserEntity);
		if (wrench)
		{
			m_AnimatingWrench = wrench;
			m_AnimatingUser = pUserEntity;
			wrench.StartGadgetAnimation(pUserEntity, m_iWrenchAnimationCommand, this);
		}
	}

	override void OnActionCanceled(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		super.OnActionCanceled(pOwnerEntity, pUserEntity);
		if (pUserEntity == m_AnimatingUser)
			StopWrenchAnimation();
	}

	protected void StopWrenchAnimation()
	{
		if (m_AnimatingWrench && m_AnimatingUser && !m_AnimatingUser.IsDeleted())
			m_AnimatingWrench.StopGadgetAnimation(m_AnimatingUser, m_iWrenchAnimationCommand);
		m_AnimatingWrench = null;
		m_AnimatingUser = null;
	}

	void ~PM_WrenchAction()
	{
		StopWrenchAnimation();
	}

	//! Each completed loop of the hold does the work once.
	override void PerformContinuousAction(IEntity pOwnerEntity, IEntity pUserEntity, float timeSlice)
	{
		if (LoopActionUpdate(timeSlice))
			PerformAction(pOwnerEntity, pUserEntity);
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		// Validate the current user, tool, reach and target state on authority at completion.
		if (Replication.IsClient() || pOwnerEntity != GetOwner() || !CanBePerformedScript(pUserEntity))
			return;
		DoWork();
	}

	override bool HasLocalEffectOnlyScript()
	{
		return false;
	}

	override bool CheckOnServerFirstScript()
	{
		return true;
	}

	override bool CanBroadcastScript()
	{
		return false;
	}
}

//! Finds a fitting on this entity or its ancestors.
//! Author as a continuous action with negative Duration and Perform Per Frame enabled.
class PM_FittingWrenchAction : PM_WrenchAction
{
	protected PM_FittingComponent FindFitting()
	{
		IEntity entity = GetOwner();
		while (entity && !entity.IsDeleted())
		{
			PM_FittingComponent fitting = PM_FittingComponent.Cast(entity.FindComponent(PM_FittingComponent));
			if (fitting)
				return fitting;
			entity = entity.GetParent();
		}
		return null;
	}

	protected bool CanOperate(PM_FittingComponent fitting)
	{
		return false;
	}

	protected void Operate(PM_FittingComponent fitting)
	{
	}

	override protected bool CanWork()
	{
		PM_FittingComponent fitting = FindFitting();
		return fitting && CanOperate(fitting);
	}

	override protected void DoWork()
	{
		PM_FittingComponent fitting = FindFitting();
		if (fitting)
			Operate(fitting);
	}

	override protected string GetNoWorkReason()
	{
		return "This fitting no longer needs this work";
	}
}

//! Takes an intact fitting to zero health, so its destruction rule applies.
class PM_DismantleFittingAction : PM_FittingWrenchAction
{
	override protected bool CanOperate(PM_FittingComponent fitting)
	{
		return fitting.CanDismantle();
	}

	override protected void Operate(PM_FittingComponent fitting)
	{
		fitting.Dismantle();
	}
}

//! Each hold loop restores health to the next configured repair step.
class PM_RepairFittingAction : PM_FittingWrenchAction
{
	[Attribute("0.25", UIWidgets.EditBox, "Health fraction per repair step. Each hold loop heals to the next multiple; 1 restores full health.", params: "0.01 1", category: "Repair")]
	protected float m_fRepairStep;

	override protected bool CanOperate(PM_FittingComponent fitting)
	{
		return m_fRepairStep > 0 && fitting.CanRepair();
	}

	override protected void Operate(PM_FittingComponent fitting)
	{
		fitting.Repair(m_fRepairStep);
	}
}

//! Starts the pull that puts a destroyed fitting back into place and reattaches it.
class PM_ResetFittingAction : PM_FittingWrenchAction
{
	override protected bool CanOperate(PM_FittingComponent fitting)
	{
		return fitting.CanReset();
	}

	override protected void Operate(PM_FittingComponent fitting)
	{
		fitting.ResetDestroyed();
	}

	override bool CanBePerformedScript(IEntity user)
	{
		if (!super.CanBePerformedScript(user))
			return false;
		if (!FindFitting().IsOtherEndDown())
			return true;
		SetCannotPerformReason("Reset the other fitting first");
		return false;
	}
}
