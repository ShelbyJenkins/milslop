//! Shared life, reach and authority checks for single-anchor and whole-boat commands.
class PM_BoatAnchorCommandAction : SCR_ScriptedUserAction
{
	[Attribute("3", UIWidgets.EditBox, "Maximum user distance, in metres. Nested Controls use their origin; boat-bound commands use registered context positions. Rechecked on the server at completion.", params: "0.1 inf", category: "Anchor controls")]
	protected float m_fUseRange;

	protected bool UsesRegisteredContexts() { return false; }

	protected bool CanUseControls(IEntity user)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(user);
		if (!character || character.IsDeleted())
			return false;
		CharacterControllerComponent controller = character.GetCharacterController();
		return controller && !controller.IsDead() && !controller.IsUnconscious() && super.CanBeShownScript(user) && IsWithinReach(user);
	}

	override bool CanBeShownScript(IEntity user)
	{
		return CanUseControls(user);
	}

	override bool CanBePerformedScript(IEntity user)
	{
		bool available = CanUseControls(user);
		if (!available)
			SetCannotPerformReason("Move closer to the anchor controls");
		return available;
	}

	protected bool IsWithinReach(IEntity user)
	{
		if (!user || !GetOwner())
			return false;
		float rangeSq = m_fUseRange * m_fUseRange;
		if (!UsesRegisteredContexts())
			return vector.DistanceSq(user.GetOrigin(), GetOwner().GetOrigin()) <= rangeSq;
		// Server reach uses authored contexts, never a client-supplied position.
		ActionsManagerComponent manager = GetActionsManager();
		if (!manager)
			return false;
		array<UserActionContext> contexts = {};
		manager.GetContextList(contexts);
		foreach (UserActionContext context : contexts)
		{
			if (GetContextIndex(context.GetContextName()) >= 0 && vector.DistanceSq(user.GetOrigin(), context.GetOrigin()) <= rangeSq)
				return true;
		}
		return false;
	}

	protected bool LowersAnchor() { return false; }

	override bool HasLocalEffectOnlyScript() { return false; }
	override bool CheckOnServerFirstScript() { return true; }
	override bool CanBroadcastScript() { return false; }
}

//! Nested Controls resolve their assembly by ancestry. Vehicle actions use a boat-local
//! Anchor Id binding so seated interaction collection can use the boat's existing context.
class PM_BoatAnchorAction : PM_BoatAnchorCommandAction
{
	[Attribute("", UIWidgets.EditBox, "Boat-bound actions use this assembly's Anchor Id and an existing helm context in Parent Context List. Empty resolves the enclosing assembly.", category: "Anchor controls")]
	protected string m_sAnchorId;

	override protected bool UsesRegisteredContexts()
	{
		return !m_sAnchorId.IsEmpty();
	}

	protected PM_BoatAnchorComponent FindAnchor()
	{
		if (!m_sAnchorId.IsEmpty())
			return PM_BoatAnchorComponent.FindOnBoat(GetOwner(), m_sAnchorId);
		IEntity entity = GetOwner();
		while (entity && !entity.IsDeleted())
		{
			PM_BoatAnchorComponent anchor = PM_BoatAnchorComponent.Cast(entity.FindComponent(PM_BoatAnchorComponent));
			if (anchor)
				return anchor;
			entity = entity.GetParent();
		}
		return null;
	}

	override bool CanBeShownScript(IEntity user)
	{
		if (!super.CanBeShownScript(user))
			return false;
		PM_BoatAnchorComponent anchor = FindAnchor();
		if (!anchor || !anchor.IsReady() || !anchor.CanUserOperate(user))
			return false;
		if (LowersAnchor())
			return !anchor.IsDeployed();
		return anchor.IsDeployed();
	}

	override bool CanBePerformedScript(IEntity user)
	{
		if (!super.CanBePerformedScript(user))
			return false;
		PM_BoatAnchorComponent anchor = FindAnchor();
		if (!anchor || !anchor.IsReady() || anchor.IsDeployed() == LowersAnchor())
		{
			SetCannotPerformReason("Anchor state has changed");
			return false;
		}
		if (anchor.IsOperating())
		{
			SetCannotPerformReason("Anchor winch is already running");
			return false;
		}
		if (!anchor.CanUserOperate(user))
		{
			SetCannotPerformReason("Only this boat's driver can operate the anchors");
			return false;
		}
		string reason;
		if (LowersAnchor() && !anchor.CanLower(reason))
		{
			SetCannotPerformReason(reason);
			return false;
		}
		SetCannotPerformReason(string.Empty);
		return true;
	}

	override bool GetActionNameScript(out string outName)
	{
		PM_BoatAnchorComponent anchor = FindAnchor();
		if (!anchor)
			return false;
		if (anchor.IsOperating())
		{
			string operation = "Weighing ";
			if (anchor.GetOperation() == PM_EAnchorOperation.LOWERING)
				operation = "Lowering ";
			outName = operation + anchor.GetAnchorLabel() + string.Format(" (%1 s)", Math.Ceil(anchor.GetOperationSecondsRemaining()));
		}
		else if (LowersAnchor())
			outName = "Lower " + anchor.GetAnchorLabel();
		else
			outName = "Weigh " + anchor.GetAnchorLabel();
		if (anchor.HasBrokenLine())
			outName += " (broken)";
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (Replication.IsClient() || pOwnerEntity != GetOwner() || !CanBePerformedScript(pUserEntity))
			return;
		PM_BoatAnchorComponent anchor = FindAnchor();
		anchor.BeginOperation(LowersAnchor());
	}

