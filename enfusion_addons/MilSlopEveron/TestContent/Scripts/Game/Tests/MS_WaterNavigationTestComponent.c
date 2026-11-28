[BaseContainerProps()]
class MS_WaterNavigationTestEvent : MP_VehicleSequenceAction
{
	static ref map<string, int> Calls = new map<string, int>();

	override bool Apply(IEntity vehicle, out string reason)
	{
		Calls.Set(vehicle.GetName(), Calls.Get(vehicle.GetName()) + 1);
		return true;
	}
}

[ComponentEditorProps(category: "GameScripted/Mil Slop/Validation", description: "Checks the water race adapter with two boats, shared sequences and a replacement boat. Results use MS_WATER_NAV_TEST in the log.")]
class MS_WaterNavigationTestComponentClass : ScriptComponentClass {}

class MS_WaterNavigationTestComponent : ScriptComponent
{
	protected ref MS_CoreTestState m_Result = new MS_CoreTestState();
	protected ref MS_RaceNavigationOrder m_Direct;
	protected ref MS_RaceNavigationOrder m_CBM;
	protected ref MP_VehicleSequence m_First;
	protected ref MP_VehicleSequence m_Second;
	protected IEntity m_BoatA;
	protected IEntity m_BoatB;
	protected vector m_StartA;
	protected vector m_StartB;
	protected float m_fStageTime;
	protected int m_iStage;
	protected bool m_bDelayChecked;
	protected bool m_bDirectSteered;
	protected bool m_bCBMSteered;

	override void OnPostInit(IEntity owner)
	{
		if (SCR_Global.IsEditMode() || Replication.IsClient()) return;
		MS_WaterNavigationTestEvent.Calls.Clear();
		SetEventMask(owner, EntityEvent.FRAME);
		m_fStageTime = owner.GetWorld().GetWorldTime();
	}

	protected bool Check(bool passed, string name)
	{
		m_Result.Check(passed, "water_navigation_" + name);
		return passed;
	}

	protected MS_RaceNavigationOrder BuildOrder(string name)
	{
		MS_RaceWaterNavigationEntity marker = MS_RaceWaterNavigationEntity.Cast(GetOwner().GetWorld().FindEntityByName(name));
		if (!Check(marker && marker.GetSequence(), name + "_prefab")) return null;
		Check(!marker.GetSequence().GetExecution(), name + "_waits_for_explicit_start");
		vector start = marker.GetSequence().GetOwner().GetOrigin();
		array<vector> points = {start, marker.GetOrigin()};
		array<float> distances = {0, vector.DistanceXZ(start, marker.GetOrigin())};
		MS_RaceNavigationOrder order = marker.CreateOrder();
		string reason;
		if (!Check(order.Build(points, distances, marker.GetOrigin(), marker, reason) && order.UsesSequence(), name + "_adapter: " + reason)) return null;
		return order;
	}

