// Race AI navigation probe. Run-RaceNav.ps1 compiles it into a throwaway add-on for one test race; it is never
// part of a shipped project. It logs every racer each second and ends the run when every racer finishes, the race
// ends, or a car is stuck: no 5 m of progress for 30 s, its driver on foot, or its vehicle replaced.
// The probe requests an exact count per team across worlds with different seat allocations.
modded class MS_CompiledMatchupAuthoring
{
	override bool DeriveTeamHardLimits(int maximumPlayers, notnull array<int> hardLimits, out string failureReason)
	{
		if (!super.DeriveTeamHardLimits(maximumPlayers, hardLimits, failureReason))
			return false;

		string requested;
		if (!System.GetCLIParam("raceNavBots", requested) || !m_Matchup.IsAuthoringEnabled())
			return true;

		int bots = requested.ToInt();
		foreach (int index, int seats : hardLimits)
		{
			if (bots < 0 || bots > seats)
			{
				failureReason = string.Format("race probe requested %1 bots for %2 seats", bots, seats);
				return false;
			}
			m_aTeams[index].m_fBotRatio = (bots * 1.0) / seats;
		}
		return true;
	}
}

modded class MS_RaceTrack
{
	vector RaceNavPoint(float distance) { return MS_RacePathGeometry.PointAt(m_aPoints, m_aDistances, distance); }

	// Distance from the course near a course distance, so other legs of a looping course don't count.
	float RaceNavOffset(vector p, float around)
	{
		float distance;
		vector point;
		MS_RacePathGeometry.Project(m_aPoints, m_aDistances, p, distance, point, Math.Max(0, around - 60), Math.Min(GetLength(), around + 60));
		return vector.DistanceXZ(p, point);
	}
}