	//! Native Duration is the progress bar's range; the assembly owns the actual shared hold time.
	override float GetActionProgressScript(float fProgress, float timeSlice)
	{
		PM_BoatAnchorComponent anchor = FindAnchor();
		if (!anchor)
			return fProgress;
		return fProgress + timeSlice * GetActionDuration() / anchor.GetCommandHoldTime();
	}
}

class PM_LowerAnchorAction : PM_BoatAnchorAction
{
	override protected bool LowersAnchor() { return true; }
}

class PM_WeighAnchorAction : PM_BoatAnchorAction {}

//! A single held command for the assemblies belonging to this boat. Carried boats have
//! their own nearest dynamic body and are excluded by GetOnBoat.
class PM_AllBoatAnchorsAction : PM_BoatAnchorCommandAction
{
	protected float m_fGroupHoldTime = 0.1;

	override protected bool UsesRegisteredContexts() { return true; }

	//! Include unavailable candidates only to retain a disabled menu entry and its reason.
	protected void GetRequiredAnchors(IEntity user, notnull array<PM_BoatAnchorComponent> required, bool requireAvailable, out string reason)
	{
		required.Clear();
		reason = "No anchors require this command";
		array<PM_BoatAnchorComponent> anchors = {};
		PM_BoatAnchorComponent.GetOnBoat(PM_BoatAnchorComponent.FindBoatBody(GetOwner()), anchors);
		foreach (PM_BoatAnchorComponent anchor : anchors)
		{
			if (!anchor.IsReady() || anchor.IsDeployed() == LowersAnchor() || anchor.IsOperating())
				continue;
			if (!anchor.CanUserOperate(user))
			{
				reason = "Only this boat's driver can operate the anchors";
				continue;
			}
			string lowerReason;
			if (requireAvailable && LowersAnchor() && !anchor.CanLower(lowerReason))
			{
				reason = lowerReason;
				continue;
			}
			required.Insert(anchor);
		}
		if (!required.IsEmpty())
			reason = string.Empty;
	}

	override bool CanBeShownScript(IEntity user)
	{
		if (!super.CanBeShownScript(user))
			return false;
		array<PM_BoatAnchorComponent> required = {};
		string reason;
		GetRequiredAnchors(user, required, false, reason);
		return !required.IsEmpty();
	}

	override bool CanBePerformedScript(IEntity user)
	{
		if (!super.CanBePerformedScript(user))
			return false;
		array<PM_BoatAnchorComponent> required = {};
		string reason;
		GetRequiredAnchors(user, required, true, reason);
		SetCannotPerformReason(reason);
		return !required.IsEmpty();
	}

	override bool GetActionNameScript(out string outName)
	{
		if (LowersAnchor())
			outName = "Lower all anchors";
		else
			outName = "Weigh all anchors";
		array<PM_BoatAnchorComponent> anchors = {};
		PM_BoatAnchorComponent.GetOnBoat(PM_BoatAnchorComponent.FindBoatBody(GetOwner()), anchors);
		int broken;
		foreach (PM_BoatAnchorComponent anchor : anchors)
		{
			if (anchor.IsReady() && anchor.IsDeployed() != LowersAnchor() && anchor.HasBrokenLine())
				broken++;
		}
		if (broken > 0)
			outName += string.Format(" (%1 broken)", broken);
		return true;
	}

	override void OnActionStart(IEntity pUserEntity)
	{
		super.OnActionStart(pUserEntity);
		array<PM_BoatAnchorComponent> anchors = {};
		PM_BoatAnchorComponent.GetOnBoat(PM_BoatAnchorComponent.FindBoatBody(GetOwner()), anchors);
		// Include every assembly so availability changes cannot bypass a longer hold.
		m_fGroupHoldTime = 0.1;
		foreach (PM_BoatAnchorComponent anchor : anchors)
			m_fGroupHoldTime = Math.Max(m_fGroupHoldTime, anchor.GetCommandHoldTime());
	}

	override float GetActionProgressScript(float fProgress, float timeSlice)
	{
		return fProgress + timeSlice * GetActionDuration() / m_fGroupHoldTime;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (Replication.IsClient() || pOwnerEntity != GetOwner() || !super.CanBePerformedScript(pUserEntity))
			return;
		array<PM_BoatAnchorComponent> required = {};
		string reason;
		GetRequiredAnchors(pUserEntity, required, true, reason);
		foreach (PM_BoatAnchorComponent anchor : required)
			anchor.BeginOperation(LowersAnchor());
	}
}

class PM_LowerAllAnchorsAction : PM_AllBoatAnchorsAction
{
	override protected bool LowersAnchor() { return true; }
}

class PM_WeighAllAnchorsAction : PM_AllBoatAnchorsAction {}
