//! Native damage, repair and wreck flooding for a boat with Hull regions and one Engine
//! compartment. The boat remains free so the check also measures lost support.
class CBMC_HullFloodingCheck : CBMC_Check
{
	static const float EPSILON = 0.015;
	protected CBM_FloodingComponent m_Flooding;
	protected SCR_DamageManagerComponent m_Damage;
	protected HitZone m_Hull;
	protected ref array<int> m_aHulls = {};
	protected int m_iEngine = -1;
	protected string m_sStage = "baseline";
	protected float m_fStageStart;
	protected float m_fStageSeconds = 5;
	protected float m_fBaselineDepth;
	protected float m_fFilledDepth;
	protected ref array<float> m_aBeforeRepair = {};
	protected float m_fBeforeWreck;
	protected float m_fMinLoadedDraft = 0.03;
	protected float m_fMinSink = 0.5;

	override protected bool ReadCheckArguments()
	{
		string text;
		if (System.GetCLIParam("cbmcHullFloodMinLoadedDraftMetres", text)) m_fMinLoadedDraft = text.ToFloat();
		if (System.GetCLIParam("cbmcHullFloodMinSinkMetres", text)) m_fMinSink = text.ToFloat();
		if (m_fMinLoadedDraft <= 0 || m_fMinSink <= 0)
		{
			Fail("invalid_hull_flood_limits");
			return false;
		}
		return true;
	}

	override protected void Begin()
	{
		m_Flooding = CBM_FloodingComponent.Cast(m_Boat.FindComponent(CBM_FloodingComponent));
		m_Damage = SCR_DamageManagerComponent.GetDamageManager(m_Boat);
		if (m_Damage) m_Hull = m_Damage.GetDefaultHitZone();
		if (!m_Flooding || !m_Flooding.IsReady() || !m_Hull)
		{
			Fail("requires_ready_flooding_and_native_hull");
			return;
		}
		float buoyancy;
		for (int slot = 0; slot < m_Flooding.GetCompartmentCount(); slot++)
		{
			if (!m_Flooding.IsEngineCompartment(slot)) m_aHulls.Insert(slot);
			else if (m_iEngine < 0) m_iEngine = slot;
			else
			{
				Fail("requires_one_engine_compartment");
				return;
			}
			buoyancy += m_Flooding.GetBuoyancyCapacity(slot);
			CBM_FloodCompartmentComponent volume = m_Flooding.GetCompartmentVolume(slot);
			CBM_FloodCompartmentTestComponent test;
			if (volume) test = volume.GetTestControls();
			if (test && test.IsEnabled())
			{
				Fail("manual_flood_test_must_start_disabled");
				return;
			}
		}
		if (m_aHulls.IsEmpty() || m_iEngine < 0 || buoyancy < 1 - EPSILON || m_Flooding.GetBuoyancyCapacity(m_iEngine) != 0)
		{
			Fail("requires_hull_regions_and_one_engine_compartment");
			return;
		}
		Case("native_hull_repair_point_targets_hull", RepairPointTargets("repair_hull", m_Hull), "context=repair_hull");
		Case("native_engine_repair_point_targets_engine", RepairPointTargets("repair_engine_compartment", m_Flooding.GetNativeEngineHitZone(m_iEngine)), "context=repair_engine_compartment");
		Case("covered_stock_repairs_disabled", CoveredStockRepairsDisabled(), "hull and engine stock actions");
		m_Helm.ReleaseHelm();
		Log(string.Format("event=ready check=hull-flood hulls=%1 engine_compartment=%2 fill_seconds=%3 drain_seconds=%4", m_aHulls.Count(), m_iEngine, MaxFloodSeconds(), MaxDrainSeconds()));
	}

	protected bool RepairPointTargets(string contextName, HitZone target)
	{
		ActionsManagerComponent manager = ActionsManagerComponent.Cast(m_Boat.FindComponent(ActionsManagerComponent));
		if (!manager || !target) return false;
		UserActionContext context = manager.GetContext(contextName);
		if (!context) return false;
		array<BaseUserAction> actions = {};
		context.GetActionsList(actions);
		if (actions.Count() != 1) return false;
		SCR_RepairAtSupportStationAction repair = SCR_RepairAtSupportStationAction.Cast(actions[0]);
		CBM_RepairAtSeaAction seaRepair = CBM_RepairAtSeaAction.Cast(repair);
		if (!seaRepair || !Near(seaRepair.GetAtSeaHealthCeiling(), 0.8)) return false;
		array<HitZone> hitZones = {};
		repair.GetHitZonesToHeal(hitZones);
		return hitZones.Count() == 1 && hitZones[0] == target;
	}

