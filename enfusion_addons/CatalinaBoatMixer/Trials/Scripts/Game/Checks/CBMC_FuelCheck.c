//! Native finite/infinite fuel and the actual seated client's pilot HUD. No authored asset edits.
class CBMC_FuelCheck : CBMC_Check
{
	protected CarControllerComponent m_Controller;
	protected FuelManagerComponent m_Fuel;
	protected CBM_FloodingComponent m_Flooding;
	protected SCR_EngineHitZone m_Engine;
	protected int m_iEngineCompartment = -1;
	protected float m_fOriginalEngineWater;
	protected ref array<BaseFuelNode> m_aTanks = {};
	protected ref array<float> m_aOriginalFuel = {};
	protected ref array<float> m_aOriginalTankHealth = {};
	protected ref array<bool> m_aOriginalTankSimulation = {};
	protected ref array<int> m_aOriginalTransferFlags = {};
	protected bool m_bOriginalInfinite;
	protected int m_iStage;
	protected float m_fStageAt;
	protected float m_fFuelBefore;
	protected bool m_bEntryRequested;
	protected bool m_bOwned;
	protected int m_iRequestedStage = -1;
	protected int m_iHUDLoggedStage = -1;
	protected float m_fNextStart;
	protected bool m_bFiniteHUD;
	protected bool m_bInfiniteHUD;
	protected bool m_bRestoredHUD;
	protected bool m_bClientInfiniteRunning;
	protected bool m_bClientMechanical;
	protected bool m_bClientDrowned;
	protected ChimeraCharacter m_Captain;

