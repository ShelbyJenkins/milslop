// Core is an active game-mode dependency: an authoritative scenario that loads
// it must host exactly one configured identity component. This bootstrap is
// what makes the zero-component case observable.
class OPZO_StartupFailure
{
	static void Abort(string reason)
	{
		PrintFormat(
			"OnePointZeroOne Identity: aborting authoritative scenario reason='%1'",
			reason,
			level: LogLevel.ERROR
		);

		if (!GetGame())
			return;

		GameStateTransitions.RequestGameTerminateTransition();
	}
}

modded class SCR_BaseGameMode
{
	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);
		if (!Replication.IsServer())
			return;

		ref array<Managed> components = {};
		int componentCount = owner.FindComponents(OPZO_BodyIdentityComponent, components);
		if (componentCount == 1)
			return;

		string reason = string.Format(
			"authoritative game mode must contain exactly one OPZO_BodyIdentityComponent; found %1",
			componentCount
		);
		PrintFormat(
			"OnePointZeroOne Identity: FATAL startup preflight failed reason='%1'",
			reason,
			level: LogLevel.ERROR
		);
		GetGame().GetCallqueue().CallLater(OPZO_AbortInvalidComponentCount, 0, false, reason);
	}

	protected void OPZO_AbortInvalidComponentCount(string reason)
	{
		OPZO_StartupFailure.Abort(reason);
	}
}