	protected bool CoveredStockRepairsDisabled()
	{
		ActionsManagerComponent manager = ActionsManagerComponent.Cast(m_Boat.FindComponent(ActionsManagerComponent));
		if (!manager) return false;
		array<BaseUserAction> actions = {};
		manager.GetActionsList(actions);
		int coveredCount;
		foreach (BaseUserAction action : actions)
		{
			SCR_RepairAtSupportStationAction repair = SCR_RepairAtSupportStationAction.Cast(action);
			if (!repair || CBM_RepairAtSeaAction.Cast(action)) continue;
			array<EVehicleHitZoneGroup> groups = {};
			repair.GetHitZoneGroups(groups);
			if (!groups.Contains(EVehicleHitZoneGroup.HULL) && !groups.Contains(EVehicleHitZoneGroup.ENGINE)) continue;
			coveredCount++;
			if (!repair.WasDisabledByServer()) return false;
		}
		return coveredCount == 2;
	}

	override protected void Update(float t, float timeSlice)
	{
		float depth;
		if (!ReadDepth(depth))
		{
			Fail("cannot_sample_water_at_boat");
			return;
		}
		if (t - m_fStageStart < m_fStageSeconds) return;
		switch (m_sStage)
		{
			case "baseline":
				m_fBaselineDepth = depth;
				Case("dry_native_baseline", m_Hull.GetHealth() > 0 && !m_Damage.IsDestroyed() && HullsUndamaged() && m_Flooding.GetDamage(m_iEngine) == 0 && m_Flooding.GetTotalFlooding() < EPSILON, Describe(depth));
				Case("native_hull_hit_accepted", DamageHullsByHalf(), Describe(depth));
				Stage("breach", t, 5);
				break;
			case "breach":
				Case("localized_native_damage", HullDamageNear(0.5) && m_Flooding.GetDamage(m_iEngine) == 0 && m_Hull.GetHealth() < m_Hull.GetMaxHealth(), Describe(depth));
				Case("hull_water_fills_progressively", HullWaterBetween(EPSILON, 0.5 - EPSILON), Describe(depth));
				Stage("filled", t, MaxFloodSeconds() * 0.5 + 5);
				break;
			case "filled":
				m_fFilledDepth = depth;
				Case("damaged_hull_reaches_water_target", HullWaterNear(0.5) && m_Flooding.GetFlooding(m_iEngine) < EPSILON && Near(m_Flooding.GetTotalFlooding(), 0.5), Describe(depth));
				Case("floodwater_increases_draft", depth - m_fBaselineDepth > m_fMinLoadedDraft, Describe(depth));
				RecordWaterBeforeRepair();
				m_Hull.SetHealthScaled(1);
				Stage("draining", t, 5);
				break;
			case "draining":
				Case("native_repair_seals_and_drains", HullsUndamaged() && HullsDraining() && Near(m_Hull.GetHealthScaled(), 1), Describe(depth));
				Stage("recovered", t, MaxDrainSeconds() * 0.5 + 5);
				break;
			case "recovered":
				Case("repaired_hull_drains_completely", m_Flooding.GetTotalFlooding() < EPSILON && HullsUndamaged() && m_Flooding.GetDamage(m_iEngine) == 0 && Near(m_Hull.GetHealthScaled(), 1), Describe(depth));
				Case("repaired_hull_recovers_draft", m_fFilledDepth - depth > m_fMinLoadedDraft, Describe(depth));
				m_fBeforeWreck = m_Flooding.GetTotalFlooding();
				m_Hull.SetHealth(0);
				Stage("wreck_partial", t, 5);
				break;
			case "wreck_partial":
				Case("native_wreck_targets_all_compartments", m_Hull.GetHealth() <= 0 && HullDamageNear(1) && Near(m_Flooding.GetDamage(m_iEngine), 1), Describe(depth));
				Case("wreck_fills_gradually", m_Flooding.GetTotalFlooding() > m_fBeforeWreck + EPSILON && m_Flooding.GetTotalFlooding() < 1 - EPSILON, Describe(depth));
				Stage("wreck_full", t, MaxFloodSeconds() + 10);
				break;
			case "wreck_full":
				Case("wreck_floods_every_compartment", Near(m_Flooding.GetTotalFlooding(), 1) && Near(m_Flooding.GetFlooding(m_iEngine), 1) && m_Flooding.IsEngineFlooded(), Describe(depth));
				Case("lost_flotation_sinks_hull", depth - m_fBaselineDepth > m_fMinSink, Describe(depth));
				Finish();
				break;
		}
	}