	override bool RunsOnClients() { return true; }
	override protected float GetCalmSeconds()
	{
		if (Replication.IsClient()) return 2;
		return super.GetCalmSeconds();
	}
	override protected bool ReadCheckArguments()
	{
		if (!System.IsCLIParam("cbmcCaptain"))
		{
			Fail("fuel_requires_connected_captain");
			return false;
		}
		return true;
	}
	override protected bool FindBoat()
	{
		if (m_World.GetWorldTime() / 1000 - m_fStart < 10) return false;
		foreach (CBM_HelmComponent helm : CBM_HelmComponent.CBMC_GetHelms())
		{
			if (!helm) continue;
			IEntity boat = helm.GetOwner();
			if (!boat || boat.IsDeleted() || boat.GetParent() || !InheritsPrefab(boat, m_Prefab)) continue;
			CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(boat.FindComponent(CBM_FloodingComponent));
			RplComponent rpl = RplComponent.Cast(boat.FindComponent(RplComponent));
			if (!flooding || !flooding.IsReady() || !rpl || !rpl.Id().IsValid()) continue;
			m_Boat = boat;
			m_Helm = helm;
			ReadHelmDoor();
			return true;
		}
		return false;
	}
	override protected void Begin()
	{
		m_Controller = CarControllerComponent.Cast(m_Boat.FindComponent(CarControllerComponent));
		m_Flooding = CBM_FloodingComponent.Cast(m_Boat.FindComponent(CBM_FloodingComponent));
		if (m_Controller) m_Fuel = m_Controller.GetFuelManager();
		if (!m_Controller || !m_Fuel || m_Fuel.GetFuelNodesList(m_aTanks) < 1)
		{
			Fail("requires_native_controller_and_fuel_tanks");
			return;
		}
		for (int slot = 0; slot < m_Flooding.GetCompartmentCount(); slot++)
		{
			if (!m_Flooding.IsEngineCompartment(slot)) continue;
			m_Engine = m_Flooding.GetNativeEngineHitZone(slot);
			m_iEngineCompartment = slot;
			break;
		}
		if (!m_Engine)
		{
			Fail("requires_native_engine");
			return;
		}
		if (Replication.IsClient()) return;
		m_fOriginalEngineWater = m_Flooding.GetFlooding(m_iEngineCompartment);
		m_bOriginalInfinite = m_Helm.IsInfiniteFuelEnabled();
		foreach (BaseFuelNode tank : m_aTanks)
		{
			SCR_FuelNode scriptedTank = SCR_FuelNode.Cast(tank);
			if (!scriptedTank)
			{
				Fail("fuel_check_requires_scripted_tank_damage_and_transfer");
				return;
			}
			m_aOriginalFuel.Insert(tank.GetFuel());
			m_aOriginalTankHealth.Insert(scriptedTank.GetHealth());
			m_aOriginalTankSimulation.Insert(tank.ShouldSimulate());
		}
		m_Helm.SetInfiniteFuelEnabled(false);
		// Infinite fuel clears these flags, so read them in finite mode.
		foreach (BaseFuelNode finiteTank : m_aTanks)
			m_aOriginalTransferFlags.Insert(TransferFlags(SCR_FuelNode.Cast(finiteTank)));
		m_Controller.StopEngine(false);
		SetFuel(1);
		m_Helm.CBMC_SetFuelStage(0);
		Log("event=ready check=fuel waiting_for_native_captain=1");
	}
	override protected void Update(float t, float timeSlice)
	{
		if (Replication.IsClient())
		{
			UpdateClient(t);
			return;
		}
		if (m_iStage == 9 || m_iStage == 10) m_Flooding.SetCompartmentFlooding(m_iEngineCompartment, 1);
		float elapsed = t - m_fStageAt;
		if (m_iStage == 0)
		{
			BaseCompartmentSlot pilot = GetPilotSlot();
			if (pilot && pilot.GetOccupant())
			{
				Case("native_player_captain_seated", true, Describe());
				Stage(1, t);
			}
			else if (t > 100) Fail("connected_client_never_seated");
			return;
		}
		if (m_iStage == 1 || m_iStage == 5 || m_iStage == 8 || m_iStage == 11)
		{
			if (m_Controller.IsEngineOn())
			{
				Case("native_pilot_start_stage_" + m_iStage, !m_Controller.GetEngineDrowned() && m_Engine.GetDamageState() != EDamageState.DESTROYED, Describe());
				m_fFuelBefore = m_Fuel.GetTotalFuel();
				if (m_iStage == 11)
				{
					m_Helm.SetInfiniteFuelEnabled(false);
					Stage(12, t);
				}
				else if (m_iStage == 8)
				{
					m_Flooding.SetCompartmentFlooding(m_iEngineCompartment, 1);
					Stage(9, t);
				}
				else Stage(m_iStage + 1, t);
			}
			else if (elapsed > 15) Fail("native_pilot_start_timeout stage=" + m_iStage + " " + Describe());
			return;
		}
		if (elapsed < 5) return;
		switch (m_iStage)
		{
			case 2:
				Case("finite_native_fuel_consumed", !m_Helm.IsInfiniteFuelEnabled() && m_Controller.IsEngineOn() && m_Fuel.GetTotalFuel() < m_fFuelBefore, string.Format("before=%1 %2", m_fFuelBefore, Describe()));
				SetFuel(0);
				Stage(3, t);
				break;
			case 3:
				Case("finite_empty_tank_stops_engine", !m_Fuel.HasFuel() && !m_Controller.IsEngineOn(), Describe());
				Stage(4, t);
				break;
			case 4:
				Case("finite_empty_native_restart_rejected", !m_Fuel.HasFuel() && !m_Controller.IsEngineOn(), Describe());
				m_Helm.SetInfiniteFuelEnabled(true);
				Stage(5, t);
				break;
			case 6:
				Case("infinite_native_reserve_is_not_consumed", m_Helm.IsInfiniteFuelEnabled() && m_Controller.IsEngineOn() && m_Fuel.HasFuel() && Math.AbsFloat(m_Fuel.GetTotalFuel() - m_fFuelBefore) < 0.0001, string.Format("before=%1 %2", m_fFuelBefore, Describe()));
				foreach (BaseFuelNode damagedTank : m_aTanks)
				{
					SCR_FuelNode.Cast(damagedTank).SetHealth(0);
					damagedTank.SetFuel(0);
				}
				Stage(14, t);
				break;
			case 14:
				bool reserveHeld = m_Helm.IsInfiniteFuelEnabled() && m_Controller.IsEngineOn();
				bool transferDisabled = true;
				foreach (BaseFuelNode checkedTank : m_aTanks)
				{
					SCR_FuelNode checkedScriptedTank = SCR_FuelNode.Cast(checkedTank);
					reserveHeld = reserveHeld && checkedScriptedTank.GetHealth() == 0 && !checkedTank.ShouldSimulate() && Math.AbsFloat(checkedTank.GetFuel() - checkedTank.GetMaxFuel()) < 0.0001;
					transferDisabled = transferDisabled && TransferFlags(checkedScriptedTank) == 0;
				}
				Case("infinite_reserve_survives_tank_damage_and_direct_empty_write", reserveHeld, Describe());
				Case("infinite_tanks_disable_receive_provide_and_drain", transferDisabled, Describe());
				m_Engine.SetHealthScaled(0);
				Stage(7, t);
				break;
			case 7:
				Case("infinite_fuel_preserves_mechanical_shutdown", m_Helm.IsInfiniteFuelEnabled() && m_Engine.GetDamageState() == EDamageState.DESTROYED && !m_Controller.IsEngineOn(), Describe());
				m_Engine.SetHealthScaled(1);
				Stage(8, t);
				break;
			case 9:
				Case("infinite_fuel_preserves_native_drowning_shutdown", m_Helm.IsInfiniteFuelEnabled() && m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn(), Describe());
				Stage(10, t);
				break;
			case 10:
				Case("infinite_fuel_drowned_native_restart_rejected", m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn(), Describe());
				m_Flooding.SetCompartmentFlooding(m_iEngineCompartment, 0);
				Stage(11, t);
				break;
			case 12:
				Case("finite_mode_restores_empty_quantity_and_exhaustion", !m_Helm.IsInfiniteFuelEnabled() && !m_Fuel.HasFuel() && !m_Controller.IsEngineOn(), Describe());
				bool transferRestored = true;
				for (int restoredTank = 0; restoredTank < m_aTanks.Count(); restoredTank++)
					transferRestored = transferRestored && m_aOriginalTransferFlags[restoredTank] != 0 && TransferFlags(SCR_FuelNode.Cast(m_aTanks[restoredTank])) == m_aOriginalTransferFlags[restoredTank];
				Case("finite_mode_restores_native_transfer_eligibility", transferRestored, Describe());
				Stage(13, t);
				break;
			case 13:
				Finish();
				break;
		}
	}
	protected void UpdateClient(float t)
	{
		m_Captain = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		BaseCompartmentSlot pilot = GetPilotSlot();
		if (m_Captain && pilot && !m_bEntryRequested)
		{
			m_bEntryRequested = true;
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(m_Captain.GetCompartmentAccessComponent());
			int door = pilot.PickDoorIndexForPoint(m_Captain.GetOrigin());
			bool accepted = access && access.GetInVehicle(m_Boat, pilot, true, door, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			Log(string.Format("event=entry check=fuel accepted=%1 door=%2", accepted, door));
		}
		RplComponent rpl = RplComponent.Cast(m_Boat.FindComponent(RplComponent));
		if (!m_bOwned && m_Captain && pilot && pilot.GetOccupant() == m_Captain && rpl && rpl.IsOwnerProxy())
		{
			m_bOwned = true;
			CameraHandlerComponent camera = CameraHandlerComponent.Cast(m_Captain.FindComponent(CameraHandlerComponent));
			if (camera) camera.SetThirdPerson(true);
			Case("local_player_owns_native_pilot_slot", true, Describe());
		}
		int stage = m_Helm.CBMC_GetFuelStage();
		if (m_bOwned && (stage == 1 || stage == 4 || stage == 5 || stage == 7 || stage == 8 || stage == 10 || stage == 11) && !m_Controller.IsEngineOn() && t >= m_fNextStart)
		{
			m_fNextStart = t + 0.25;
			m_Controller.TryStartEngine();
			if (m_iRequestedStage != stage)
			{
				m_iRequestedStage = stage;
				bool acceptedStart = m_Controller.StartEngine();
				Log(string.Format("event=pilot_start check=fuel stage=%1 request=%2 %3", stage, acceptedStart, Describe()));
			}
		}
		Widget gauge = FindHUDSlot("Slot-GaugeFuel");
		Widget warning = FindHUDSlot("Slot-DmgFuelTank");
		Widget speed = FindHUDSlot("Slot-GaugeSpeed");
		if (m_bOwned && m_iHUDLoggedStage != stage)
		{
			m_iHUDLoggedStage = stage;
			Log(string.Format("event=pilot_hud check=fuel stage=%1 hud=%2 gauge=%3 warning=%4 speed=%5 gauge_visible=%6 warning_visible=%7 speed_visible=%8", stage, m_Boat.FindComponent(BaseHUDComponent) != null, gauge != null, warning != null, speed != null, IsVisible(gauge), IsVisible(warning), IsVisible(speed)));
		}
		if (m_bOwned && gauge && warning && IsVisible(speed))
		{
			if (!m_bFiniteHUD && stage >= 1 && stage <= 4 && !m_Helm.IsInfiniteFuelEnabled() && IsVisible(gauge))
			{
				m_bFiniteHUD = true;
				Case("finite_pilot_fuel_gauge_visible", true, Describe());
			}
			if (!m_bInfiniteHUD && stage >= 5 && stage <= 11 && m_Helm.IsInfiniteFuelEnabled() && !IsVisible(gauge) && !IsVisible(warning))
			{
				m_bInfiniteHUD = true;
				Case("infinite_pilot_fuel_widgets_hidden_speed_retained", true, Describe());
			}
			if (!m_bRestoredHUD && stage >= 12 && !m_Helm.IsInfiniteFuelEnabled() && IsVisible(gauge))
			{
				m_bRestoredHUD = true;
				Case("finite_pilot_fuel_gauge_restored", true, Describe());
			}
		}
		if (stage == 6 && m_Helm.IsInfiniteFuelEnabled() && m_Controller.IsEngineOn()) m_bClientInfiniteRunning = true;
		if (stage == 7 && m_Engine.GetDamageState() == EDamageState.DESTROYED && !m_Controller.IsEngineOn()) m_bClientMechanical = true;
		if ((stage == 9 || stage == 10) && m_Controller.GetEngineDrowned() && !m_Controller.IsEngineOn()) m_bClientDrowned = true;
		if (stage == 13 && m_bRestoredHUD)
		{
			Case("seated_client_fuel_and_shutdown_sequence", m_bOwned && m_bFiniteHUD && m_bInfiniteHUD && m_bClientInfiniteRunning && m_bClientMechanical && m_bClientDrowned, string.Format("finite_hud=%1 infinite_hud=%2 running=%3 mechanical=%4 drowned=%5", m_bFiniteHUD, m_bInfiniteHUD, m_bClientInfiniteRunning, m_bClientMechanical, m_bClientDrowned));
			Finish();
		}
		else if (t > 180) Fail("fuel_client_sequence_or_pilot_hud_timeout stage=" + stage + " " + Describe());
	}
	protected Widget FindHUDSlot(string name)
	{
		BaseHUDComponent hud = BaseHUDComponent.Cast(m_Boat.FindComponent(BaseHUDComponent));
		if (!hud) return null;
		array<BaseInfoDisplay> displays = {};
		hud.GetInfoDisplays(displays);
		foreach (BaseInfoDisplay display : displays)
		{
			Widget found = FindDisplaySlot(display, name);
			if (found) return found;
		}
		return null;
	}
	protected Widget FindDisplaySlot(BaseInfoDisplay display, string name)
	{
		SCR_InfoDisplay scripted = SCR_InfoDisplay.Cast(display);
		if (scripted && scripted.GetRootWidget())
		{
			Widget found = scripted.GetRootWidget().FindAnyWidget(name);
			if (found) return found;
		}
		GroupInfoDisplay group = GroupInfoDisplay.Cast(display);
		if (!group) return null;
		array<BaseInfoDisplay> children = {};
		group.GetInfoDisplays(children);
		foreach (BaseInfoDisplay child : children)
		{
			Widget nested = FindDisplaySlot(child, name);
			if (nested) return nested;
		}
		return null;
	}
	protected bool IsVisible(Widget widget)
	{
		if (!widget) return false;
		while (widget)
		{
			if (!widget.IsVisible() || widget.GetOpacity() < 0.01) return false;
			widget = widget.GetParent();
		}
		return true;
	}
	protected void SetFuel(float amount)
	{
		foreach (BaseFuelNode tank : m_aTanks) tank.SetFuel(0);
		if (amount > 0) m_aTanks[0].SetFuel(amount);
	}
	protected int TransferFlags(SCR_FuelNode tank)
	{
		int flags;
		if (tank.CanReceiveFuel()) flags = flags | SCR_EFuelNodeTypeFlag.CAN_RECEIVE_FUEL;
		if (tank.CanProvideFuel()) flags = flags | SCR_EFuelNodeTypeFlag.CAN_PROVIDE_FUEL;
		if (tank.HasAnyTypeFlag(SCR_EFuelNodeTypeFlag.CAN_BE_DRAINED)) flags = flags | SCR_EFuelNodeTypeFlag.CAN_BE_DRAINED;
		return flags;
	}
	protected string Describe()
	{
		return string.Format("stage=%1 infinite=%2 fuel=%3 engine_on=%4 drowned=%5 native_engine_state=%6 owner_proxy=%7", m_Helm.CBMC_GetFuelStage(), m_Helm.IsInfiniteFuelEnabled(), m_Fuel.GetTotalFuel(), m_Controller.IsEngineOn(), m_Controller.GetEngineDrowned(), m_Engine.GetDamageState(), RplComponent.Cast(m_Boat.FindComponent(RplComponent)).IsOwnerProxy());
	}
	protected void Stage(int stage, float t)
	{
		m_iStage = stage;
		m_fStageAt = t;
		m_Helm.CBMC_SetFuelStage(stage);
		Log("event=stage check=fuel " + Describe());
	}
	override protected void End()
	{
		if (!Replication.IsClient() && m_Helm)
		{
			if (m_iEngineCompartment >= 0) m_Flooding.SetCompartmentFlooding(m_iEngineCompartment, m_fOriginalEngineWater);
			m_Helm.SetInfiniteFuelEnabled(false);
			for (int tank = 0; tank < m_aOriginalFuel.Count(); tank++)
			{
				SCR_FuelNode.Cast(m_aTanks[tank]).SetHealth(m_aOriginalTankHealth[tank]);
				m_aTanks[tank].SetShouldSimulate(m_aOriginalTankSimulation[tank]);
				m_aTanks[tank].SetFuel(m_aOriginalFuel[tank]);
			}
			m_Helm.SetInfiniteFuelEnabled(m_bOriginalInfinite);
		}
		super.End();
	}
}

//! Synchronizes this diagnostic's phases; never written outside a requested check.
modded class CBM_HelmComponent
{
	[RplProp()]
	protected int m_iCBMCFuelStage;
	int CBMC_GetFuelStage() { return m_iCBMCFuelStage; }
	void CBMC_SetFuelStage(int stage)
	{
		if (!CBMC_Check.IsRequested() || Replication.IsClient()) return;
		m_iCBMCFuelStage = stage;
		Replication.BumpMe();
	}
}
