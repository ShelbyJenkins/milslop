[ComponentEditorProps(category: "GameScripted/Nobody's Sea/Testing", description: "Dry/wet transitions, late-spawn discovery, and inland-water exclusion for native buoyant props")]
class NS_CurrentWetRosterTrialComponentClass : ScriptComponentClass
{
}

class NS_CurrentWetRosterTrialComponent : ScriptComponent
{
	protected static const ResourceName FLOATER = "{635BA10C871CEBD7}Prefabs/Props/NS_BeachBall.et";
	protected NS_CurrentComponent m_Current;
	protected IEntity m_MovedBody;
	protected IEntity m_LateBody;
	protected float m_fAge;
	protected int m_iPhase;
	protected int m_iImpulsesAtExit;
	protected int m_iImpulsesAtLateSpawn;
	protected int m_iCensusesAtLateSpawn;
	protected float m_fWaterSiteStart;
	protected int m_iImpulsesAtWaterSite;
	protected int m_iWetSiteSamples;
	protected string m_sWaterSite;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		NS_TrialUtils.Begin(this, owner, true);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_iPhase >= 11)
			return;
		m_fAge += timeSlice;
		if (m_iPhase == 0 && m_fAge >= 0.5)
		{
			m_Current = NS_CurrentComponent.Cast(owner.FindComponent(NS_CurrentComponent));
			if (!m_Current)
			{
				Fail("current_component_missing");
				return;
			}
			m_MovedBody = NS_TrialUtils.SpawnPrefab(FLOATER, owner.GetWorld(), Vector(1232, 40, 6900));
			if (!m_MovedBody)
			{
				Fail("initial_spawn_failed");
				return;
			}
			m_iPhase = 1;
			Print("NS_WET event=dry_spawned", LogLevel.DEBUG);
		}
		else if (m_iPhase == 1 && m_fAge >= 2)
		{
			if (Wet(m_MovedBody) || m_Current.GetWetBodyCount() != 0 || m_Current.GetDryCandidateCount() < 1)
			{
				Fail("dry_body_in_wet_roster_or_not_discovered");
				return;
			}
			Print(string.Format("NS_WET event=dry_check wet_roster=%1 dry_candidates=%2 inventory_passes=%3", m_Current.GetWetBodyCount(), m_Current.GetDryCandidateCount(), m_Current.GetCompletedCensusCount()), LogLevel.NORMAL);
			NS_TrialUtils.ResetBody(m_MovedBody, Vector(1232, owner.GetWorld().GetOceanHeight(1232, 6900) - 0.2, 6900));
			m_iPhase = 2;
		}
		else if (m_iPhase == 2 && m_fAge >= 4.5)
		{
			if (!Wet(m_MovedBody) || m_Current.GetWetBodyCount() != 1 || m_Current.GetAppliedImpulseCount() <= 0)
			{
				Fail("dry_poll_did_not_promote_wet_body");
				return;
			}
			Print(string.Format("NS_WET event=promoted wet_roster=%1 dry_candidates=%2 impulses=%3", m_Current.GetWetBodyCount(), m_Current.GetDryCandidateCount(), m_Current.GetAppliedImpulseCount()), LogLevel.NORMAL);
			NS_TrialUtils.ResetBody(m_MovedBody, Vector(1232, 300, 6900));
			m_iPhase = 3;
		}
		else if (m_iPhase == 3 && m_fAge >= 6)
		{
			if (Wet(m_MovedBody) || m_Current.GetWetBodyCount() != 0 || m_Current.GetDryCandidateCount() < 1)
			{
				Fail("water_exit_did_not_remove_wet_body");
				return;
			}
			m_iImpulsesAtExit = m_Current.GetAppliedImpulseCount();
			Print(string.Format("NS_WET event=removed wet_roster=%1 dry_candidates=%2 impulses=%3", m_Current.GetWetBodyCount(), m_Current.GetDryCandidateCount(), m_iImpulsesAtExit), LogLevel.NORMAL);
			m_iPhase = 4;
		}
		else if (m_iPhase == 4 && m_fAge >= 6.8)
		{
			if (m_Current.GetAppliedImpulseCount() != m_iImpulsesAtExit)
			{
				Fail("impulses_continued_for_dry_body");
				return;
			}
			m_iCensusesAtLateSpawn = m_Current.GetCompletedCensusCount();
			m_iImpulsesAtLateSpawn = m_Current.GetAppliedImpulseCount();
			// State 6 can put the surface metres below mean sea level; spawn wet in the actual wave.
			m_LateBody = NS_TrialUtils.SpawnPrefab(FLOATER, owner.GetWorld(), Vector(1235, owner.GetWorld().GetOceanHeight(1235, 6900) - 0.2, 6900));
			if (!m_LateBody)
			{
				Fail("late_spawn_failed");
				return;
			}
			m_iPhase = 5;
			Print(string.Format("NS_WET event=late_spawn inventory_passes=%1 wet_roster=%2", m_iCensusesAtLateSpawn, m_Current.GetWetBodyCount()), LogLevel.DEBUG);
		}
		else if (m_iPhase == 5 && m_fAge >= 9.5)
		{
			if (!Wet(m_LateBody) || m_Current.GetWetBodyCount() != 1 || m_Current.GetIndexedCandidateCount() != 2 || m_Current.GetCompletedCensusCount() <= m_iCensusesAtLateSpawn || m_Current.GetAppliedImpulseCount() <= m_iImpulsesAtLateSpawn)
			{
				Fail("late_wet_spawn_not_found_by_inventory");
				return;
			}
			Print(string.Format("NS_WET event=late_discovered wet_roster=%1 dry_candidates=%2 inventory_passes_delta=%3 impulses_delta=%4", m_Current.GetWetBodyCount(), m_Current.GetDryCandidateCount(), m_Current.GetCompletedCensusCount() - m_iCensusesAtLateSpawn, m_Current.GetAppliedImpulseCount() - m_iImpulsesAtLateSpawn), LogLevel.NORMAL);
			SCR_EntityHelper.DeleteEntityAndChildren(m_LateBody);
			m_LateBody = null;
			m_iPhase = 6;
		}
		else if (m_iPhase == 6 && m_fAge >= 10.5)
		{
			if (m_Current.GetWetBodyCount() != 0 || m_Current.GetDryCandidateCount() != 1 || m_Current.GetRegisteredBodyCount() != 1 || m_Current.GetIndexedCandidateCount() != 1)
			{
				Fail("deleted_wet_body_retained_in_roster");
				return;
			}
			Print(string.Format("NS_WET event=deleted_cleanup wet_roster=%1 dry_candidates=%2 registered=%3 indexed=%4", m_Current.GetWetBodyCount(), m_Current.GetDryCandidateCount(), m_Current.GetRegisteredBodyCount(), m_Current.GetIndexedCandidateCount()), LogLevel.NORMAL);
			m_iPhase = 7;
			BeginWaterSite("pinewood_lake", Vector(4538.009, 50.531, 5966.685), EWaterSurfaceType.WST_POND);
		}
		else if (m_iPhase >= 7)
			ObserveWaterSite();
	}

	protected void BeginWaterSite(string label, vector submergedPoint, EWaterSurfaceType expectedType)
	{
		vector surface;
		EWaterSurfaceType surfaceType;
		vector transformWS[4];
		vector extents;
		if (!ChimeraWorldUtils.TryGetWaterSurface(GetOwner().GetWorld(), submergedPoint, surface, surfaceType, transformWS, extents) || surfaceType != expectedType)
		{
			Fail("unexpected_water_type_at_" + label);
			return;
		}
		m_sWaterSite = label;
		m_fWaterSiteStart = m_fAge;
		m_iImpulsesAtWaterSite = m_Current.GetAppliedImpulseCount();
		m_iWetSiteSamples = 0;
		NS_TrialUtils.ResetBody(m_MovedBody, surface - Vector(0, 0.2, 0));
		Print(string.Format("NS_WET event=water_site_start site=%1 type=%2 surface=%3", label, surfaceType, surface), LogLevel.DEBUG);
	}

	protected void ObserveWaterSite()
	{
		if (Wet(m_MovedBody))
			m_iWetSiteSamples++;
		if (m_fAge - m_fWaterSiteStart < 3)
			return;
		int impulses = m_Current.GetAppliedImpulseCount() - m_iImpulsesAtWaterSite;
		bool wet = Wet(m_MovedBody);
		Print(string.Format("NS_WET event=water_site_end site=%1 wet=%2 wet_samples=%3 impulses=%4 position=%5", m_sWaterSite, wet, m_iWetSiteSamples, impulses, m_MovedBody.GetOrigin()), LogLevel.NORMAL);
		if (!wet || m_iWetSiteSamples < 30 || m_Current.GetWetBodyCount() != 1)
		{
			Fail("water_site_not_wet_and_tracked_" + m_sWaterSite);
			return;
		}
		if ((m_iPhase < 10 && impulses != 0) || (m_iPhase == 10 && impulses <= 0))
		{
			Fail("wrong_current_eligibility_" + m_sWaterSite);
			return;
		}
		m_iPhase++;
		if (m_iPhase == 8)
			BeginWaterSite("old_man_pond", Vector(5118.603, 32.757, 11342.979), EWaterSurfaceType.WST_POND);
		else if (m_iPhase == 9)
			BeginWaterSite("buhrstone_creek", Vector(9382.135, 43.545, 1899.973), EWaterSurfaceType.WST_RIVER);
		else if (m_iPhase == 10)
			BeginWaterSite("ocean_return", Vector(1232, -0.2, 6900), EWaterSurfaceType.WST_OCEAN);
		else
		{
			Print("NS_WET event=complete", LogLevel.NORMAL);
			ClearEventMask(GetOwner(), EntityEvent.FRAME);
		}
	}

	protected bool Wet(IEntity entity)
	{
		if (!entity)
			return false;
		BuoyancyComponent buoyancy = BuoyancyComponent.Cast(entity.FindComponent(BuoyancyComponent));
		return buoyancy && buoyancy.IsInWater();
	}

	protected void Fail(string reason)
	{
		m_iPhase = 11;
		ClearEventMask(GetOwner(), EntityEvent.FRAME);
		Print("NS_WET event=error reason=" + reason, LogLevel.ERROR);
	}
}
