// Spawn-point requests cache SCR_SpawnPointSpawnHandlerComponent through the
// respawn-system component. A derived handler authored beside the stock handler
// is not visible through that lookup even though the game-mode entity can find
// it. Preserve the valid stock cache, then opt in at request dispatch only when
// the game mode actually authors the VoroDeploy handler.
class VDEP_PlayerSpawnHandlerRouting
{
	static SCR_SpawnHandlerComponent ResolveHandlerComponent(
		IEntity gameMode,
		SCR_SpawnHandlerComponent fallbackHandler)
	{
		if (!gameMode)
			return fallbackHandler;

		VDEP_PlayerSpawnFinalizationHandlerComponent handler =
			VDEP_PlayerSpawnFinalizationHandlerComponent.Cast(
				gameMode.FindComponent(
					VDEP_PlayerSpawnFinalizationHandlerComponent
				)
			);
		if (handler)
			return handler;
		return fallbackHandler;
	}
}

modded class SCR_SpawnPointRespawnRequestComponent
{
	override SCR_SpawnHandlerComponent GetHandlerComponent()
	{
		IEntity gameMode = null;
		if (GetGame())
			gameMode = GetGame().GetGameMode();
		return VDEP_PlayerSpawnHandlerRouting.ResolveHandlerComponent(
			gameMode,
			super.GetHandlerComponent()
		);
	}
}
