// Live-engine reproduction only. Inert unless BOTH this authored anchor and
// the explicit -llgRopeDriveTest process flag are present. No player modding.
[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "Opt-in local-client native driving/seat-cycle reproduction. Requires -llgRopeDriveTest; never enable in ordinary multiplayer.")]
class LLG_RopeDriveTestComponentClass : ScriptComponentClass {}

class LLG_RopeDriveTestComponent : ScriptComponent
{
	protected bool m_Active;
	protected bool m_NoRopeForce;
	protected bool m_InputOwned;
	protected LLG_MooringComponent m_Line;
	protected IEntity m_Target;
	protected CarControllerComponent m_Car;
	protected VehicleWheeledSimulation m_Simulation;
	protected ChimeraCharacter m_Driver;
	protected CompartmentAccessComponent m_Access;
	protected int m_Stage;
	protected int m_Cycle;
	protected float m_Age;
	protected float m_StageAge;
	protected float m_LogAge;
	protected float m_RetryAge;
	protected bool m_WasDriven;
	protected bool m_WasLoaded;
	protected bool m_CycleDriven;
	protected bool m_CycleLoaded;
	protected bool m_HandoffThisCycle;
	protected int m_HandoffCount;
	protected bool m_SawServerOwnerOutside;
	protected bool m_HasSample;
	protected vector m_PreviousCenter;
	protected vector m_PreviousVelocity;
	protected float m_PreviousTime;
	protected float m_PeakResidual;
	protected float m_PeakSpeed;
	protected int m_Corrections;