	protected bool ReadDepth(out float depth)
	{
		Physics physics = m_Boat.GetPhysics();
		if (!physics) return false;
		vector center = m_Boat.CoordToParent(physics.GetCenterOfMass());
		float surface;
		if (!CBM_TrialProbeComponent.SampleWaterHeight(m_World, center[0], center[1], center[2], surface)) return false;
		depth = surface - center[1];
		return true;
	}

	//! Damages every Hull region to half its capacity, so their water totals half the flotation.
	protected bool DamageHullsByHalf()
	{
		bool accepted = true;
		foreach (int slot : m_aHulls)
		{
			if (!m_Flooding.DamageCompartment(slot, m_Hull.GetMaxHealth() * m_Flooding.GetCompartmentCapacity(slot) * 0.5)) accepted = false;
		}
		return accepted;
	}

	protected bool HullsUndamaged()
	{
		foreach (int slot : m_aHulls)
		{
			if (m_Flooding.GetDamage(slot) != 0) return false;
		}
		return true;
	}

	protected bool HullDamageNear(float expected)
	{
		foreach (int slot : m_aHulls)
		{
			if (!Near(m_Flooding.GetDamage(slot), expected)) return false;
		}
		return true;
	}

	protected bool HullWaterNear(float expected)
	{
		foreach (int slot : m_aHulls)
		{
			if (!Near(m_Flooding.GetFlooding(slot), expected)) return false;
		}
		return true;
	}

	protected bool HullWaterBetween(float low, float high)
	{
		foreach (int slot : m_aHulls)
		{
			float water = m_Flooding.GetFlooding(slot);
			if (water <= low || water >= high) return false;
		}
		return true;
	}

	protected void RecordWaterBeforeRepair()
	{
		m_aBeforeRepair.Clear();
		foreach (int slot : m_aHulls)
		{
			m_aBeforeRepair.Insert(m_Flooding.GetFlooding(slot));
		}
	}

	protected bool HullsDraining()
	{
		foreach (int i, int slot : m_aHulls)
		{
			float water = m_Flooding.GetFlooding(slot);
			if (water <= EPSILON || water >= m_aBeforeRepair[i] - EPSILON) return false;
		}
		return true;
	}

	protected float MaxFloodSeconds()
	{
		float seconds;
		foreach (int slot : m_aHulls)
		{
			seconds = Math.Max(seconds, m_Flooding.GetFloodSeconds(slot));
		}
		return seconds;
	}

	protected float MaxDrainSeconds()
	{
		float seconds;
		foreach (int slot : m_aHulls)
		{
			seconds = Math.Max(seconds, m_Flooding.GetDrainSeconds(slot));
		}
		return seconds;
	}

	protected bool Near(float actual, float expected) { return Math.AbsFloat(actual - expected) < EPSILON; }
	protected string Describe(float depth)
	{
		string hulls;
		foreach (int slot : m_aHulls)
		{
			hulls += string.Format("hull%1_damage=%2 hull%3_water=%4 ", slot, m_Flooding.GetDamage(slot), slot, m_Flooding.GetFlooding(slot));
		}
		return hulls + string.Format("engine_damage=%1 engine_water=%2 health=%3 total=%4 depth=%5 baseline=%6", m_Flooding.GetDamage(m_iEngine), m_Flooding.GetFlooding(m_iEngine), m_Hull.GetHealth(), m_Flooding.GetTotalFlooding(), depth, m_fBaselineDepth);
	}
	protected void Stage(string stage, float t, float seconds)
	{
		m_sStage = stage;
		m_fStageStart = t;
		m_fStageSeconds = seconds;
		Log(string.Format("event=stage check=hull-flood stage=%1 seconds=%2", stage, seconds));
	}
}
