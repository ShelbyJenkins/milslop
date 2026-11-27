enum CBM_DeckManeuver
{
	NONE,
	CAPTAIN,
	SHARP_TURN
}

[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer/Ship Acceptance", description: "Deck acceptance: native client captain entry/exit, or full-throttle acceleration followed by a hard turn. Attach beside the deck recorder.")]
class CBM_DeckManeuverComponentClass : ScriptComponentClass
{
}

class CBM_DeckManeuverComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.ComboBox, "Automatic deck scenario. Disabled when no maneuver is selected.", enums: ParamEnumArray.FromEnum(CBM_DeckManeuver))]
	protected CBM_DeckManeuver m_eManeuver;
	[Attribute("5", UIWidgets.EditBox, "Seconds of baseline after the recorder's settling window, before the maneuver.")]
	protected float m_fBaselineSeconds;
	[Attribute("10", UIWidgets.EditBox, "Seconds the connected player stays in the captain's seat before requesting a native exit.")]
	protected float m_fCaptainSeconds;
	[Attribute("-1", UIWidgets.Slider, "Rudder held before, during and after captain entry; shared by the server and client test driver.", "-1 1 2")]
	protected float m_fCaptainRudder;
	[Attribute("10", UIWidgets.EditBox, "Seconds to record after captain exit/ownership return, or after centering the rudder.")]
	protected float m_fRecoverySeconds;
	[Attribute("9", UIWidgets.EditBox, "Minimum forward speed in m/s before a full-throttle speed plateau can qualify as full speed.")]
	protected float m_fMinimumFullSpeed;
	[Attribute("5", UIWidgets.EditBox, "Seconds full-throttle speed must stay within Plateau Spread before turning.")]
	protected float m_fPlateauSeconds;
	[Attribute("0.1", UIWidgets.EditBox, "Maximum speed spread in m/s over the full-throttle plateau.")]
	protected float m_fPlateauSpread;
	[Attribute("90", UIWidgets.EditBox, "Heading change in degrees required with full starboard rudder before recovery.")]
	protected float m_fTurnDegrees;
	[Attribute("180", UIWidgets.EditBox, "Maximum recording seconds allowed to complete the scenario; timeout fails the check.")]
	protected float m_fTimeoutSeconds;
	[Attribute("0", UIWidgets.Slider, "Sea state after reaching full speed; zero keeps the authored sea. Requires a Nobody's Sea controller named CBM_DeckSea.", "0 8 1")]
	protected int m_iSeaState;
	[Attribute("120", UIWidgets.EditBox, "Seconds to run straight in the sea stage, including its transition, before the hard turn.")]
	protected float m_fSeaSeconds;
	[Attribute("20", UIWidgets.EditBox, "Seconds to transition from calm water to the selected sea state.")]
	protected float m_fSeaTransitionSeconds;

	protected string m_sStage = "baseline";
	protected float m_fStageAt;
	protected float m_fCaptainControlAt = -1;
	protected float m_fPlateauAt = -1;
	protected float m_fLowSpeed;
	protected float m_fHighSpeed;
	protected vector m_vTurnForward;
	protected CBM_DeckHierarchyBoatDriveComponent m_Drive;
	protected CBM_HelmComponent m_Helm;
	protected CarControllerComponent m_Controller;
	protected VehicleWheeledSimulation m_Simulation;
	protected RplComponent m_Replication;
	protected SCR_CompartmentAccessComponent m_Access;
	protected int m_iDoor;
	protected NS_SeaStateComponent m_Sea;

	bool IsEnabled()
	{
		return m_eManeuver != CBM_DeckManeuver.NONE;
	}

	bool IsController()
	{
		if (m_eManeuver == CBM_DeckManeuver.CAPTAIN)
			return RplSession.Mode() == RplMode.Client && CBM_DeckViewRecorderComponent.IsActor();
		return RplSession.Mode() != RplMode.Client;
	}

	bool IsComplete()
	{
		return !IsEnabled() || !IsController() || m_sStage == "done" || m_sStage == "failed";
	}

	bool IsSeaReady()
	{
		return m_iSeaState == 0 || (m_Sea && m_Sea.CBMC_RebuiltSeaState() == m_iSeaState);
	}

	bool ValidSettings()
	{
		if (m_iSeaState < 0 || m_iSeaState > 8 || (m_iSeaState > 0 && (m_eManeuver != CBM_DeckManeuver.SHARP_TURN || m_fSeaTransitionSeconds < 0 || m_fSeaSeconds < m_fSeaTransitionSeconds + 10)))
			return false;
		return m_eManeuver >= CBM_DeckManeuver.NONE && m_eManeuver <= CBM_DeckManeuver.SHARP_TURN && m_fBaselineSeconds >= 2 && m_fCaptainSeconds >= 5 && m_fRecoverySeconds >= 10 && m_fMinimumFullSpeed >= 1 && m_fPlateauSeconds >= 5 && m_fPlateauSpread > 0 && m_fPlateauSpread <= 0.2 && m_fTurnDegrees >= 45 && m_fTurnDegrees <= 150 && m_fTimeoutSeconds >= 60;
	}

	string Settings()
	{
		string settings = string.Format("M,%1,%2,%3,%4,%5,%6,%7,%8", m_eManeuver, m_fBaselineSeconds, m_fCaptainSeconds, m_fRecoverySeconds, m_fMinimumFullSpeed, m_fPlateauSeconds, m_fPlateauSpread, m_fTurnDegrees);
		if (m_iSeaState > 0)
			settings += string.Format("\nQ,%1,%2,%3", m_iSeaState, m_fSeaSeconds, m_fSeaTransitionSeconds);
		return settings;
	}

	//! Called once per recorded frame. Only the client drives CAPTAIN; only the server drives TURN.
	//! The other peer records the actual seat, ownership, speed and native controls independently.
	void Advance(IEntity ship, float elapsed, float settle)
	{
		if (!m_Controller)
		{
			m_Controller = CarControllerComponent.Cast(ship.FindComponent(CarControllerComponent));
			m_Simulation = VehicleWheeledSimulation.Cast(ship.FindComponent(VehicleWheeledSimulation));
			m_Replication = RplComponent.Cast(ship.FindComponent(RplComponent));
			m_Helm = CBM_HelmComponent.Cast(ship.FindComponent(CBM_HelmComponent));
			m_Drive = CBM_DeckHierarchyBoatDriveComponent.Cast(ship.FindComponent(CBM_DeckHierarchyBoatDriveComponent));
			IEntity sea = ship.GetWorld().FindEntityByName("CBM_DeckSea");
			if (sea)
				m_Sea = NS_SeaStateComponent.Cast(sea.FindComponent(NS_SeaStateComponent));
			if (m_Helm && m_eManeuver == CBM_DeckManeuver.CAPTAIN)
				m_Helm.CBMC_EnablePlayerHelm();
		}
		if (!m_Controller || !m_Simulation || !m_Replication || !m_Helm)
		{
			Stage("failed", elapsed);
			return;
		}
		if (m_eManeuver == CBM_DeckManeuver.CAPTAIN && !Replication.IsClient() && m_Drive)
		{
			m_Drive.SetPaused(true);
			m_Helm.StartEngine();
			m_Helm.SetThrottle(1);
			m_Helm.SetRudder(m_fCaptainRudder);
		}
		if (!IsController() || IsComplete())
			return;
		if (elapsed > m_fTimeoutSeconds)
		{
			Stage("failed", elapsed);
			return;
		}
		float speed = vector.Dot(ship.GetPhysics().GetVelocity(), ship.GetTransformAxis(2));
		if (m_eManeuver == CBM_DeckManeuver.CAPTAIN)
			Captain(ship, elapsed, settle, speed);
		else
			Turn(ship, elapsed, settle, speed);
	}

	void ApplyCaptainControls()
	{
		if (m_eManeuver != CBM_DeckManeuver.CAPTAIN || !IsController() || (m_sStage != "boarding" && m_sStage != "captain"))
			return;
		if (!m_Replication.IsOwnerProxy() || !m_Helm.IsThrottlePilot(SCR_PlayerController.GetLocalControlledEntity()))
			return;
		float now = GetOwner().GetWorld().GetWorldTime();
		if (m_fCaptainControlAt < 0) m_fCaptainControlAt = now;
		// Helm Hold requires released controls after entry before accepting adjustment.
		float ahead;
		if (now - m_fCaptainControlAt >= 250) ahead = 1;
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext("CarContext", 100);
		input.SetActionValue("CarThrust", ahead);
		input.SetActionValue("CarBrake", 0);
		input.SetActionValue("CBM_ThrottleFast", ahead);
		float steering = -m_fCaptainRudder;
		if (m_Helm.IsHelmHoldEnabled())
		{
			steering = Math.Clamp((m_Helm.GetHeldRudder() - m_fCaptainRudder) * 10, -1, 1);
			if (ahead == 0) steering = 0;
		}
		input.SetActionValue("CarSteering", steering);
	}

	protected void Captain(IEntity ship, float elapsed, float settle, float speed)
	{
		ChimeraCharacter player = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		BaseCompartmentSlot slot = m_Controller.GetPilotCompartmentSlot();
		if (!player || !slot)
			return;
		if (m_sStage == "baseline" && elapsed >= settle + m_fBaselineSeconds)
		{
			if (!SpeedPlateau(elapsed, speed, 1))
				return;
			m_Access = SCR_CompartmentAccessComponent.Cast(player.GetCompartmentAccessComponent());
			array<int> doors = {};
			slot.GetAvailableDoorIndices(doors);
			SCR_BaseCompartmentManagerComponent compartments = SCR_BaseCompartmentManagerComponent.Cast(ship.FindComponent(SCR_BaseCompartmentManagerComponent));
			if (!m_Access || !compartments || doors.IsEmpty() || slot.GetOccupant())
			{
				Stage("failed", elapsed);
				return;
			}
			m_iDoor = doors[0];
			vector entry[4];
			compartments.GetDoorInfo(m_iDoor).GetEntryPointInfo().GetWorldTransform(entry);
			player.Teleport(entry);
			if (!m_Access.GetInVehicle(ship, slot, false, m_iDoor, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false))
				Stage("failed", elapsed);
			else
				Stage("boarding", elapsed);
		}
		else if (m_sStage == "boarding" && slot.GetOccupant() == player && m_Replication.IsOwnerProxy())
		{
			if (!m_Helm.IsHelmHoldEnabled() || m_Helm.GetHeldThrottle() >= 0.999)
				Stage("captain", elapsed);
		}
		else if (m_sStage == "captain")
		{
			if (elapsed - m_fStageAt >= m_fCaptainSeconds)
			{
				GetGame().GetInputManager().SetActionValue("CarThrust", 0);
				GetGame().GetInputManager().SetActionValue("CBM_ThrottleFast", 0);
				GetGame().GetInputManager().SetActionValue("CarSteering", 0);
				if (!ExitCaptain(ship, player))
					Stage("failed", elapsed);
				else
					Stage("leaving", elapsed);
			}
		}
		else if (m_sStage == "leaving" && !slot.GetOccupant() && !m_Replication.IsOwnerProxy())
		{
			CBM_ShipPlaybackComponent playback = CBM_ShipPlaybackComponent.Cast(ship.FindComponent(CBM_ShipPlaybackComponent));
			if (playback && playback.IsPlaying())
				Stage("recovery", elapsed);
		}
		else if (m_sStage == "recovery" && elapsed - m_fStageAt >= m_fRecoverySeconds)
			Stage("done", elapsed);
	}

	protected bool ExitCaptain(IEntity ship, IEntity player)
	{
		ActionsManagerComponent manager = ActionsManagerComponent.Cast(ship.FindComponent(ActionsManagerComponent));
		if (!manager)
			return false;
		array<BaseUserAction> actions = {};
		manager.GetActionsList(actions);
		foreach (BaseUserAction action : actions)
		{
			SCR_JumpOutAction exit = SCR_JumpOutAction.Cast(action);
			if (exit && exit.CanBePerformedScript(player))
			{
				exit.PerformAction(ship, player);
				return true;
			}
		}
		return false;
	}

	protected void Turn(IEntity ship, float elapsed, float settle, float speed)
	{
		if (m_sStage == "baseline" && elapsed >= settle + m_fBaselineSeconds)
		{
			if (!m_Drive)
			{
				Stage("failed", elapsed);
				return;
			}
			m_Drive.SetPaused(true);
			m_Helm.SetThrottle(1);
			m_Helm.SetRudder(0);
			Stage("accelerate", elapsed);
		}
		else if (m_sStage == "accelerate")
		{
			if (SpeedPlateau(elapsed, speed, m_fMinimumFullSpeed))
			{
				if (m_iSeaState == 0)
					BeginTurn(ship, elapsed);
				else if (m_Sea && m_Sea.SetSeaState(m_iSeaState, m_fSeaTransitionSeconds))
					Stage("sea", elapsed);
				else
					Stage("failed", elapsed);
			}
		}
		else if (m_sStage == "sea" && elapsed - m_fStageAt >= m_fSeaSeconds)
			BeginTurn(ship, elapsed);
		else if (m_sStage == "turn")
		{
			vector forward = ship.GetTransformAxis(2);
			float angle = Math.Atan2(m_vTurnForward[2] * forward[0] - m_vTurnForward[0] * forward[2], vector.Dot(m_vTurnForward, forward)) * Math.RAD2DEG;
			if (angle >= m_fTurnDegrees)
			{
				m_Helm.SetRudder(0);
				Stage("recovery", elapsed);
			}
		}
		else if (m_sStage == "recovery" && elapsed - m_fStageAt >= m_fRecoverySeconds)
			Stage("done", elapsed);
	}

	protected bool SpeedPlateau(float elapsed, float speed, float minimum)
	{
		m_fLowSpeed = Math.Min(m_fLowSpeed, speed);
		m_fHighSpeed = Math.Max(m_fHighSpeed, speed);
		if (speed < minimum || m_fPlateauAt < 0 || m_fHighSpeed - m_fLowSpeed > m_fPlateauSpread)
		{
			m_fPlateauAt = elapsed;
			m_fLowSpeed = speed;
			m_fHighSpeed = speed;
		}
		return elapsed - m_fPlateauAt >= m_fPlateauSeconds;
	}

	protected void BeginTurn(IEntity ship, float elapsed)
	{
		m_vTurnForward = ship.GetTransformAxis(2);
		m_Helm.SetRudder(1);
		Stage("turn", elapsed);
	}

	string Sample(IEntity ship)
	{
		if (!m_Controller || !m_Simulation || !m_Replication)
			return "D,failed,0,0,0,0,0,0";
		BaseCompartmentSlot slot = m_Controller.GetPilotCompartmentSlot();
		bool seated = slot && slot.GetOccupant();
		float speed = vector.Dot(ship.GetPhysics().GetVelocity(), ship.GetTransformAxis(2));
		string stage = "observe";
		if (IsController())
			stage = m_sStage;
		ChimeraWorld world = GetGame().GetWorld();
		float serverTime = world.GetServerTimestamp().DiffMilliseconds(null);
		string sample = string.Format("D,%1,%2,%3,%4,%5,%6,%7", stage, m_Replication.IsOwner(), seated, speed.ToString(-1, 4), m_Simulation.GetThrottle().ToString(-1, 4), m_Simulation.GetSteering().ToString(-1, 4), serverTime.ToString(-1, 2));
		if (m_iSeaState > 0 && m_Sea)
			sample += string.Format("\nN,%1,%2,%3,%4", m_Sea.GetTargetSeaState(), m_Sea.GetCurrentOceanWindSpeed(), m_Sea.GetCurrentOceanAmplitude(), m_Sea.CBMC_RebuiltSeaState());
		return sample;
	}

	protected void Stage(string stage, float elapsed)
	{
		Print(string.Format("CBM_DECK_MANEUVER event=stage stage=%1 previous=%2 seconds=%3", stage, m_sStage, elapsed), LogLevel.NORMAL);
		m_sStage = stage;
		m_fStageAt = elapsed;
	}
}