	override void OnPostInit(IEntity owner)
	{
		SetEventMask(owner, EntityEvent.INIT | EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}
	override void EOnInit(IEntity owner)
	{
		m_Active = !SCR_Global.IsEditMode() && System.IsCLIParam("llgRopeDriveTest") && owner.GetName() == "LLG_RopeJeepTether";
		if (!m_Active)
			return;
		m_Line = LLG_MooringComponent.Cast(owner.FindComponent(LLG_MooringComponent));
		m_NoRopeForce = System.IsCLIParam("llgRopeNoForce");
		PrintFormat("[LLG-DRIVE-TEST] ARMED client=%1 native-inputs=1 native-ownership=1 initial-seat-teleport-only=1", Replication.IsClient());
		PrintFormat("[LLG-DRIVE-CONTROL] client=%1 noRopeForce=%2", Replication.IsClient(), m_NoRopeForce);
	}
	protected void Inputs(float throttle, float brake)
	{
		if (!Replication.IsClient())
			return;
		InputManager input = GetGame().GetInputManager();
		input.SetActionValue("CarThrust", throttle);
		input.SetActionValue("CarBrake", brake);
		input.SetActionValue("CarSteering", 0);
		input.SetActionValue("CarHandBrake", 0);
		m_InputOwned = true;
	}
	protected void ReleaseInputs()
	{
		if (!m_InputOwned || !Replication.IsClient())
			return;
		Inputs(0, 0);
		m_InputOwned = false;
	}
	protected void Stage(int value, string reason)
	{
		m_Stage = value;
		m_StageAge = 0;
		m_RetryAge = 0;
		if (value == 2)
		{
			m_CycleDriven = false;
			m_CycleLoaded = false;
		}
		if (value == 6)
			m_HandoffThisCycle = false;
		PrintFormat("[LLG-DRIVE-STAGE] stage=%1 cycle=%2 reason=%3", value, m_Cycle, reason);
	}
	protected void Finish(string result)
	{
		ReleaseInputs();
		PrintFormat("[LLG-DRIVE-RESULT] %1 cycle=%2 moved=%3 loaded=%4 outsideNonOwner=%5 peakResidual=%6 peakSpeed=%7 corrections=%8 handoffs=%9", result, m_Cycle, m_WasDriven, m_WasLoaded, m_SawServerOwnerOutside, m_PeakResidual, m_PeakSpeed, m_Corrections, m_HandoffCount);
		m_Stage = -1;
	}
	protected bool DriverSeated()
	{
		return m_Car.GetPilotCompartmentSlot() && m_Car.GetPilotCompartmentSlot().GetOccupant() == m_Driver && m_Access.IsInCompartment();
	}
	protected bool HasMotionFailure()
	{
		return m_WasDriven && (m_WasLoaded || m_NoRopeForce) && m_Corrections >= 3 && m_PeakResidual > 0.5;
	}
	protected bool RequestEntry(bool initial)
	{
		BaseCompartmentSlot slot = m_Car.GetPilotCompartmentSlot();
		if (!slot || slot.GetOccupant())
			return false;
		int door = slot.PickDoorIndexForPoint(m_Driver.GetOrigin());
		// Initial fixture setup only: put the diagnostic client's fresh character
		// in the seat. Subsequent entry/exit uses the native animated door path.
		bool accepted = m_Access.GetInVehicle(m_Target, slot, initial, door, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
		PrintFormat("[LLG-DRIVE-ENTRY] initial=%1 accepted=%2 door=%3", initial, accepted, door);
		return accepted;
	}
	protected void AuditCourse()
	{
		IEntity runout = GetOwner().GetWorld().FindEntityByName("LLG_RopeDriveRunout");
		if (runout)
		{
			vector mins, maxs;
			runout.GetWorldBounds(mins, maxs);
			PrintFormat("[LLG-DRIVE-COURSE] client=%1 origin=%2 mins=%3 maxs=%4 physics=%5", Replication.IsClient(), runout.GetOrigin(), mins, maxs, runout.GetPhysics() != null);
		}
		for (int x = 200; x <= 800; x += 50)
		{
			TraceParam trace = new TraceParam();
			trace.Start = Vector(x, 5, 150);
			trace.End = Vector(x, -5, 150);
			trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
			trace.TargetLayers = 0xffffffff;
			float fraction = GetOwner().GetWorld().TraceMove(trace, null);
			PrintFormat("[LLG-DRIVE-GROUND] x=%1 fraction=%2 hit=%3 height=%4", x, fraction, trace.TraceEnt, 5 - 10 * fraction);
		}
	}
	protected void Sample(float dt)
	{
		Physics physics = m_Target.GetPhysics();
		if (!physics)
			return;
		vector center = m_Target.CoordToParent(physics.GetCenterOfMass());
		vector velocity = physics.GetVelocity();
		float now = GetOwner().GetWorld().GetWorldTime() * 0.001;
		float elapsed = now - m_PreviousTime;
		if (m_HasSample && elapsed > 0 && elapsed < 0.25)
		{
			float residual = (center - m_PreviousCenter - (velocity + m_PreviousVelocity) * (0.5 * elapsed)).Length();
			m_PeakResidual = Math.Max(m_PeakResidual, residual);
			if (residual > 0.25)
			{
				m_Corrections++;
				if (m_Corrections <= 30)
					PrintFormat("[LLG-DRIVE-JUMP] client=%1 stage=%2 cycle=%3 dt=%4 residual=%5 from=%6 to=%7 velocity=%8", Replication.IsClient(), m_Stage, m_Cycle, elapsed, residual, m_PreviousCenter, center, velocity);
			}
		}
		m_HasSample = true;
		m_PreviousCenter = center;
		m_PreviousVelocity = velocity;
		m_PreviousTime = now;
		m_PeakSpeed = Math.Max(m_PeakSpeed, velocity.Length());
		m_LogAge += dt;
		if (m_LogAge < 0.25)
			return;
		m_LogAge = 0;
		RplComponent rpl = RplComponent.Cast(m_Target.FindComponent(RplComponent));
		ChimeraCharacter occupant;
		if (m_Car.GetPilotCompartmentSlot())
			occupant = ChimeraCharacter.Cast(m_Car.GetPilotCompartmentSlot().GetOccupant());
		int life = -1;
		if (occupant && occupant.GetCharacterController())
			life = occupant.GetCharacterController().GetLifeState();
		PrintFormat("[LLG-DRIVE-MOTION] client=%1 stage=%2 cycle=%3 center=%4 velocity=%5 ownerHere=%6 peer=%7 seated=%8 life=%9", Replication.IsClient(), m_Stage, m_Cycle, center, velocity, rpl.IsOwner(), Replication.FindOwner(rpl.Id()), occupant != null, life);
		PrintFormat("[LLG-DRIVE-LOAD] client=%1 throttle=%2 brake=%3 gear=%4 rpm=%5 engine=%6 handbrake=%7 demand=%8 applied=%9", Replication.IsClient(), m_Simulation.GetThrottle(), m_Simulation.GetBrake(), m_Simulation.GetGear(), m_Simulation.EngineGetRPM(), m_Car.IsEngineOn(), m_Car.GetPersistentHandBrake(), m_Line.GetDemandedLoad(), m_Line.GetAppliedLoad());
	}
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		float dt = timeSlice;
		if (!m_Active || !m_Line)
			return;
		m_Age += dt;
		m_StageAge += dt;
		m_RetryAge += dt;
		if (!m_Target)
		{
			m_Target = m_Line.GetTarget();
			if (!m_Target)
				return;
			m_Car = CarControllerComponent.Cast(m_Target.FindComponent(CarControllerComponent));
			m_Simulation = VehicleWheeledSimulation.Cast(m_Target.FindComponent(VehicleWheeledSimulation));
			// Test-only instance extension. Production projects have no dependency
			// on this harness, its command-line flags or its force-off policy.
			LLG_MooringBodyComponent mooringBody = LLG_MooringBodyComponent.Cast(m_Target.FindComponent(LLG_MooringBodyComponent));
			if (!mooringBody)
			{
				Finish("INCONCLUSIVE native-step mooring handler missing");
				return;
			}
			mooringBody.SetSimulationExtension(new LLG_MooringStepAudit());
		}
		if (!m_Car || !m_Simulation || m_Target.IsDeleted())
			return;
		Sample(dt);
		// Server is strictly an observer. It never injects controls or GiveExt.
		if (!Replication.IsClient() || m_Stage < 0)
			return;
		if (m_Age > 180)
		{
			Finish("INCONCLUSIVE timeout");
			return;
		}
		if (!m_Driver)
		{
			if (m_Age < 10)
				return;
			m_Driver = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
			if (!m_Driver)
				return;
			m_Access = m_Driver.GetCompartmentAccessComponent();
		}
		if (!m_Access || SCR_PlayerController.GetLocalControlledEntity() != m_Driver)
		{
			Finish("INCONCLUSIVE local character changed");
			return;
		}
		if (m_Driver.GetCharacterController().GetLifeState() != ECharacterLifeState.ALIVE)
		{
			Finish("FAIL driver not alive");
			return;
		}
		if (m_Target.GetOrigin()[1] < -1)
		{
			Finish("INCONCLUSIVE vehicle left diagnostic driving surface");
			return;
		}
		RplComponent rpl = RplComponent.Cast(m_Target.FindComponent(RplComponent));
		bool seated = DriverSeated();
		float speed = m_Target.GetPhysics().GetVelocity().Length();
		float extension = vector.Distance(m_Line.GetEndpoint(), owner.GetOrigin()) - m_Line.GetRestLength();
		if (m_Stage >= 2 && m_Stage <= 4 && !seated)
		{
			Finish("FAIL unexpected driver departure");
			return;
		}
		if (m_Stage == 0)
		{
			AuditCourse();
			m_Cycle = 1;
			RequestEntry(true);
			Stage(1, "initial seat setup requested");
		}
		else if (m_Stage == 1 || m_Stage == 7)
		{
			if (seated && !m_Access.IsGettingIn() && rpl.IsOwner())
			{
				m_Car.SetPersistentHandBrake(true);
				m_Car.TryStartEngine();
				Stage(2, "native driver ownership acquired");
			}
			else if (m_StageAge > 15)
				Finish("INCONCLUSIVE entry or native owner timeout");
		}
		else if (m_Stage == 2)
		{
			// CarBrake doubles as reverse throttle at rest. Hold the native
			// parking brake instead. Forward pedal input lets the native car
			// controller start/select drive, without writing simulation gears.
			Inputs(0.2, 0);
			if (m_Car.IsEngineOn() && m_StageAge > 2 && m_Simulation.GetGear() >= 2)
			{
				m_Car.SetPersistentHandBrake(false);
				Stage(3, "engine running and forward gear confirmed");
			}
			else if (!m_Car.IsEngineOn() && m_RetryAge > 3)
			{
				m_RetryAge = 0;
				m_Car.TryStartEngine();
			}
			if (m_StageAge > 15)
				Finish("INCONCLUSIVE engine start or forward gear timeout");
		}
		else if (m_Stage == 3)
		{
			Inputs(Math.Clamp(m_StageAge / 2, 0, 1), 0);
			if (speed > 1 && m_Simulation.GetThrottle() > 0.1)
			{
				m_WasDriven = true;
				m_CycleDriven = true;
			}
			if (extension > 0.3 && m_Line.GetAppliedLoad() > 500)
			{
				m_WasLoaded = true;
				m_CycleLoaded = true;
			}
			if (m_StageAge > 12)
			{
				if (!m_CycleDriven || (!m_CycleLoaded && !m_NoRopeForce))
				{
					// A later incomplete cycle cannot erase a motion failure
					// already observed during a qualified loaded drive.
					if (HasMotionFailure())
						Finish("FAIL repeated client motion discontinuities; later drive cycle incomplete");
					else
						Finish("INCONCLUSIVE native drive or rope load absent");
				}
				else
					Stage(4, "brake under load before animated exit");
			}
		}
		else if (m_Stage == 4)
		{
			Inputs(0, 0);
			m_Car.SetPersistentHandBrake(true);
			if (speed < 1 && m_StageAge > 0.5)
			{
				if (extension < 0.3 && !m_NoRopeForce)
				{
					Finish("INCONCLUSIVE rope no longer loaded at exit");
					return;
				}
				m_Car.SetPersistentHandBrake(true);
				BaseCompartmentSlot slot = m_Access.GetCompartment();
				int door = slot.PickDoorIndexForPoint(m_Driver.GetOrigin());
				bool accepted = m_Access.GetOutVehicle(EGetOutType.ANIMATED, door, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
				PrintFormat("[LLG-DRIVE-EXIT] accepted=%1 extension=%2 speed=%3 door=%4", accepted, extension, speed, door);
				ReleaseInputs();
				Stage(5, "native animated exit requested");
			}
			else if (m_StageAge > 12)
				Finish("INCONCLUSIVE vehicle did not stop for normal exit");
		}
		else if (m_Stage == 5)
		{
			if (!seated && !m_Access.IsGettingOut())
				Stage(6, "driver outside; observe native ownership");
			else if (m_StageAge > 15)
				Finish("INCONCLUSIVE animated exit timeout");
		}
		else if (m_Stage == 6)
		{
			if (!rpl.IsOwner() && !m_HandoffThisCycle)
			{
				m_SawServerOwnerOutside = true;
				m_HandoffThisCycle = true;
				m_HandoffCount++;
			}
			if (m_StageAge > 10)
			{
				if (!m_HandoffThisCycle)
					Finish("INCONCLUSIVE native ownership did not leave client");
				else if (m_Cycle >= 3 && HasMotionFailure())
					Finish("FAIL repeated client motion discontinuities");
				else if (m_Cycle >= 3)
					Finish("COMPLETED inspect motion and ownership logs; not attended acceptance");
				else
				{
					m_Cycle++;
					RequestEntry(false);
					Stage(7, "animated re-entry requested");
				}
			}
		}
	}
	override void OnDelete(IEntity owner)
	{
		ReleaseInputs();
		super.OnDelete(owner);
	}
}