modded class MS_RaceModeModule
{
	protected bool m_bRaceNavStarted;
	protected bool m_bRaceNavDone;
	protected bool m_bRaceNavStuck;
	protected float m_fRaceNavLogAt;
	protected ref map<int, string> m_mRaceNavPaths = new map<int, string>();
	protected ref map<int, float> m_mRaceNavBest = new map<int, float>();
	protected ref map<int, float> m_mRaceNavBestAt = new map<int, float>();
	protected ref map<int, IEntity> m_mRaceNavVehicles = new map<int, IEntity>();
	protected ref map<int, vector> m_mRaceNavLastPos = new map<int, vector>();
	protected ref array<IEntity> m_aRaceNavFound = {};
	protected ref map<IEntity, int> m_mRaceNavGridIds = new map<IEntity, int>();
	protected ref array<string> m_aRaceNavGridCells = {};

	override MS_EOperationStatus PollMatch(out MS_MatchResult result, out string failureReason)
	{
		if (m_bRaceNavDone) return MS_EOperationStatus.PENDING;
		if (!m_bRaceNavStarted)
		{
			m_bRaceNavStarted = true;
			if (FileIO.FileExists("$profile:racenav-grid.txt")) { RaceNavObjects(); RaceNavGrid(); }
		}
		MS_EOperationStatus status = super.PollMatch(result, failureReason);
		float now = GetGame().GetWorld().GetWorldTime();
		bool allFinished = !m_aRacers.IsEmpty();
		foreach (MS_Racer racer : m_aRacers) if (racer.m_fFinishedAt < 0) allFinished = false;
		if (now - m_fRaceNavLogAt >= 1000)
		{
			m_fRaceNavLogAt = now;
			foreach (int index, MS_Racer racer : m_aRacers) RaceNavLog(index, racer, now);
		}
		foreach (int index, MS_Racer racer : m_aRacers)
		{
			if (m_bRaceNavStuck || racer.m_fFinishedAt >= 0 || !racer.m_Vehicle) continue;
			if (!m_mRaceNavVehicles.Contains(index)) m_mRaceNavVehicles.Set(index, racer.m_Vehicle);
			if (m_mRaceNavVehicles.Get(index) != racer.m_Vehicle) RaceNavStuck(index, racer, "replaced");
			else if (racer.m_bOnFoot) RaceNavStuck(index, racer, "on_foot");
			else if (now - m_fStartedAt > 40000 && m_mRaceNavBestAt.Contains(index) && now - m_mRaceNavBestAt.Get(index) >= 30000) RaceNavStuck(index, racer, "no_progress");
			else m_mRaceNavLastPos.Set(index, racer.m_Vehicle.GetOrigin());
		}
		if (allFinished || m_bRaceNavStuck || status != MS_EOperationStatus.PENDING)
		{
			m_bRaceNavDone = true;
			PrintFormat("RACENAV event=done status=%1 finished=%2 stuck=%3", status, allFinished, m_bRaceNavStuck);
			GetGame().RequestClose();
		}
		return status;
	}

	protected override bool SetNativeDestination(MS_Racer racer, vector target, float handoffRemaining = 0)
	{
		MP_VehicleNavigationComponent navigation = MP_VehicleNavigationComponent.FindNavigation(racer.m_Vehicle);
		bool direct = navigation && navigation.GetDriver().IsDrivingDirect(racer.m_Group);
		AIWaypoint prepared = racer.m_NavigationWaypoint;
		bool started = super.SetNativeDestination(racer, target, handoffRemaining);
		if (!started || !direct) return started;

		string points;
		int count = RaceNavPath(racer.m_Vehicle, points);
		vector angles = racer.m_Vehicle.GetYawPitchRoll();
		PrintFormat("RACENAV event=direct_to_native t=%1 racer=%2 fromOrder=%3 keptMove=%4 pathNodes=%5 position=%6 yaw=%7 points=%8",
			(GetGame().GetWorld().GetWorldTime() - m_fStartedAt) / 1000, m_aRacers.Find(racer), racer.m_iNavigationOrder,
			prepared && prepared == racer.m_NavigationWaypoint, count, racer.m_Vehicle.GetOrigin(), angles[0], points);
		return true;
	}

	protected int RaceNavPath(IEntity vehicle, out string points)
	{
		AICarMovementComponent movement = AICarMovementComponent.Cast(vehicle.FindComponent(AICarMovementComponent));
		array<vector> path = {};
		if (movement) movement.GetCurrentPath(path);
		points = "";
		foreach (vector p : path) points += string.Format("%1,%2;", Math.Round(p[0]), Math.Round(p[2]));
		return path.Count();
	}

	protected void RaceNavLog(int index, MS_Racer racer, float now)
	{
		if (!racer.m_Vehicle) return;
		vector pos = racer.m_Vehicle.GetOrigin();
		float speed;
		Physics physics = racer.m_Vehicle.GetPhysics();
		if (physics) speed = physics.GetVelocity().Length() * 3.6;
		string points;
		RaceNavPath(racer.m_Vehicle, points);
		if (points != m_mRaceNavPaths.Get(index)) PrintFormat("RACENAV event=path racer=%1 order=%2 points=%3", index, racer.m_iNavigationOrder, points);
		m_mRaceNavPaths.Set(index, points);
		if (!m_mRaceNavBest.Contains(index) || racer.m_fTrackDistance > m_mRaceNavBest.Get(index) + 5)
		{
			m_mRaceNavBest.Set(index, racer.m_fTrackDistance);
			m_mRaceNavBestAt.Set(index, now);
		}
		string where = string.Format("x=%1 z=%2", pos[0], pos[2]);
		VehicleWheeledSimulation wheels = VehicleWheeledSimulation.Cast(racer.m_Vehicle.FindComponent(VehicleWheeledSimulation));
		if (wheels) where += " brake=" + wheels.GetBrake().ToString();
		PrintFormat("RACENAV event=car t=%1 racer=%2 %3 s=%4 off=%5 order=%6 kmh=%7 lines=%8 finished=%9", (now - m_fStartedAt) / 1000, index, where,
			racer.m_fTrackDistance, m_Track.RaceNavOffset(pos, racer.m_fTrackDistance), racer.m_iNavigationOrder, speed, racer.m_iLinesCrossed, racer.m_fFinishedAt >= 0);
	}

	protected void RaceNavStuck(int index, MS_Racer racer, string reason)
	{
		m_bRaceNavStuck = true;
		vector at = m_mRaceNavLastPos.Get(index);
		PrintFormat("RACENAV event=stuck racer=%1 reason=%2 x=%3 z=%4 s=%5 best=%6 order=%7", index, reason, at[0], at[2], racer.m_fTrackDistance,
			m_mRaceNavBest.Get(index), racer.m_iNavigationOrder);
		m_aRaceNavFound.Clear();
		at[1] = GetGame().GetWorld().GetSurfaceY(at[0], at[2]) + 1;
		GetGame().GetWorld().QueryEntitiesBySphere(at, 6, RaceNavAdd, null, EQueryEntitiesFlags.ALL);
		// What the car is up against: everything near it but the car itself and characters.
		foreach (IEntity e : m_aRaceNavFound)
		{
			IEntity root = e.GetRootParent();
			if (!root) root = e;
			if (root == m_mRaceNavVehicles.Get(index) || root == racer.m_Vehicle || ChimeraCharacter.Cast(root)) continue;
			vector mins, maxs;
			e.GetWorldBounds(mins, maxs);
			int kind;
			if (e.GetPhysics()) kind = 1 + e.GetPhysics().IsDynamic();
			PrintFormat("RACENAV event=near class=%1 physics=%2 min=%3 max=%4 prefab=%5", e.ClassName(), kind, mins, maxs, RaceNavName(e));
		}
	}

	protected bool RaceNavAdd(IEntity e) { m_aRaceNavFound.Insert(e); return true; }

	protected bool RaceNavSolid(IEntity e)
	{
		if (!e.GetPhysics() || e.GetPhysics().IsDynamic()) return true;
		vector mins, maxs;
		e.GetWorldBounds(mins, maxs);
		if (maxs[1] - GetGame().GetWorld().GetSurfaceY(e.GetOrigin()[0], e.GetOrigin()[2]) < 0.2) return true;
		if (!m_aRaceNavFound.Contains(e)) m_aRaceNavFound.Insert(e);
		return true;
	}

	protected static string RaceNavName(IEntity e)
	{
		if (!e) return "";
		EntityPrefabData data = e.GetPrefabData();
		if (data && !data.GetPrefabName().IsEmpty()) return data.GetPrefabName();
		VObject mesh = e.GetVObject();
		if (mesh) return mesh.GetResourceName();
		return "";
	}

	// Every static object with collision within 30 m of the course and above kerb height, plants and gates included.
	protected void RaceNavObjects()
	{
		m_aRaceNavFound.Clear();
		for (float d = 0; d <= m_Track.GetLength(); d += 10)
		{
			vector p = m_Track.RaceNavPoint(d);
			p[1] = GetGame().GetWorld().GetSurfaceY(p[0], p[2]) + 1;
			GetGame().GetWorld().QueryEntitiesBySphere(p, 32, RaceNavSolid, null, EQueryEntitiesFlags.STATIC);
		}
		foreach (IEntity e : m_aRaceNavFound)
		{
			vector mins, maxs;
			e.GetWorldBounds(mins, maxs);
			PrintFormat("RACENAV event=object class=%1 min=%2,%3 max=%4,%5 prefab=%6", e.ClassName(), mins[0], mins[2], maxs[0], maxs[2], RaceNavName(e));
		}
		PrintFormat("RACENAV event=objects_done count=%1", m_aRaceNavFound.Count());
	}

	// What cars drove through at speed in earlier races: gate arms, doors, signs, railings, plants, kerbs.
	protected static bool RaceNavPassable(string name)
	{
		return name.Contains("RV_") || name.Contains("MS_") || name.Contains("BarGate") || name.Contains("DoorSet")
			|| name.Contains("/Signs/") || name.Contains("PipeRailing") || name.Contains("Bushes") || name.Contains("Plants")
			|| name.Contains("Grass") || name.Contains("Flower") || name.Contains("Clutter") || name.Contains("Kerb")
			|| name.Contains("Curb") || name.Contains("Pavement") || name.Contains("Sidewalk") || name.Contains("Decal")
			|| name.Contains("Stairs");
	}

	protected bool RaceNavGridFilter(notnull IEntity e, vector start = "0 0 0", vector dir = "0 0 0")
	{
		Physics physics = e.GetPhysics();
		if (physics && physics.IsDynamic()) return false;
		if (ChimeraCharacter.Cast(e) || RaceNavPassable(RaceNavName(e))) return false;
		IEntity root = e.GetRootParent();
		return !root || root == e || !RaceNavPassable(RaceNavName(root));
	}

	// Every 1 m cell within 22 m of the course, tested at bumper height for anything solid a car would hit.
	// Cell i,j is world x = origin x + i + 0.5, z = origin z + j + 0.5.
	protected void RaceNavGrid()
	{
		BaseWorld world = GetGame().GetWorld();
		float length = m_Track.GetLength();
		vector lo = m_Track.RaceNavPoint(0);
		vector hi = lo;
		for (float d = 0; d <= length; d += 5)
		{
			vector p = m_Track.RaceNavPoint(d);
			lo[0] = Math.Min(lo[0], p[0]); lo[2] = Math.Min(lo[2], p[2]);
			hi[0] = Math.Max(hi[0], p[0]); hi[2] = Math.Max(hi[2], p[2]);
		}
		int x0 = Math.Floor(lo[0]) - 25;
		int z0 = Math.Floor(lo[2]) - 25;
		int nz = Math.Floor(hi[2]) + 25 - z0;
		PrintFormat("RACENAV event=grid origin=%1,%2", x0, z0);
		set<int> seen = new set<int>();
		TraceSphere trace = new TraceSphere();
		trace.Radius = 0.55;
		trace.LayerMask = EPhysicsLayerPresets.Vehicle;
		trace.Flags = TraceFlags.ENTS;
		TraceParam down = new TraceParam();
		down.LayerMask = EPhysicsLayerPresets.Vehicle;
		down.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		int count;
		int occupied;
		for (float d = 0; d <= length; d += 3)
		{
			vector c = m_Track.RaceNavPoint(d);
			for (int i = Math.Floor(c[0]) - 22 - x0; i <= Math.Floor(c[0]) + 22 - x0; i++)
			{
				for (int j = Math.Floor(c[2]) - 22 - z0; j <= Math.Floor(c[2]) + 22 - z0; j++)
				{
					float x = x0 + i + 0.5;
					float z = z0 + j + 0.5;
					if ((x - c[0]) * (x - c[0]) + (z - c[2]) * (z - c[2]) > 22 * 22 || seen.Contains(i * nz + j)) continue;
					seen.Insert(i * nz + j);
					count++;
					// Stand on a bridge deck when one is under the cell, otherwise on the terrain.
					float ground = world.GetSurfaceY(x, z);
					down.Start = Vector(x, Math.Max(c[1], ground) + 8, z);
					down.End = Vector(x, ground - 1, z);
					down.TraceEnt = null;
					float fraction = world.TraceMove(down, RaceNavGridFilter);
					if (fraction < 1 && down.TraceEnt && !down.TraceEnt.ClassName().Contains("Terrain"))
					{
						IEntity under = down.TraceEnt.GetRootParent();
						if (!under) under = down.TraceEnt;
						if (RaceNavName(under).Contains("Bridge") || RaceNavName(down.TraceEnt).Contains("Bridge"))
							ground = down.Start[1] + (down.End[1] - down.Start[1]) * fraction;
					}
					trace.Start = Vector(x, ground + 0.95, z);
					trace.End = trace.Start;
					trace.TraceEnt = null;
					if (world.TracePosition(trace, RaceNavGridFilter) >= 0 || !trace.TraceEnt) continue;
					occupied++;
					IEntity hit = trace.TraceEnt.GetRootParent();
					if (!hit) hit = trace.TraceEnt;
					if (!m_mRaceNavGridIds.Contains(hit))
					{
						m_mRaceNavGridIds.Set(hit, m_aRaceNavGridCells.Count());
						m_aRaceNavGridCells.Insert("");
					}
					int id = m_mRaceNavGridIds.Get(hit);
					m_aRaceNavGridCells[id] = m_aRaceNavGridCells[id] + string.Format("%1,%2;", i, j);
				}
			}
		}
		foreach (IEntity e, int entityId : m_mRaceNavGridIds)
		{
			string kind = "";
			if (e) kind = e.ClassName();
			PrintFormat("RACENAV event=grid_entity id=%1 class=%2 prefab=%3", entityId, kind, RaceNavName(e));
			string cells = m_aRaceNavGridCells[entityId];
			while (cells.Length() > 900)
			{
				int cut = cells.IndexOfFrom(880, ";");
				PrintFormat("RACENAV event=grid_cells id=%1 cells=%2", entityId, cells.Substring(0, cut + 1));
				cells = cells.Substring(cut + 1, cells.Length() - cut - 1);
			}
			if (cells != "") PrintFormat("RACENAV event=grid_cells id=%1 cells=%2", entityId, cells);
		}
		PrintFormat("RACENAV event=grid_done cells=%1 occupied=%2", count, occupied);
	}
}