//! The target is published before the flash; judge only after this machine rebuilds its ocean.
modded class NS_SeaStateComponent
{
	protected float m_fCBMRebuiltSeaState = -1;

	float CBMC_RebuiltSeaState() { return m_fCBMRebuiltSeaState; }

	protected override void RebuildOcean()
	{
		super.RebuildOcean();
		m_fCBMRebuiltSeaState = -1;
		NS_SeaStateTemplate target = FindTemplate(m_iTargetCode);
		if (!target || !target.ReadMaterialPresets())
			return;
		// Clients do not receive the shown-state number. Match the rebuilt materials;
		// wind direction can follow weather independently of the selected sea state.
		NS_SeaStateValues expected = new NS_SeaStateValues();
		expected.CopyFrom(target);
		expected.m_fWindAngleDegrees = m_Shown.m_fWindAngleDegrees;
		if (m_Shown.SameLook(expected))
			m_fCBMRebuiltSeaState = m_iTargetCode;
	}
}

//! The shared deck world's empty helm is normally reserved for its cruise driver.
modded class CBM_HelmComponent
{
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (IsThrottlePilot(SCR_PlayerController.GetLocalControlledEntity()))
			CBM_DeckViewRecorderComponent.ApplyCaptainControls();
		super.EOnFrame(owner, timeSlice);
	}

	void CBMC_EnablePlayerHelm()
	{
		m_bPlayerHelm = true;
	}
}
