// Observes real loaded authoring and director-owned funnels.
// Opt-in fixture component; never installed on a shipping game mode.
[ComponentEditorProps(category: "GameScripted/AggressiveLoitering/Testing")]
class AL_ArenaGeometryValidationComponentClass : SCR_BaseGameModeComponentClass {}
class AL_ArenaGeometryValidationComponent : SCR_BaseGameModeComponent
{
	protected RV_PlayZoneComponent m_Provider;
	protected RV_TornadoDirectorComponent m_Director;
	protected ref array<IEntity> m_Seen = {};
	protected int m_iTicks;
	protected int m_iStage;
	protected int m_iSpawns;
	protected bool m_bFailed;
	protected bool m_bGeometryObserved;
	protected float m_fMinimum = float.MAX;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		GetGame().GetCallqueue().CallLater(Begin, 1000, false);
	}
	protected void Begin()
	{
		if (!ValidateAuthoringRegressions()) return;
		m_Provider = RV_PlayZoneComponent.Cast(GetOwner().FindComponent(RV_PlayZoneComponent));
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Cast(GetOwner().FindComponent(RV_RuntimeComponent));
		if (!m_Provider || !runtime || !runtime.GetRuntimeEntity()) { Fail("runtime_missing"); return; }
		m_Director = RV_TornadoDirectorComponent.Cast(runtime.GetRuntimeEntity().FindComponent(RV_TornadoDirectorComponent));
		GetGame().GetCallqueue().CallLater(Sample, 250, true);
	}

	protected bool ValidateAuthoringRegressions()
	{
		World world = GetOwner().GetWorld();
		MS_ArenaEntityStraight explicitOnly = MS_ArenaEntityStraight.Cast(world.FindEntityByName("ExplicitOnly"));
		MS_ArenaEntityStraight bounded = MS_ArenaEntityStraight.Cast(world.FindEntityByName("outside"));
		RV_ZoneShape bounds;
		string failure;
		if (!explicitOnly || !explicitOnly.BuildSpawnArea(bounds, failure, false) || bounds)
		{ Fail("explicit_zones_require_unneeded_spawn_area"); return false; }
		if (explicitOnly.BuildSpawnArea(bounds, failure, true)
			|| failure != "straight_arena_requires_valid_MS_SpawnAreaStraight")
		{ Fail("random_spawning_accepted_without_spawn_area"); return false; }
		if (!bounded || !bounded.BuildSpawnArea(bounds, failure, false) || !bounds || !bounds.IsValid())
		{ Fail("optional_authored_spawn_area_not_preserved"); return false; }

		MS_ArenaEntityClosed invalid = MS_ArenaEntityClosed.Cast(world.FindEntityByName("InvalidRounded"));
		RV_CompiledVeilDescriptor descriptor;
		if (!invalid || RV_ZoneAuthoringCompiler.BuildVeilDescriptor(invalid, null, null, descriptor, failure)
			|| failure != "control_polygon_invalid")
		{ Fail("crossed_control_compiled_veil_accepted"); return false; }
		return ValidateStraightWallPath();
	}

	protected bool ValidateStraightWallPath()
	{
		World world = GetOwner().GetWorld();
		MS_ArenaEntityStraight arena = MS_ArenaEntityStraight.Cast(world.FindEntityByName("ExplicitOnly"));
		RV_StraightWallPathEntity path = RV_StraightWallPathEntity.Cast(world.FindEntityByName("TravelPath"));
		array<vector> anchors;
		bool closed;
		if (!arena || !path
			|| !RV_PolygonFootprint.GetWorldAnchors(arena, anchors, closed))
		{ Fail("path_marker_fixture_missing"); return false; }
		array<IEntity> owners = {arena};
		array<ref RV_CompiledZoneAuthoring> zones = {};
		string failure;
		if (!RV_ZoneAuthoringCompiler.CompileZones(world, owners, zones, failure) || zones.Count() != 1)
		{ Fail("path_marker_rejected:" + failure); return false; }
		RV_CompiledVeilDescriptor descriptor = zones[0].m_Veil;
		if (!descriptor || descriptor.m_MotionEntity != path)
		{ Fail("path_marker_not_compiled"); return false; }
		if (descriptor.m_aLinePoints.Count() != 2
			|| vector.Distance(descriptor.m_aLinePoints[0], anchors[0]) > 0.001
			|| vector.Distance(descriptor.m_aLinePoints[1], anchors[1]) > 0.001)
		{ Fail("path_repositioned_authored_wall"); return false; }
		RV_StraightWallSchedule schedule;
		RV_ZoneStraightWall finish = new RV_ZoneStraightWall();
		descriptor.ConfigureStraightShape(finish, 1);
		vector inward, finishInward;
		RV_VeilGeometry.ComputeLineInwardNormal(anchors[0], anchors[1], descriptor.m_bLineInsideIsLeft, inward);
		finish.GetBoundaryInwardNormal(finish.GetCentre(), finishInward);
		if (!RV_StraightWallPath.ResolveSchedule(descriptor, descriptor.m_Motion, schedule, failure)
			|| schedule.GetDistanceAtTime(23 - descriptor.m_Motion.m_fStartDelaySeconds) < schedule.m_fLength
			|| vector.Distance(finish.GetCentre(), (anchors[0] + anchors[1]) * 0.5 + Vector(24, 0, 32)) > 0.01
			|| vector.Distance(finishInward, inward) > 0.0001)
		{ Fail("path_position_or_heading"); return false; }
		vector originalPosition = path.GetOrigin();
		RV_CompiledVeilDescriptor translated;
		path.SetOrigin(originalPosition + Vector(0, 0, 10));
		bool compiled = RV_ZoneAuthoringCompiler.BuildVeilDescriptor(arena, null, path, translated, failure);
		path.SetOrigin(originalPosition);
		if (compiled || failure != "straight_wall_path_must_be_horizontal_unscaled_and_start_at_wall_centre")
		{ Fail("path_disconnected_from_start_accepted"); return false; }
		float originalSpeed = descriptor.m_aMovementPoints[0].m_fSpeedMetresPerSecond;
		descriptor.m_aMovementPoints[0].m_fSpeedMetresPerSecond = 51;
		float speed;
		bool speedAccepted = RV_StraightWallPath.ResolveSpeed(descriptor, descriptor.m_Motion, speed, failure);
		descriptor.m_aMovementPoints[0].m_fSpeedMetresPerSecond = originalSpeed;
		if (speedAccepted
			|| failure.IndexOf("straight_wall_point_invalid_speed_or_transition") != 0)
		{ Fail("path_bypassed_speed_limit"); return false; }
		return true;
	}
	protected void Sample()
	{
		if (m_bFailed) return;
		m_iTicks++;
		if (!m_Provider.IsReady() || !m_Director || !m_Director.IsRunning())
		{
			if (m_iTicks > 60) Fail("runtime_not_ready");
			return;
		}
		if (!m_bGeometryObserved && m_iTicks >= 12)
		{
			if (!ObserveGeometry()) return;
			m_bGeometryObserved = true;
		}
		array<IEntity> tornadoes = {};
		m_Director.GetActiveTornadoes(tornadoes);
		foreach (IEntity tornado : tornadoes)
		{
			C3Tornado_Component funnel = C3Tornado_Component.Cast(tornado.FindComponent(C3Tornado_Component));
			if (!funnel) { Fail("missing_funnel"); return; }
			if (m_Seen.Find(tornado) < 0)
			{
				m_Seen.Insert(tornado);
				m_iSpawns++;
				float spawnDistance = m_Provider.GetZoneShape().SignedDistance(funnel.RV_GetSpawnPosition());
				if (spawnDistance < 0 || Math.AbsFloat(spawnDistance - 5) > 0.1) { Fail("spawn_inside_or_away_from_wall"); return; }
			}
			float distance = m_Provider.GetZoneShape().SignedDistance(tornado.GetOrigin());
			m_fMinimum = Math.Min(m_fMinimum, distance);
			if (m_iStage == 0 && distance < 4) { Fail("forbidden_play_area_entry"); return; }
			if (distance > 16) { Fail("outer_wall_exit"); return; }
		}
		if (m_iTicks < 240) return;
		if (m_iSpawns == 0) { Fail("no_native_spawns"); return; }
		if (m_iStage == 0)
		{
			m_iStage = 1; m_iTicks = 0; m_iSpawns = 0; m_Seen.Clear();
			m_fMinimum = float.MAX;
			if (!m_Provider.SelectZoneById("roam")) Fail("selection_failed");
			return;
		}
		if (m_fMinimum >= 0) { Fail("allowed_entry_not_observed"); return; }
		Print("AL_ARENA_GEOMETRY event=complete result=pass");
		GetGame().GetCallqueue().Remove(Sample);
	}
	protected bool ObserveGeometry()
	{
		RV_ZoneStraightWall wall = RV_ZoneStraightWall.Cast(m_Provider.GetZoneShape());
		if (!wall || wall.GetAbsoluteTopY() < 10000 || !wall.Contains(Vector(10000, 1, 150)) || wall.Contains(Vector(128, 1, 120)))
		{ Fail("half_plane_or_sky_height"); return false; }
		MS_ArenaEntityStraight arena = MS_ArenaEntityStraight.Cast(GetOwner().GetWorld().FindEntityByName(m_Provider.GetActiveZoneId()));
		RV_ZoneShape bounds;
		string reason;
		if (!arena || !arena.BuildSpawnArea(bounds, reason)) { Fail("spawn_bounds_" + reason); return false; }
		MS_VoroRainbowVeilPlayArea spawnArea = new MS_VoroRainbowVeilPlayArea();
		spawnArea.SetSpawnBounds(bounds);
		spawnArea.BeginQuery();
		if (!spawnArea.Contains(Vector(128, 1, 150)) || spawnArea.Contains(Vector(128, 1, 120)) || spawnArea.Contains(Vector(200, 1, 150)))
		{ Fail("spawn_clipping"); return false; }
		return true;
	}
	protected void Fail(string reason)
	{
		m_bFailed = true;
		PrintFormat("AL_ARENA_GEOMETRY event=failed reason=%1", reason, level: LogLevel.ERROR);
		GetGame().GetCallqueue().Remove(Sample);
	}
	override void OnDelete(IEntity owner)
	{
		if (GetGame())
		{
			GetGame().GetCallqueue().Remove(Begin);
			GetGame().GetCallqueue().Remove(Sample);
		}
		super.OnDelete(owner);
	}
}
