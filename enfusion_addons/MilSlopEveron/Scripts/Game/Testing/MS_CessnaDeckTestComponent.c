[ComponentEditorProps(category: "GameScripted/Mil Slop/Testing", description: "Cessna exercises on the moving Adelaide: manual or scripted takeoff, and F9 to set up a landing approach. F8 toggles the side chase camera.")]
class MS_CessnaDeckTestComponentClass : ScriptComponentClass
{
}

class MS_CessnaDeckTestComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Start airborne behind the ship for a manual landing instead of taking off.")]
	protected bool m_bLanding;
	[Attribute("0", UIWidgets.CheckBox, "Fly the takeoff automatically. Disable to start seated on the cleared runway with manual controls.")]
	protected bool m_bScriptedTakeoff;
	[Attribute("3", UIWidgets.EditBox, "Seconds after the local player appears before boarding, allowing spawn placement to finish.")]
	protected float m_fBoardingDelaySeconds;
	[Attribute("1", UIWidgets.CheckBox, "Start in the side chase camera. F8 switches between this view and the player's camera.")]
	protected bool m_bSideChaseCamera;
	[Attribute("-30 8 -10", UIWidgets.EditBox, "Chase camera offset in metres: side, height and fore/aft, relative to the aircraft's horizontal heading.")]
	protected vector m_vChaseOffset;
	[Attribute("55", UIWidgets.EditBox, "Side chase camera vertical field of view in degrees.")]
	protected float m_fChaseFOV;
	[Attribute("6", UIWidgets.EditBox, "Minimum ship speed in m/s before departure or approach setup.")]
	protected float m_fMinimumShipSpeed;
	[Attribute("8", UIWidgets.EditBox, "Seconds in the cockpit after the ship is underway before starting the exercise.")]
	protected float m_fCountdownSeconds;
	[Attribute("27", UIWidgets.EditBox, "Forward airspeed in m/s at which the takeoff script raises the nose.")]
	protected float m_fRotateSpeed;
	[Attribute("8", UIWidgets.EditBox, "Nose-up pitch in degrees during the scripted climb.")]
	protected float m_fClimbPitch;
	[Attribute("40", UIWidgets.EditBox, "Height above the flight deck in metres at which takeoff hands control to the player.")]
	protected float m_fHandoffHeight;
	[Attribute("-6.6 60 -470", UIWidgets.EditBox, "Landing start in the ship's model frame: runway lateral offset, height, and distance astern, in metres.")]
	protected vector m_vApproachOffset;
	[Attribute("27", UIWidgets.EditBox, "Initial landing airspeed in m/s, along the ship's heading.")]
	protected float m_fApproachSpeed;
	[Attribute("2", UIWidgets.EditBox, "Initial landing descent speed in m/s.")]
	protected float m_fApproachSink;
	[Attribute("-4", UIWidgets.EditBox, "Initial landing nose-up pitch in degrees.")]
	protected float m_fApproachPitch;
	[Attribute("0.32", UIWidgets.Slider, "Initial landing throttle, handed to the player with normal flight controls.", "0 1 0.01")]
	protected float m_fApproachThrottle;
	[Attribute("-0.15", UIWidgets.Slider, "Initial elevator trim for the airborne landing setup.", "-1 1 0.01")]
	protected float m_fApproachTrim;
	[Attribute("120", UIWidgets.EditBox, "Maximum seconds to prepare or complete a scripted departure before handing back control with a failure hint.")]
	protected float m_fTimeoutSeconds;

	protected static MS_CessnaDeckTestComponent s_Instance;
	protected IEntity m_Ship;
	protected Vehicle m_Plane;
	protected RplComponent m_Replication;
	protected CarControllerComponent m_Controller;
	protected C172_FlightController m_Flight;
	protected ChimeraCharacter m_Player;
	protected string m_sStage = "waiting";
	protected float m_fElapsed;
	protected float m_fStageAt;
	protected float m_fNextSample;
	protected float m_fNextOwnershipAsk;
	protected bool m_bEntryRequested;
	protected float m_fPlayerAt = -1;
	protected SCR_CameraBase m_ChaseCamera;
	protected CameraBase m_PreviousCamera;
	protected bool m_bCameraToggleDown;
	protected bool m_bApproachKeyDown;
	protected bool m_bApproachRequested;
	protected float m_fApproachRequestedAt;
	protected vector m_vRunway;
	protected float m_fDeckHeight;
	protected float m_fPitch;
	protected float m_fPitchTrim;
	protected float m_fRoll;
	protected float m_fYaw;
	protected float m_fThrottle;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		s_Instance = this;
		SetEventMask(owner, EntityEvent.FRAME | EntityEvent.POSTFRAME);
	}

	static MS_CessnaDeckTestComponent ForPlane(IEntity plane)
	{
		if (s_Instance && s_Instance.m_Plane == plane)
			return s_Instance;
		return null;
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		m_fElapsed += timeSlice;
		if (!m_Ship)
			m_Ship = CBM_FlightDeckComponent.MS_FindShip(owner.GetWorld());
		if (!m_Ship)
			return;
		if (!m_Plane)
		{
			// Authored vehicle names are not preserved on replicated client proxies.
			owner.GetWorld().QueryEntitiesBySphere(m_Ship.GetOrigin(), 200, FindPlane);
			if (!m_Plane)
				return;
			m_Controller = CarControllerComponent.Cast(m_Plane.GetVehicleController());
			m_Flight = C172_FlightController.Cast(m_Plane.FindComponent(C172_FlightController));
			m_Replication = RplComponent.Cast(m_Plane.FindComponent(RplComponent));
		}
		if (!m_Ship || !m_Ship.GetPhysics() || !m_Plane.GetPhysics() || !m_Controller || !m_Flight)
			return;

		if (m_fElapsed >= m_fNextSample)
		{
			m_fNextSample = m_fElapsed + 1;
			Print(string.Format("MS_CESSNA_DECK event=sample client=%1 stage=%2 t=%3 local=%4 velocity=%5 angles=%6 ship_speed=%7 owner=%8 throttle=%9", Replication.IsClient(), m_sStage, m_fElapsed, m_Ship.CoordToLocal(m_Plane.GetOrigin()), m_Plane.GetPhysics().GetVelocity(), m_Plane.GetAngles(), ShipSpeed(), m_Replication.IsOwner(), m_Flight.GetThrottle()), LogLevel.NORMAL);
		}

		ChimeraCharacter player = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		UpdateSideCamera(player);
		if (m_bApproachRequested && m_fElapsed - m_fApproachRequestedAt > 10)
		{
			m_bApproachRequested = false;
			SCR_HintManagerComponent.ShowCustomHint("Approach could not be prepared. Keep the pilot seated, the aircraft engine running and the ship underway. Restart the scenario if the aircraft is damaged.", "Adelaide flight deck", 10);
		}
		if (!player || (m_sStage == "failed" && !m_bApproachRequested))
			return;
		if (m_fPlayerAt < 0)
			m_fPlayerAt = m_fElapsed;
		if (m_sStage != "manual" && m_sStage != "failed" && !m_bApproachRequested && m_fElapsed > m_fTimeoutSeconds)
		{
			Finish("failed", "Setup or takeoff timed out. Restart the scenario to try again.");
			return;
		}

		BaseCompartmentSlot seat = m_Controller.GetPilotCompartmentSlot();
		if (!seat)
			return;
		if (!m_bEntryRequested)
		{
			if (m_fElapsed - m_fPlayerAt < m_fBoardingDelaySeconds)
				return;
			if (seat.GetOccupant())
				return;
			SCR_CompartmentAccessComponent access = SCR_CompartmentAccessComponent.Cast(player.GetCompartmentAccessComponent());
			if (!access)
				return;
			int door = seat.PickDoorIndexForPoint(player.GetOrigin());
			m_bEntryRequested = access.GetInVehicle(m_Plane, seat, true, door, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			m_Player = player;
			return;
		}
		if (seat.GetOccupant() != m_Player)
		{
			if (m_sStage != "waiting" && m_sStage != "manual")
				Finish("failed", "The pilot left the aircraft. Restart the scenario to try again.");
			return;
		}

		// The deck holds a parked aircraft until its pilot uses a control. Report that through the
		// seated player's controller, as manual car controls do, before applying scripted flight controls.
		if (Replication.IsClient() && m_fElapsed >= m_fNextOwnershipAsk && (m_sStage != "manual" || m_bApproachRequested || OnDeck()))
		{
			m_fNextOwnershipAsk = m_fElapsed + 0.25;
			SCR_PlayerController.Cast(GetGame().GetPlayerController()).CBM_ReportDeckDriving(m_Plane);
		}
		if (m_Replication && !m_Replication.IsOwner())
			return;
		if (m_bApproachRequested)
		{
			m_Controller.StartEngine();
			C172_EngineController approachEngine = C172_EngineController.Cast(m_Plane.FindComponent(C172_EngineController));
			if (approachEngine && approachEngine.IsEngineOn() && ShipSpeed() >= m_fMinimumShipSpeed)
				BeginApproach();
			return;
		}
		if (m_sStage == "manual")
			return;

		if (m_sStage == "waiting")
		{
			m_Controller.StartEngine();
			m_Controller.SetPersistentHandBrake(true);
			C172_EngineController engine = C172_EngineController.Cast(m_Plane.FindComponent(C172_EngineController));
			if (!engine || !engine.IsEngineOn() || ShipSpeed() < m_fMinimumShipSpeed || !OnDeck())
				return;
			m_vRunway = m_Ship.CoordToLocal(m_Plane.GetOrigin());
			m_fDeckHeight = m_vRunway[1];
			Stage("countdown");
			SCR_HintManagerComponent.ShowCustomHint(string.Format("Ship underway. Exercise begins in %1 seconds. F8: side chase / cockpit. F9: landing approach.", m_fCountdownSeconds), "Adelaide flight deck", m_fCountdownSeconds);
		}
		else if (m_sStage == "countdown" && m_fElapsed - m_fStageAt >= m_fCountdownSeconds)
		{
			if (m_bLanding)
				BeginApproach();
			else if (!m_bScriptedTakeoff)
			{
				m_Controller.SetPersistentHandBrake(true);
				Finish("manual", "Runway clear, engine running. Release the parking brake to depart. F8: side chase / cockpit. F9: landing approach.");
			}
			else
			{
				m_Controller.SetPersistentHandBrake(false);
				Stage("takeoff");
				SCR_HintManagerComponent.ShowCustomHint("Scripted takeoff. Use pitch, roll, rudder or brakes to take over.", "Adelaide flight deck", 6);
			}
		}
		if (m_sStage == "takeoff" || m_sStage == "climb")
			FlyDeparture(timeSlice);
	}

	protected bool FindPlane(IEntity entity)
	{
		if (!entity.GetParent() && entity.FindComponent(C172_FlightController))
			m_Plane = Vehicle.Cast(entity);
		return !m_Plane;
	}

	protected void UpdateSideCamera(ChimeraCharacter player)
	{
		BaseCompartmentSlot seat = m_Controller.GetPilotCompartmentSlot();
		if (!player || !seat || seat.GetOccupant() != player)
		{
			ReleaseCamera();
			return;
		}
		InputManager input = GetGame().GetInputManager();
		input.ActivateContext("MS_CessnaCameraContext");
		bool toggle = input.GetActionValue("MS_CessnaSideCamera") > 0.5;
		if (toggle && !m_bCameraToggleDown)
			m_bSideChaseCamera = !m_bSideChaseCamera;
		m_bCameraToggleDown = toggle;
		bool approach = input.GetActionValue("MS_CessnaLandingApproach") > 0.5;
		if (approach && !m_bApproachKeyDown)
		{
			m_bApproachRequested = true;
			m_fApproachRequestedAt = m_fElapsed;
		}
		m_bApproachKeyDown = approach;
		if (!m_bSideChaseCamera)
		{
			ReleaseCamera();
			return;
		}
		CameraManager cameras = GetGame().GetCameraManager();
		if (!m_ChaseCamera)
		{
			m_ChaseCamera = SCR_CameraBase.Cast(GetGame().SpawnEntity(SCR_CameraBase, GetOwner().GetWorld()));
			if (!m_ChaseCamera)
				return;
			m_ChaseCamera.SetFOVDegree(m_fChaseFOV);
			m_ChaseCamera.SetFarPlane(5000);
			m_PreviousCamera = cameras.CurrentCamera();
		}
		PlaceSideCamera();
		if (cameras.CurrentCamera() != m_ChaseCamera)
			cameras.SetCamera(m_ChaseCamera);
	}

	override void EOnPostFrame(IEntity owner, float timeSlice)
	{
		if (!m_ChaseCamera || !m_Plane)
			return;
		// Follow the final rendered aircraft pose, with a level horizon rather than its bank.
		PlaceSideCamera();
		m_ChaseCamera.ApplyTransform(timeSlice);
	}

	protected void PlaceSideCamera()
	{
		vector forward = m_Plane.VectorToParent(vector.Forward);
		forward[1] = 0;
		forward.Normalize();
		vector right = Vector(forward[2], 0, -forward[0]);
		vector position = m_Plane.GetOrigin() + right * m_vChaseOffset[0] + vector.Up * m_vChaseOffset[1] + forward * m_vChaseOffset[2];
		vector target = m_Plane.GetOrigin() + vector.Up;
		vector transform[4];
		Math3D.DirectionAndUpMatrix((target - position).Normalized(), vector.Up, transform);
		transform[3] = position;
		m_ChaseCamera.SetWorldTransform(transform);
		m_ChaseCamera.Update();
	}

	protected void ReleaseCamera()
	{
		if (!m_ChaseCamera)
			return;
		CameraManager cameras = GetGame().GetCameraManager();
		if (cameras && cameras.CurrentCamera() == m_ChaseCamera)
			cameras.SetCamera(m_PreviousCamera);
		SCR_EntityHelper.DeleteEntityAndChildren(m_ChaseCamera);
		m_ChaseCamera = null;
		m_PreviousCamera = null;
	}

	protected float ShipSpeed()
	{
		return vector.Dot(m_Ship.GetPhysics().GetVelocity(), m_Ship.VectorToParent(vector.Forward));
	}

	protected bool OnDeck()
	{
		VehicleWheeledSimulation wheels = m_Controller.GetSimulation();
		for (int wheel = 0; wheel < wheels.WheelCount(); wheel++)
		{
			IEntity contact = wheels.WheelGetContactEntity(wheel);
			if (wheels.WheelHasContact(wheel) && contact && contact.GetRootParent() == m_Ship)
				return true;
		}
		return false;
	}

	protected void BeginApproach()
	{
		C172_FlapsController flaps = C172_FlapsController.Cast(m_Plane.FindComponent(C172_FlapsController));
		if (flaps && flaps.GetFlapTarget() == 0)
		{
			if (flaps.IsLockedOut())
				return;
			flaps.RequestToggle();
		}
		m_bApproachRequested = false;
		m_Controller.SetPersistentHandBrake(false);
		vector ship[4], local[4], approach[4];
		m_Ship.GetWorldTransform(ship);
		Math3D.AnglesToMatrix(Vector(0, m_fApproachPitch, 0), local);
		local[3] = m_vApproachOffset;
		Math3D.MatrixMultiply4(ship, local, approach);
		m_Plane.SetWorldTransform(approach);
		m_Plane.Update();
		Physics physics = m_Plane.GetPhysics();
		physics.SetAngularVelocity(vector.Zero);
		PFC_FlightModel model = PFC_FlightModel.Cast(m_Plane.FindComponent(PFC_FlightModel));
		vector velocity = ship[2] * m_fApproachSpeed - vector.Up * m_fApproachSink;
		if (model)
			velocity += model.GetWindWS();
		physics.SetVelocity(velocity);
		physics.SetActive(ActiveState.ACTIVE);
		m_fThrottle = m_fApproachThrottle;
		m_fPitch = m_fApproachTrim;
		Finish("manual", "You have control. Adelaide is straight ahead. Land along the clear port-side runway. F9 sets up another approach; F8 switches the camera.");
	}

	protected void FlyDeparture(float timeSlice)
	{
		InputManager input = GetGame().GetInputManager();
		if (Math.AbsFloat(input.GetActionValue("PFC_Pitch")) > 0.15 || Math.AbsFloat(input.GetActionValue("PFC_Roll")) > 0.15 || Math.AbsFloat(input.GetActionValue("PFC_Yaw")) > 0.15 || input.GetActionValue("PFC_ThrottleDown") > 0.5 || input.GetActionValue("PFC_WheelBrake") > 0.5)
		{
			Finish("manual", "Scripted takeoff cancelled. You have control.");
			return;
		}
		vector local = m_Ship.CoordToLocal(m_Plane.GetOrigin());
		vector transform[4];
		m_Plane.GetWorldTransform(transform);
		float speed = vector.Dot(m_Plane.GetPhysics().GetVelocity(), transform[2]);
		if (m_sStage == "takeoff" && speed >= m_fRotateSpeed)
			Stage("climb");
		float targetPitch;
		if (m_sStage == "climb")
			targetPitch = m_fClimbPitch;
		float pitch = Math.Asin(Math.Clamp(transform[2][1], -1, 1)) * Math.RAD2DEG;
		vector angular = m_Plane.VectorToLocal(m_Plane.GetPhysics().GetAngularVelocity()) * Math.RAD2DEG;
		float bank = Math.Atan2(transform[0][1], transform[1][1]) * Math.RAD2DEG;
		vector forward = m_Ship.VectorToLocal(transform[2]);
		float heading = Math.Atan2(forward[0], forward[2]) * Math.RAD2DEG;
		if (m_sStage == "climb")
			m_fPitchTrim = Math.Clamp(m_fPitchTrim + (targetPitch - pitch) * 0.005 * timeSlice, -0.4, 0.4);
		m_fPitch = Math.Clamp(m_fPitchTrim + (targetPitch - pitch) * 0.06 + angular[0] * 0.035, -0.6, 0.6);
		m_fRoll = Math.Clamp(bank * 0.06 + angular[2] * 0.035, -0.5, 0.5);
		if (OnDeck())
			m_fYaw = Math.Clamp(heading * 0.04 + (local[0] - m_vRunway[0]) * 0.06 + angular[1] * 0.025, -0.4, 0.4);
		else
			// This aircraft's nose-wheel scale reverses the pedal direction on the ground.
			m_fYaw = Math.Clamp(-heading * 0.04 - angular[1] * 0.025, -0.4, 0.4);
		m_fThrottle = 1;
		if (local[1] >= m_fDeckHeight + m_fHandoffHeight && local[2] > 130 && speed > m_fRotateSpeed)
			Finish("manual", "Takeoff complete. You have control. F9 sets up an approach behind Adelaide; F8 switches the camera.");
		else if (local[1] < m_fDeckHeight - 4 || Math.AbsFloat(bank) > 60)
			Finish("failed", "The departure left the safe flight envelope. You have control; restart the scenario to retry.");
	}

	bool Controls(out float pitch, out float roll, out float yaw, out float throttle)
	{
		if (!m_Player || m_sStage == "manual" || m_sStage == "failed")
			return false;
		pitch = m_fPitch;
		roll = m_fRoll;
		yaw = m_fYaw;
		throttle = m_fThrottle;
		return true;
	}

	static void ApplyGearControls(World world)
	{
		MS_CessnaDeckTestComponent scenario = s_Instance;
		if (!scenario || !scenario.m_Plane || scenario.GetOwner().GetWorld() != world || !scenario.m_Replication.IsOwner())
			return;
		float pitch, roll, yaw, throttle;
		if (!scenario.Controls(pitch, roll, yaw, throttle))
			return;
		// Once the pilot has control, the Cessna steers and brakes as it does everywhere. Until the
		// takeoff run this holds it; the parking brake held while waiting keeps the pilot brakes in step.
		VehicleWheeledSimulation wheels = scenario.m_Controller.GetSimulation();
		bool brake = scenario.m_sStage == "waiting" || scenario.m_sStage == "countdown";
		wheels.SetBreak(brake, brake);
		wheels.SetSteering(yaw * scenario.m_Flight.GetGroundSteerScale());
	}

	protected void Finish(string stage, string message)
	{
		m_Flight.MS_ReleaseDeckScript(m_fPitch, m_fThrottle);
		Stage(stage);
		Print(string.Format("MS_CESSNA_DECK event=handoff reason=%1", message), LogLevel.NORMAL);
		SCR_HintManagerComponent.ShowCustomHint(message, "Adelaide flight deck", 12);
	}

	protected void Stage(string stage)
	{
		m_sStage = stage;
		m_fStageAt = m_fElapsed;
		Print(string.Format("MS_CESSNA_DECK event=stage stage=%1 t=%2 local=%3 speed=%4", stage, m_fElapsed, m_Ship.CoordToLocal(m_Plane.GetOrigin()), m_Plane.GetPhysics().GetVelocity().Length()), LogLevel.NORMAL);
	}

	override void OnDelete(IEntity owner)
	{
		ReleaseCamera();
		if (s_Instance == this)
			s_Instance = null;
		super.OnDelete(owner);
	}
}

