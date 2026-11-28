// Concrete modes own their configuration and effective matchup duration.
class MS_AuthoredModeFactory : MS_ModeFactory
{
	// Checks one of this mode's matchups as the world compiles and records what its matches need.
	bool AddMatchup(MS_ScenarioCompiledAuthoring compiled, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry, out string failureReason) { failureReason = ""; return true; }
	bool ConfigureRuntime(MS_ScenarioCompiledAuthoring compiled, out string reason) { reason = ""; return true; }
	int ResolveTimeLimitSeconds(MS_MatchupEntity matchup) { return 0; }
	// Seconds the mode waits inside the host's STARTING phase after placement.
	int ResolveStartDelaySeconds(MS_MatchupEntity matchup) { return 0; }

	// Startup checks of the game-mode services this mode's matches use.
	void ValidateServices(MS_StartupContext context) {}

	// Startup checks of everything a match of this entry resolves before it
	// plays. Report each problem through context.Fail.
	void ValidateEntry(MS_StartupContext context, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry) {}
	// Placement checks run after VoroDeploy has compiled the world's arenas.
	void ValidateSpawnAreas(MS_StartupContext context, MS_CompiledArenaAuthoring arena, MS_CompiledMatchupAuthoring entry) {}
}
