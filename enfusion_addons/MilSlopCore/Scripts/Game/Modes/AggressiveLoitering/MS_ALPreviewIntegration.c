// Match services stay dormant during base-world play and Workbench previews.
modded class AL_RuntimeConfigComponent
{
	override void OnGameModeStart()
	{
		if (!MS_WorldRootEntity.IsGameplaySuppressed())
			super.OnGameModeStart();
	}
}

modded class AL_TeamScoreComponent
{
	override void OnGameModeStart()
	{
		if (!MS_WorldRootEntity.IsGameplaySuppressed())
			super.OnGameModeStart();
	}
}

modded class AL_BotPopulationComponent
{
	override void OnGameModeStart()
	{
		if (!MS_WorldRootEntity.IsGameplaySuppressed())
			super.OnGameModeStart();
	}
}