modded class CBM_FlightDeckComponent
{
	//! Replicated proxies lose authored names, so find the ship through its deck.
	static IEntity MS_FindShip(World world)
	{
		if (!s_aDecks)
			return null;
		foreach (CBM_FlightDeckComponent deck : s_aDecks)
		{
			if (deck && deck.GetOwner() && deck.GetOwner().GetWorld() == world)
				return deck.GetOwner();
		}
		return null;
	}
}

modded class FuelConsumptionSystem
{
	protected override void OnUpdatePoint(WorldUpdatePointArgs args)
	{
		super.OnUpdatePoint(args);
		if (args.GetPoint() == WorldSystemPoint.SimulatePhysics)
			MS_CessnaDeckTestComponent.ApplyGearControls(GetWorld());
	}
}

//! The script supplies yoke, pedals and throttle to the installed aircraft's own flight model.
//! Its existing RPC carries those inputs to the server; other Cessnas keep their normal input path.
modded class C172_FlightController
{
	protected bool m_bMSDeckScripted;

	override void PollInput(float timeSlice)
	{
		MS_CessnaDeckTestComponent scenario = MS_CessnaDeckTestComponent.ForPlane(GetOwner());
		float pitch, roll, yaw, throttle;
		m_bMSDeckScripted = scenario && (!m_RplComponent || m_RplComponent.IsOwner()) && scenario.Controls(pitch, roll, yaw, throttle);
		if (!m_bMSDeckScripted)
		{
			super.PollInput(timeSlice);
			return;
		}
		m_bLocalPilotActive = LocalIsPiloting();
		m_fPitchInput = pitch;
		m_fRollInput = roll;
		m_fYawInput = yaw;
		m_fThrottle = throttle;
		float now = System.GetTickCount();
		if (!Replication.IsServer() && m_RplComponent.Id().IsValid() && now - m_fLastInputSendMs >= m_fInputSendIntervalMs)
		{
			Rpc(RpcSrv_ReceiveInputs, pitch, roll, yaw, throttle);
			m_fLastInputSendMs = now;
		}
	}

	override float GetPitchInput()
	{
		if (m_bMSDeckScripted)
			return m_fPitchInput;
		return super.GetPitchInput();
	}

	void MS_ReleaseDeckScript(float pitch, float throttle)
	{
		m_bMSDeckScripted = false;
		m_fPitchInput = 0;
		m_fRollInput = 0;
		m_fYawInput = 0;
		SetThrottleLocal(throttle);
		if (m_TrimController)
			m_TrimController.MS_PrepareHandoff(pitch);
	}
}
