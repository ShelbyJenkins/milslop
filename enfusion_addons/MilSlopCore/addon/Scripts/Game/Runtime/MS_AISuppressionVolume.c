class MS_AISuppressionVolume
{
	static bool RequireInput(Node node, string port, AIAgent owner)
	{
		SCR_AISuppressionVolumeBase volume;
		if (node.GetVariableIn(port, volume) && volume)
			return true;

		// Failing the node alone leaves the parallel suppression tree running.
		SCR_AIUtilityComponent utility = SCR_AIUtilityComponent.Cast(owner.FindComponent(SCR_AIUtilityComponent));
		if (!utility)
			return false;

		SCR_AISuppressBehavior action = SCR_AISuppressBehavior.Cast(utility.GetExecutedAction());
		if (action && action.GetActionState() == EAIActionState.RUNNING)
			action.Fail();
		return false;
	}
}

modded class SCR_AIGetSuppressionVolumeCenterPosition
{
	override ENodeResult EOnTaskSimulate(AIAgent owner, float dt)
	{
		if (!MS_AISuppressionVolume.RequireInput(this, SUPPRESSION_VOLUME, owner))
			return ENodeResult.FAIL;
		return super.EOnTaskSimulate(owner, dt);
	}
}

modded class SCR_AIGetSuppressionVolumeLine
{
	override ENodeResult EOnTaskSimulate(AIAgent owner, float dt)
	{
		if (!MS_AISuppressionVolume.RequireInput(this, SUPPRESSION_VOLUME_PORT, owner))
			return ENodeResult.FAIL;
		return super.EOnTaskSimulate(owner, dt);
	}
}
