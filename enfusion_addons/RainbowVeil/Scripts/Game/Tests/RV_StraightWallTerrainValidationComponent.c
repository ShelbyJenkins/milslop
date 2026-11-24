// Moving straight-wall checks on real Everon terrain.
[ComponentEditorProps(category: "GameScripted/RainbowVeil/Testing", description: "Everon wall travel clearance and moved collision validation")]
class RV_StraightWallTerrainValidationComponentClass : SCR_BaseGameModeComponentClass {}

// This capture has no characters or vehicles, and its alignment check traces
// the whole in-world crossing, so every collision host stays live here.
modded class RV_BoundaryCurtainComponent
{
	override protected bool UseWallCollisionProximity()
	{
		return !RV_StraightWallTerrainValidationComponent.s_bCapturing && super.UseWallCollisionProximity();
	}
}

class RV_StraightWallTerrainValidationComponent : SCR_BaseGameModeComponent
{
	static bool s_bCapturing;
	protected RV_PlayZoneComponent m_Provider;
	protected RV_VeilMotionComponent m_Motion;
	protected RV_BoundaryCurtainComponent m_Curtain;
	protected int m_iStage;
	protected int m_iStarted;
	protected int m_iBuilds;
	protected int m_iMoves;
	protected bool m_bFinished;
	protected string m_sZone = "terrain_route";
	protected int m_iWarmupMs = 20000;
	protected int m_iSampleMs = 20000;

	override void OnGameModeStart()
	{
		super.OnGameModeStart();
		s_bCapturing = true;
		SetEventMask(GetOwner(), EntityEvent.FRAME);
		GetOwner().SetFlags(EntityFlags.ACTIVE);
		GetGame().GetCallqueue().CallLater(Begin, 1000, false);
	}

	override void OnDelete(IEntity owner)
	{
		s_bCapturing = false;
		if (GetGame())
			GetGame().GetCallqueue().Remove(Begin);
		super.OnDelete(owner);
	}

	protected void Begin()
	{
		if (System.IsCLIParam("rvTravelQuick"))
		{
			m_iWarmupMs = 3000;
			m_iSampleMs = 5000;
		}
		m_Provider = RV_PlayZoneComponent.Cast(GetOwner().FindComponent(RV_PlayZoneComponent));
		m_Motion = RV_VeilMotionComponent.Cast(GetOwner().FindComponent(RV_VeilMotionComponent));
		RV_RuntimeComponent runtime = RV_RuntimeComponent.Cast(GetOwner().FindComponent(RV_RuntimeComponent));
		IEntity host;
		if (runtime)
			host = runtime.GetRuntimeEntity();
		if (!host || !m_Provider || !m_Motion)
		{
			Fail("missing_runtime");
			return;
		}
		m_Curtain = RV_BoundaryCurtainComponent.Cast(host.FindComponent(RV_BoundaryCurtainComponent));
		if (!m_Provider.SelectZoneById(m_sZone) || !m_Curtain)
		{
			Fail("selection");
			return;
		}
		if (!CheckTravelClearance())
		{
			Fail("clearance");
			return;
		}
		m_iStage = 1;
		m_iStarted = System.GetTickCount();
	}

	protected bool CheckTravelClearance()
	{
		RV_CompiledVeilDescriptor descriptor = m_Provider.GetActiveVeilDescriptor();
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(GetOwner(), m_Provider);
		RV_CurtainLayoutResult route;
		string failure;
		if (!RV_CurtainLayoutResolver.Resolve(m_Provider.GetZoneShape(), GetOwner().GetWorld(), configuration, route, failure))
			return false;
		BaseWorld world = GetOwner().GetWorld();
		GenericTerrainEntity terrain = RV_CurtainSurfaceHeightResolver.FindTerrain(world, m_Provider.GetZoneShape().GetCentre());
		if (!terrain)
			return false;
		vector terrainMin, terrainMax;
		terrain.GetTerrainBoundBox(terrainMin, terrainMax);
		float mapBottomY = terrainMin[1] - RV_CurtainLayoutResolver.RV_BELOW_MAP_DEPTH;
		if (route.BottomY <= mapBottomY + 1)
			return false;
		int underwaterSamples;
		float lowestTop = float.MAX;
		float highestTop = -float.MAX;
		for (int step = 0; step <= 10; step++)
		{
			RV_ZoneStraightWall moving = new RV_ZoneStraightWall();
			descriptor.ConfigureStraightShape(moving, step / 10.0);
			RV_CurtainLayoutResult cached;
			if (!RV_CurtainLayoutResolver.Resolve(moving, GetOwner().GetWorld(), configuration, cached, failure)
				|| cached.TerrainSampleCount != 0 || cached.WallTopY != route.WallTopY || cached.BottomY != route.BottomY)
				return false;
			// Independently read terrain under both faces of the outer box at
			// stations along the world-spanning line, including its submerged span.
			vector inward;
			moving.GetBoundaryInwardNormal(moving.GetCentre(), inward);
			for (int station = 0; station <= 512; station++)
			{
				for (int face = -1; face <= 1; face++)
				{
					vector point = vector.Lerp(cached.OuterLoop[0], cached.OuterLoop[1], station / 512.0) + inward * (face * 2.5);
					if (point[0] <= terrainMin[0] || point[0] >= terrainMax[0]
						|| point[2] <= terrainMin[2] || point[2] >= terrainMax[2])
						continue;
					float terrainY = world.GetSurfaceY(point[0], point[2]);
					if (terrainY < world.GetOceanBaseHeight() - 1)
						underwaterSamples++;
					if (route.BottomY + 3 > terrainY + 0.01)
						return false;
				}
			}
			// Removing travel only on this test shape exercises the existing exact
			// current-position height query as an independent clearance reference.
			moving.SetTravel(null);
			RV_CurtainLayoutResult exact;
			if (!RV_CurtainLayoutResolver.Resolve(moving, GetOwner().GetWorld(), configuration, exact, failure)
				|| route.WallTopY + 0.01 < exact.WallTopY)
				return false;
			lowestTop = Math.Min(lowestTop, exact.WallTopY);
			highestTop = Math.Max(highestTop, exact.WallTopY);
		}
		// A sweep over the whole map exceeds the read budget. Its minimum must
		// fall back to terrain bounds along with its maximum, before any grid reads.
		RV_CurtainSurfaceHeightResolver resolver = new RV_CurtainSurfaceHeightResolver(world, terrainMin);
		RV_StraightWallTravel broad = new RV_StraightWallTravel(terrainMin, terrainMax, Vector(1, 0, 0));
		float minimumY, maximumY, waterY;
		bool hasWater, fallback;
		if (!resolver.ResolveTravelStrip(broad, 0, 0, minimumY, maximumY, hasWater, waterY, fallback)
			|| !fallback || resolver.GetEdgeSampleCount() != 0 || minimumY > terrainMin[1]
			|| maximumY < terrainMax[1] || resolver.ResolveTravelBottomY(minimumY) != minimumY - 3)
			return false;
		return highestTop - lowestTop > 0.1 && underwaterSamples > 0;
	}

