[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "One-launch production current integration check with 1024 native buoyant bodies")]
class NS_CurrentIntegrationTrialComponentClass : ScriptComponentClass
{
}

class NS_CurrentIntegrationTrialComponent : ScriptComponent
{
	protected ref array<IEntity> m_aBodies = {};
	protected NS_SeaStateComponent m_Sea;
	protected NS_CurrentComponent m_Current;
	protected float m_fAge;
	protected int m_iPhase;
	protected int m_iImpulsesAtOn;
	protected int m_iImpulsesAtOff;
	protected float m_fMeanXAtOn;
	protected float m_fMeanXAtOff;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		NS_TrialUtils.Begin(this, owner, true);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fAge += timeSlice;
		if (m_iPhase == 0 && m_fAge >= 2)
		{
			m_Sea = NS_SeaStateComponent.Cast(owner.FindComponent(NS_SeaStateComponent));
			m_Current = NS_CurrentComponent.Cast(owner.FindComponent(NS_CurrentComponent));
			if (!m_Sea || !m_Current)
			{
				Fail("controller_missing_component");
				return;
			}
			if (!Census(owner))
				return;
			if (!m_Sea.SetSeaState(0, 0) || !m_Sea.SetIndependentCurrent(0, 0))
			{
				Fail("zero_current_rejected");
				return;
			}
			m_iPhase = 1;
			Print(string.Format("NS_INTEGRATION event=off_start t=%1 registered=%2 impulses=%3 period=%4", m_fAge.ToString(-1, 2), m_Current.GetRegisteredBodyCount(), m_Current.GetAppliedImpulseCount(), m_Current.GetCurrentPeriod()), LogLevel.DEBUG);
		}
		else if (m_iPhase == 1 && m_fAge >= 6)
		{
			m_fMeanXAtOn = MeanX();
			m_iImpulsesAtOn = m_Current.GetAppliedImpulseCount();
			if (!m_Sea.SetSeaState(6, 0) || !m_Sea.SetIndependentCurrent(0.8, 0))
			{
				Fail("active_current_rejected");
				return;
			}
			m_iPhase = 2;
			Print(string.Format("NS_INTEGRATION event=on_start t=%1 mean_x=%2 registered=%3 impulses=%4 period=%5", m_fAge.ToString(-1, 2), m_fMeanXAtOn.ToString(-1, 4), m_Current.GetRegisteredBodyCount(), m_iImpulsesAtOn, m_Current.GetCurrentPeriod()), LogLevel.DEBUG);
		}
		else if (m_iPhase == 2 && m_fAge >= 12)
		{
			m_fMeanXAtOff = MeanX();
			m_iImpulsesAtOff = m_Current.GetAppliedImpulseCount();
			if (!m_Sea.SetSeaState(0, 0) || !m_Sea.SetIndependentCurrent(0, 0))
			{
				Fail("return_to_zero_current_rejected");
				return;
			}
			m_iPhase = 3;
			Print(string.Format("NS_INTEGRATION event=on_end t=%1 mean_dx=%2 impulses_delta=%3 registered=%4 period=%5", m_fAge.ToString(-1, 2), (m_fMeanXAtOff - m_fMeanXAtOn).ToString(-1, 4), m_iImpulsesAtOff - m_iImpulsesAtOn, m_Current.GetRegisteredBodyCount(), m_Current.GetCurrentPeriod()), LogLevel.NORMAL);
		}
		else if (m_iPhase == 3 && m_fAge >= 15)
		{
			int after = m_Current.GetAppliedImpulseCount();
			Print(string.Format("NS_INTEGRATION event=off_end t=%1 mean_dx=%2 impulses_delta=%3 registered=%4", m_fAge.ToString(-1, 2), (MeanX() - m_fMeanXAtOff).ToString(-1, 4), after - m_iImpulsesAtOff, m_Current.GetRegisteredBodyCount()), LogLevel.NORMAL);
			if (m_iImpulsesAtOff <= m_iImpulsesAtOn)
				Fail("no_impulses_while_current_enabled");
			else if (m_Current.GetRegisteredBodyCount() < 1000 || m_Current.GetIndexedCandidateCount() != m_Current.GetRegisteredBodyCount())
				Fail("census_did_not_discover_all_bodies");
			else if (m_fMeanXAtOff - m_fMeanXAtOn < 0.5)
				Fail("insufficient_current_displacement");
			else if (after != m_iImpulsesAtOff)
				Fail("impulses_continued_after_current_disabled");
			else
			{
				m_iPhase = 4;
				ClearEventMask(owner, EntityEvent.FRAME);
				Print("NS_INTEGRATION event=complete", LogLevel.NORMAL);
			}
		}
	}

	protected bool Census(IEntity owner)
	{
		BaseWorld world = owner.GetWorld();
		int dynamicCount = PhysicsWorld.GetNumDynamicBodies(owner);
		int buoyantCount;
		int wetCount;
		int oceanCount;
		int ownerCount;
		for (int index = 0; index < dynamicCount; index++)
		{
			IEntity entity = PhysicsWorld.GetDynamicBody(owner, index);
			if (!entity || entity.GetName().IndexOf("NS_Perf_") != 0)
				continue;
			BuoyancyComponent buoyancy = BuoyancyComponent.Cast(entity.FindComponent(BuoyancyComponent));
			Physics physics = entity.GetPhysics();
			if (!buoyancy || !physics || !physics.IsDynamic())
				continue;
			buoyantCount++;
			m_aBodies.Insert(entity);
			if (!buoyancy.IsInWater())
				continue;
			wetCount++;
			vector position = entity.GetOrigin();
			vector probe = Vector(position[0], Math.Min(position[1], world.GetOceanBaseHeight()) - 5, position[2]);
			vector surface;
			EWaterSurfaceType waterType;
			vector waterTransform[4];
			vector extents;
			if (ChimeraWorldUtils.TryGetWaterSurface(world, probe, surface, waterType, waterTransform, extents) && waterType == EWaterSurfaceType.WST_OCEAN)
				oceanCount++;
			RplComponent rpl = RplComponent.Cast(entity.FindComponent(RplComponent));
			if (!rpl || rpl.IsOwner())
				ownerCount++;
		}
		Print(string.Format("NS_INTEGRATION event=census dynamic=%1 buoyant=%2 wet=%3 ocean=%4 local_authority=%5 production_registered=%6", dynamicCount, buoyantCount, wetCount, oceanCount, ownerCount, m_Current.GetRegisteredBodyCount()), LogLevel.NORMAL);
		if (buoyantCount < 1000 || wetCount < 990 || oceanCount < 990 || ownerCount < 990)
		{
			Fail("insufficient_test_bodies");
			return false;
		}
		return true;
	}

	protected float MeanX()
	{
		float sum;
		foreach (IEntity entity : m_aBodies)
		{
			if (entity && !entity.IsDeleted())
				sum += entity.GetOrigin()[0];
		}
		return sum / Math.Max(1, m_aBodies.Count());
	}

	protected void Fail(string reason)
	{
		m_iPhase = 4;
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		Print("NS_INTEGRATION event=error reason=" + reason, LogLevel.ERROR);
	}
}
