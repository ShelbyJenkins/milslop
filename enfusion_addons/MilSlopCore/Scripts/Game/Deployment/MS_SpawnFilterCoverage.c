// Hosted-start check that each Random In Arena team's spawn filter leaves a
// valid spawn in its arena outside the matchup's no-spawn zones. VoroDeploy
// checks filtered zones itself.
class MS_SpawnFilterCoverage
{
	static bool Validate(BaseWorld world, MS_CompiledMatchupCatalog catalog,
		VDEP_SpawnGeometryComponent geometry, out string failure)
	{
		failure = "";
		if (!catalog)
			return true;
		foreach (MS_CompiledArenaAuthoring arena : catalog.m_aArenas)
		{
			foreach (MS_CompiledMatchupAuthoring matchup : arena.m_aCompiledMatchups)
			{
				array<ref VDEP_PlayArea> exclusions = {};
				foreach (int noSpawnIndex, MS_NoSpawnZoneEntity noSpawn : matchup.m_aNoSpawnShapes)
				{
					VDEP_NoSpawnAreaBinding binding;
					if (noSpawn && noSpawn.TryBuildBinding(noSpawnIndex, binding) && binding.m_Area)
						exclusions.Insert(binding.m_Area);
				}
				foreach (MS_CompiledMatchupTeamAuthoring team : matchup.m_aTeams)
				{
					if (!VDEP_SoundMap.IsActive(team.m_fRandomSpawnMinimumForest, team.m_fRandomSpawnMinimumCity))
						continue;
					// The same area the bridge gives random placement.
					RV_ZoneShape shape;
					RV_ZoneAuthoringCompiler.TryBuildZoneShape(arena.m_Arena, shape);
					MS_VoroRainbowVeilPlayArea area = new MS_VoroRainbowVeilPlayArea();
					area.SetZoneShape(shape);
					area.SetSpawnBounds(arena.m_SpawnArea);
					VDEP_ESoundMapCoverage coverage = VDEP_ESoundMapCoverage.NO_SPAWN;
					if (geometry)
					{
						coverage = geometry.CheckSoundMapCoverage(world, area,
							team.m_fRandomSpawnMinimumForest, team.m_fRandomSpawnMinimumCity, exclusions);
					}
					if (coverage == VDEP_ESoundMapCoverage.SPAWNABLE)
						continue;
					failure = "random_spawn_filter_has_no_valid_spawn";
					if (coverage == VDEP_ESoundMapCoverage.NO_DATA)
						failure = "random_spawn_filter_without_sound_map";
					failure += string.Format(":%1:%2:%3", arena.GetArenaId(), matchup.m_sMatchupId, team.m_sTeamKey);
					return false;
				}
			}
		}
		return true;
	}
}