	protected void NextStage()
	{
		m_iStage++;
		m_fStageTime = GetOwner().GetWorld().GetWorldTime();
		m_bDelayChecked = false;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (m_iStage < 0) return;
		float elapsed = (owner.GetWorld().GetWorldTime() - m_fStageTime) / 1000;
		if (m_iStage == 0)
		{
			if (elapsed < 3) return;
			m_BoatA = owner.GetWorld().FindEntityByName("BoatA");
			m_BoatB = owner.GetWorld().FindEntityByName("BoatB");
			m_Direct = BuildOrder("DirectOrder");
			m_CBM = BuildOrder("CBMOrder");
			if (!Check(m_BoatA && m_BoatB && m_Direct && m_CBM, "fixtures_ready")) { Finish(); return; }
			m_StartA = m_BoatA.GetOrigin();
			m_StartB = m_BoatB.GetOrigin();
			m_First = m_Direct.StartSequence(m_BoatA);
			if (!Check(m_First != null, "explicit_start")) { Finish(); return; }
			NextStage();
			return;
		}
		m_First.Update(timeSlice);
		if (m_Second) m_Second.Update(timeSlice);
		CBM_BoatRouteDriver driver = CBM_BoatRouteDriver.Cast(m_First.GetNavigation());
		CBM_HelmComponent helm = CBM_HelmComponent.Find(m_BoatA);
		if (driver && driver.IsRunning() && Math.AbsFloat(helm.GetRudder()) > 0.01)
		{
			if (driver.m_bDirect) m_bDirectSteered = true;
			else m_bCBMSteered = true;
		}
		if (m_iStage != 3 && !m_bDelayChecked && elapsed >= 0.5)
		{
			MP_VehicleSequence delayed = m_First;
			if (m_iStage == 2) delayed = m_Second;
			Check(!delayed.GetNavigation().IsRunning(), "departure_uses_this_execution_clock_stage_" + m_iStage);
			m_bDelayChecked = true;
		}
		if (m_iStage == 1 && elapsed >= 6)
		{
			Check(driver && driver.m_bDirect && driver.IsRunning(), "direct_started");
			Check(Math.AbsFloat(helm.GetThrottle() - 0.5) < 0.001 && m_bDirectSteered,
				string.Format("direct_uses_authored_throttle_and_steers throttle=%1 steered=%2", helm.GetThrottle(), m_bDirectSteered));
			m_Second = m_Direct.StartSequence(m_BoatB);
			if (!Check(m_Second != null, "same_authoring_starts_second_boat")) { Finish(); return; }
			NextStage();
		}
		else if (m_iStage == 2 && elapsed >= 6)
		{
			Check(m_First.GetNavigation().IsRunning() && m_Second.GetNavigation().IsRunning()
				&& m_First.GetNavigation() != m_Second.GetNavigation()
				&& m_First.GetNavigation().GetPath() != m_Second.GetNavigation().GetPath(), "independent_active_routes");
			Check(vector.DistanceXZ(m_StartA, m_BoatA.GetOrigin()) > 2 && vector.DistanceXZ(m_StartB, m_BoatB.GetOrigin()) > 2, "both_boats_move");
			Check(MS_WaterNavigationTestEvent.Calls.Get("BoatA") == 1 && MS_WaterNavigationTestEvent.Calls.Get("BoatB") == 1,
				string.Format("timed_action_runs_once_per_boat first=%1 second=%2", MS_WaterNavigationTestEvent.Calls.Get("BoatA"), MS_WaterNavigationTestEvent.Calls.Get("BoatB")));
			m_First.Cancel();
			m_First.Update(timeSlice);
			Check(m_First.GetState() == MP_EVehicleSequenceState.CANCELLED && !driver.IsRunning()
				&& !MP_VehicleSequence.FindNavigation(m_BoatA) && helm.GetThrottle() == 0
				&& m_Second.GetNavigation().IsRunning(), "cancel_releases_only_its_boat");
			SCR_EntityHelper.DeleteEntityAndChildren(m_BoatA);
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			Math3D.AnglesToMatrix("-10 0 0", params.Transform);
			params.Transform[3] = m_StartA;
			m_BoatA = GetGame().SpawnEntityPrefab(Resource.Load("{ADE1A1DE0000080E}Prefabs/Vehicles/Boats/Catalina_79/CBM_Catalina79_Randomized.et"), owner.GetWorld(), params);
			if (!Check(m_BoatA != null, "replacement_boat_spawned")) { Finish(); return; }
			m_BoatA.SetName("ReplacementBoat");
			m_First = m_CBM.StartConnection(m_BoatA, m_StartA + "0 0 50");
			if (!Check(m_First != null, "replacement_connector_created")) { Finish(); return; }
			NextStage();
		}
		else if (m_iStage == 3 && elapsed >= 2)
		{
			Check(driver && driver.m_bDirect && driver.IsRunning()
				&& vector.DistanceXZ(driver.GetPath().m_aPoints[1], m_StartA + "0 0 50") < 0.01, "cbm_order_connector_uses_direct_move");
			m_First.Cancel();
			m_StartA = m_BoatA.GetOrigin();
			m_First = m_CBM.StartSequence(m_BoatA);
			if (!Check(m_First != null, "replacement_reuses_authored_sequence")) { Finish(); return; }
			NextStage();
		}
		else if (m_iStage == 4 && elapsed >= 10)
		{
			Check(driver && !driver.m_bDirect && m_bCBMSteered && vector.DistanceXZ(m_StartA, m_BoatA.GetOrigin()) > 2, "cbm_moves_and_steers_replacement");
			Check(m_First.GetState() == MP_EVehicleSequenceState.COMPLETED && !driver.IsRunning()
				&& !MP_VehicleSequence.FindNavigation(m_BoatA) && helm.GetThrottle() == 0, "authored_cutoff_completes_and_releases");
			m_First.Cancel();
			Check(m_First.GetState() == MP_EVehicleSequenceState.COMPLETED, "completed_state_survives_cleanup");
			Check(MS_WaterNavigationTestEvent.Calls.Get("ReplacementBoat") == 1
				&& MS_WaterNavigationTestEvent.Calls.Get("BoatB") == 1 && m_Second.GetNavigation().IsRunning(), "replacement_has_fresh_actions_without_disturbing_other_boat");
			Finish();
		}
	}

	protected void Finish()
	{
		if (m_First) m_First.Cancel();
		if (m_Second) m_Second.Cancel();
		m_iStage = -1;
		string result = "PASS";
		if (m_Result.m_iFailed > 0) result = "FAIL";
		PrintFormat("MS_WATER_NAV_TEST event=done result=%1 passed=%2 failed=%3", result, m_Result.m_iPassed, m_Result.m_iFailed);
	}

	override void OnDelete(IEntity owner)
	{
		if (m_First) m_First.Cancel();
		if (m_Second) m_Second.Cancel();
	}
}