modded class MS_LastSurvivorRaceModeModule
{
	override MS_EOperationStatus PollMatch(out MS_MatchResult result, out string failureReason)
	{
		MS_EOperationStatus status = super.PollMatch(result, failureReason);
		float now = GetGame().GetWorld().GetWorldTime();
		if (now - m_fRaceNavLogAt >= 200)
		{
			m_fRaceNavLogAt = now;
			foreach (int index, MS_Racer racer : m_aRacers)
			{
				RaceNavLog(index, racer, now);
				if (!racer.m_Vehicle || !racer.m_Vehicle.GetPhysics()) continue;
				vector at = racer.m_Vehicle.GetOrigin();
				float forward = vector.Dot(racer.m_Vehicle.GetPhysics().GetVelocity(), racer.m_Vehicle.GetTransformAxis(2)) * 3.6;
				AIPathfindingComponent finder = AIPathfindingComponent.Cast(racer.m_Vehicle.FindComponent(AIPathfindingComponent));
				vector near;
				int onMesh = -1;
				float gap = -1;
				if (finder)
				{
					onMesh = finder.GetClosestPositionOnNavmesh(at, Vector(0.5, 3, 0.5), near);
					if (finder.GetClosestPositionOnNavmesh(at, Vector(8, 4, 8), near)) gap = vector.DistanceXZ(at, near);
				}
				PrintFormat("RACENAV event=fwd t=%1 racer=%2 fwd=%3 onmesh=%4 gap=%5", (now - m_fStartedAt) / 1000, index, forward, onMesh, gap);
			}
		}
		if (status != MS_EOperationStatus.PENDING && !m_bRaceNavDone)
		{
			m_bRaceNavDone = true;
			PrintFormat("RACENAV event=done status=%1", status);
			GetGame().RequestClose();
		}
		return status;
	}
}
