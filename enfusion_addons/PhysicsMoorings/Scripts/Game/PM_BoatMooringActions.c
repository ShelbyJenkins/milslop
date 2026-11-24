class PM_BoatMooringAction : PM_BoatAnchorCommandAction
{
	protected PM_MooringAnchorComponent FindPoint()
	{
		return PM_MooringAnchorComponent.Cast(GetOwner().FindComponent(PM_MooringAnchorComponent));
	}

	override bool CanBeShownScript(IEntity user)
	{
		PM_MooringAnchorComponent point = FindPoint();
		return point && CanUseControls(user) && point.IsPaired() != LowersAnchor();
	}

	override bool CanBePerformedScript(IEntity user)
	{
		if (!CanBeShownScript(user))
		{
			SetCannotPerformReason("Move closer to the available mooring point");
			return false;
		}
		string reason;
		if (LowersAnchor() && !FindPoint().CanTie(reason))
		{
			SetCannotPerformReason(reason);
			return false;
		}
		SetCannotPerformReason("");
		return true;
	}

	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (Replication.IsClient() || pOwnerEntity != GetOwner() || !CanBePerformedScript(pUserEntity))
			return;
		if (LowersAnchor())
			FindPoint().Tie();
		else
			FindPoint().Untie();
	}

	override float GetActionProgressScript(float fProgress, float timeSlice)
	{
		PM_MooringAnchorComponent point = FindPoint();
		if (!point)
			return fProgress;
		return fProgress + timeSlice * GetActionDuration() / point.GetCommandHoldTime();
	}

	override bool GetActionNameScript(out string outName)
	{
		PM_MooringAnchorComponent point = FindPoint();
		if (!point)
			return false;
		outName = "Untie " + point.GetLineLabel();
		if (LowersAnchor())
		{
			outName = "Tie off " + point.GetLineLabel();
			PM_MooringAnchorComponent mate = point.FindMate();
			if (mate)
				outName += " to " + mate.GetLineLabel();
		}
		PM_MooringAnchorComponent controller = point.GetController();
		if (controller && controller.GetCaptureSecondsRemaining() > 0)
			outName += string.Format(" (taking up, %1 s)", Math.Ceil(controller.GetCaptureSecondsRemaining()));
		if (point.HasBrokenLine() || (controller && controller.HasBrokenLine()))
			outName += " (broken)";
		return true;
	}
}

class PM_TieMooringAction : PM_BoatMooringAction
{
	override protected bool LowersAnchor() { return true; }
}

class PM_UntieMooringAction : PM_BoatMooringAction {}