	override protected void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_bFinished || m_iStage == 0)
			return;
		int now = System.GetTickCount();
		if (m_iStage == 1)
		{
			if (now - m_iStarted > 90000)
			{
				Fail("readiness_timeout");
				return;
			}
			if (now - m_iStarted < m_iWarmupMs || !m_Curtain.IsPresentationReady(m_sZone, "", false))
				return;
			m_iStage = 2;
			m_iStarted = now;
			m_iBuilds = m_Curtain.GetGenerationBuildCount();
			m_iMoves = m_Curtain.GetTranslationUpdateCount();
			Print("RV_TRAVEL_TEST event=moving");
			if (!m_Motion.TriggerStraightWallMovement())
				Fail("movement_trigger");
			return;
		}
		if (now - m_iStarted < m_iSampleMs)
			return;
		if (m_Curtain.GetGenerationBuildCount() != m_iBuilds
			|| m_Curtain.GetTranslationUpdateCount() - m_iMoves < m_iSampleMs / 200
			|| !CheckMovedCollision())
		{
			Fail("movement_rebuilt_or_misaligned");
			return;
		}
		m_bFinished = true;
		Print("RV_TRAVEL_TEST event=complete result=pass");
	}

	protected bool CheckMovedCollision()
	{
		RV_ZoneShape shape = m_Provider.GetZoneShape();
		RV_ZoneConfigurationComponent configuration = RV_BoundaryRuntime.ResolveConfiguration(GetOwner(), m_Provider);
		RV_CurtainLayoutResult layout;
		string failure;
		if (!RV_CurtainLayoutResolver.Resolve(shape, GetOwner().GetWorld(), configuration, layout, failure))
			return false;
		vector inward;
		shape.GetBoundaryInwardNormal(shape.GetCentre(), inward);
		// Check the entire in-world crossing, independently of the compiled
		// route span. Collision need not extend to presentation's remote ends.
		vector worldMin, worldMax;
		GetOwner().GetWorld().GetBoundBox(worldMin, worldMax);
		vector loopStart = layout.OuterLoop[0];
		vector direction = layout.OuterLoop[1] - loopStart;
		float first = 0;
		float last = 1;
		for (int axis = 0; axis <= 2; axis += 2)
		{
			if (Math.AbsFloat(direction[axis]) < 0.0001)
			{
				if (loopStart[axis] < worldMin[axis] || loopStart[axis] > worldMax[axis])
					return false;
				continue;
			}
			float a = (worldMin[axis] - loopStart[axis]) / direction[axis];
			float b = (worldMax[axis] - loopStart[axis]) / direction[axis];
			first = Math.Max(first, Math.Min(a, b));
			last = Math.Min(last, Math.Max(a, b));
		}
		if (last < first)
			return false;
		float maximumFaceError;
		for (int station = 0; station <= 8; station++)
		{
			vector centre = vector.Lerp(layout.OuterLoop[0], layout.OuterLoop[1], first + (last - first) * station / 8);
			centre[1] = layout.WallTopY - 5;
			TraceParam trace = new TraceParam();
			trace.Flags = TraceFlags.ENTS;
			trace.TargetLayers = EPhysicsLayerDefs.FireGeometry;
			trace.Start = centre + inward * 5;
			trace.End = centre - inward * 5;
			float fraction = GetOwner().GetWorld().TraceMove(trace, null);
			if (fraction >= 1 || !trace.TraceEnt || !trace.TraceEnt.GetPhysics())
				return false;
			// The near face of the 5 m box is 2.5 m into this 10 m ray.
			// A broad hit alone would miss stale collision lagging one update.
			maximumFaceError = Math.Max(maximumFaceError, Math.AbsFloat(fraction - 0.25) * 10);
		}
		PrintFormat("RV_TRAVEL_TEST event=collision_alignment maximumFaceError=%1 stations=9", maximumFaceError);
		return maximumFaceError <= 0.05;
	}

	protected void Fail(string reason)
	{
		m_bFinished = true;
		PrintFormat("RV_TRAVEL_TEST event=failed reason=%1", reason, level: LogLevel.ERROR);
	}
}
