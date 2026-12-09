// Every combat round starts with one authority-owned TastyWax mortar flare
// above each enabled spawn zone of each team in the matchup, lit in that
// team's SaltLine display color. Random-in-arena teams own no zones and get
// no flare. Each drop is one-shot: the native event owns its descent and
// expiry, and nothing replaces a flare once it burns out.
class AL_SpawnZoneFlares
{
	// Keeps a concave zone's flare inside the zone rather than on its edge.
	protected static const float AL_SPAWN_ZONE_FLARE_EDGE_CLEARANCE_M = 2;
	protected static const float AL_SPAWN_ZONE_FLARE_DEPLOY_HEIGHT_M = 100;

	// Parallel lists resolved when the matchup is selected, so the round-start
	// frame only reads team colors and orders the drops.
	protected ref array<string> m_aZoneTeamKeys = {};
	protected ref array<vector> m_aZoneGroundPositions = {};
	protected ref array<IEntity> m_aDrops = {};

	// Resolves one ground position inside each enabled zone of the matchup's
	// zone-spawning teams. Replaces any earlier matchup's positions.
	void SelectMatchup(notnull MS_CompiledMatchupAuthoring matchup, notnull BaseWorld world)
	{
		m_aZoneTeamKeys.Clear();
		m_aZoneGroundPositions.Clear();
		foreach (MS_CompiledMatchupTeamAuthoring team : matchup.m_aTeams)
		{
			if (team.m_bRandomSpawnInArena)
				continue;

			foreach (MS_TeamSpawnZoneEntity zone : team.m_aSpawnZones)
			{
				array<vector> footprint;
				if (!VDEP_PolygonFootprint.GetWorldFootprint(zone, footprint))
				{
					PrintFormat(
						"AL_MATCH event=spawn_zone_flare_skipped matchup=%1 team=%2 reason=invalid_zone_footprint",
						matchup.m_sMatchupId,
						team.m_sTeamKey,
						level: LogLevel.WARNING
					);
					continue;
				}

				// The vertex mean can fall outside a concave zone.
				VDEP_PlayAreaPolygon polygon = new VDEP_PlayAreaPolygon();
				polygon.Configure(footprint);
				vector position = polygon.GetCentre();
				vector interior;
				if (polygon.FindNearestInterior(
					position, AL_SPAWN_ZONE_FLARE_EDGE_CLEARANCE_M, interior))
				{
					position = interior;
				}
				position[1] = world.GetSurfaceY(position[0], position[2]);

				m_aZoneTeamKeys.Insert(team.m_sTeamKey);
				m_aZoneGroundPositions.Insert(position);
			}
		}
	}

	// Authority only. Replaces any flares from an earlier round.
	void Drop(notnull SL_TeamSelectionComponent saltLine, int matchSequence)
	{
		Clear();
		foreach (int index, string teamKey : m_aZoneTeamKeys)
		{
			int color;
			if (!saltLine.TryGetTeamDisplayColor(teamKey, color))
			{
				PrintFormat(
					"AL_MATCH event=spawn_zone_flare_skipped sequence=%1 team=%2 reason=team_color_unavailable",
					matchSequence,
					teamKey,
					level: LogLevel.WARNING
				);
				continue;
			}

			// SaltLine packs ARGB; the flare takes the RGB channels.
			TW_MortarFlareDropComponent drop = TW_MortarFlareDropComponent.Drop(
				m_aZoneGroundPositions[index],
				(color >> 16) & 255,
				(color >> 8) & 255,
				color & 255,
				AL_SPAWN_ZONE_FLARE_DEPLOY_HEIGHT_M
			);
			if (drop)
				m_aDrops.Insert(drop.GetOwner());
		}

		PrintFormat(
			"AL_MATCH event=spawn_zone_flares_dropped sequence=%1 zones=%2 flares=%3",
			matchSequence,
			m_aZoneTeamKeys.Count(),
			m_aDrops.Count(),
			level: LogLevel.DEBUG
		);
	}

	// Cancels pending deployments and removes flares still in flight.
	void Clear()
	{
		foreach (IEntity drop : m_aDrops)
		{
			if (!drop || drop.IsDeleted())
				continue;

			TW_MortarFlareDropComponent component = TW_MortarFlareDropComponent.Cast(
				drop.FindComponent(TW_MortarFlareDropComponent));
			if (component)
				component.CancelModuleServer();
			SCR_EntityHelper.DeleteEntityAndChildren(drop);
		}
		m_aDrops.Clear();
	}
}
