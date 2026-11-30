[ComponentEditorProps(category: "GameScripted/Jumping Duckmobile", description: "Boost that pushes the vehicle directly, with two jumps.")]
class DKM_JumpBoostComponentClass : ScriptComponentClass {}

// The server and the driver's machine, which owns the vehicle, both simulate the boost; the
// server's snapshots correct the driver's prediction.
class DKM_JumpBoostComponent : ScriptComponent
{
	[Attribute("3", UIWidgets.EditBox, "Maximum seconds of boost carried.", "0.1 60 0.1")]
	protected float m_fCapacity;

	[Attribute("10", UIWidgets.EditBox, "Seconds of idle time needed to refill an empty supply.", "1 600 1")]
	protected float m_fRechargeTime;

	[Attribute("4", UIWidgets.EditBox, "Forward acceleration while boost runs.\n[m/s2]", "0 50 0.1")]
	protected float m_fAcceleration;

	[Attribute("2", UIWidgets.EditBox, "Horizontal backward acceleration while boost runs.\n[m/s2]", "0 50 0.1")]
	protected float m_fReverseAcceleration;

	[Attribute("12", UIWidgets.EditBox, "Forward push angle above the horizontal.\n[deg]", "-45 45 1")]
	protected float m_fForwardPitch;

	[Attribute("4", UIWidgets.EditBox, "Multiplies boost acceleration in water.", "1 20 0.1")]
	protected float m_fWaterMultiplier;

	[Attribute("24", UIWidgets.EditBox, "Angle of the forward push above the horizontal while the vehicle is in water.\n[deg]", "-45 45 1")]
	protected float m_fWaterForwardPitch;

	[Attribute("3.5", UIWidgets.EditBox, "Upward launch speed before the jump height limit. The first jump needs ground or water; the second may be airborne.\n[m/s]", "0 100 0.1")]
	protected float m_fJumpSpeed;

	[Attribute("0", UIWidgets.EditBox, "Height added by each jump. A water launch starts from the surface. Zero leaves the impulse uncapped.\n[m]", "0 10 0.1")]
	protected float m_fJumpHeight;

	[Attribute("3", UIWidgets.EditBox, "Each of the two jumps recharges independently this many seconds after use. Landing does not bypass the wait.\n[s]", "0.1 30 0.1")]
	protected float m_fJumpCooldown;

	protected IEntity m_Driver;
	protected bool m_bHeld;
	protected int m_iDriveDirection;
	protected bool m_bManualGears;
	protected bool m_bRunning;
	protected float m_fSupply;
	protected bool m_bWaitingForRecharge;
	protected bool m_bWasOwner;
	protected bool m_bSeedJumps;
	protected float m_fSnapshotTime;
	protected int m_iPendingJumps;
	protected bool m_bHasSupportPoint;
	protected vector m_vSupportPointLS;
	protected IEntity m_SupportEntity;
	protected WorldTimestamp m_JumpReadyAt;
	protected WorldTimestamp m_SecondJumpReadyAt;
	protected bool m_bJumpInFlight;
	protected float m_fJumpApexY;
	[RplProp()] protected float m_fServerSupply;
	[RplProp()] protected bool m_bServerRunning;
	[RplProp()] protected WorldTimestamp m_SupplyTimestamp;
	[RplProp(onRplName: "OnBoostStateReplicated")] protected int m_iBoostStateRevision;
	[RplProp()] protected WorldTimestamp m_ServerJumpReadyAt;
	[RplProp()] protected WorldTimestamp m_ServerSecondJumpReadyAt;
	protected RplComponent m_RplComponent;
	protected CarControllerComponent m_Controller;
	protected BuoyancyComponent m_Buoyancy;

	// The boost of the vehicle whose controls a living character sits at.
	static DKM_JumpBoostComponent FindForDriver(IEntity entity)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(entity);
		if (!character || !character.GetCompartmentAccessComponent() || character.GetCharacterController().IsDead())
			return null;
		BaseCompartmentSlot seat = character.GetCompartmentAccessComponent().GetCompartment();
		if (!seat || seat.GetType() != ECompartmentType.PILOT)
			return null;
		return DKM_JumpBoostComponent.Cast(seat.GetVehicle().FindComponent(DKM_JumpBoostComponent));
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode())
			return;
		m_fCapacity = Math.Max(0.1, m_fCapacity);
		m_fRechargeTime = Math.Max(1, m_fRechargeTime);
		m_fJumpCooldown = Math.Max(0.1, m_fJumpCooldown);
		if (!Replication.IsClient()) m_fSupply = m_fCapacity;
		m_RplComponent = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Controller = CarControllerComponent.Cast(owner.FindComponent(CarControllerComponent));
		m_Buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		SetEventMask(owner, EntityEvent.FRAME | EntityEvent.SIMULATE | EntityEvent.CONTACT);
		PublishBoostState();
	}

	// SetHeld and Jump are called on the driver's machine and, through the driver's controller, on the server.
	void SetHeld(IEntity driver, bool held, int driveDirection = 0, bool manualGears = false)
	{
		if (held && FindForDriver(driver) != this)
			return;
		m_iDriveDirection = driveDirection;
		m_bManualGears = manualGears;
		if (driver == m_Driver && held == m_bHeld)
			return;
		m_Driver = driver;
		m_bHeld = held;
		m_bRunning = false;
		m_bWaitingForRecharge = held && m_fSupply <= 0;
		PublishBoostState();
	}

	void Jump(IEntity driver)
	{
		if (FindForDriver(driver) != this || !CanSimulateBoost()) return;
		Physics body = GetOwner().GetPhysics();
		if (!body || !body.IsDynamic()) return;
		ChimeraWorld world = GetOwner().GetWorld();
		WorldTimestamp now = world.GetServerTimestamp();
		bool firstReady = now.GreaterEqual(m_JumpReadyAt);
		bool secondReady = now.GreaterEqual(m_SecondJumpReadyAt);
		if (!firstReady && !secondReady) return;
		if (firstReady && secondReady && !TouchesGroundOrWater()) return;
		WorldTimestamp ready = now.PlusSeconds(m_fJumpCooldown);
		if (firstReady) m_JumpReadyAt = ready;
		else m_SecondJumpReadyAt = ready;
		m_iPendingJumps++;
		if (!body.IsActive()) body.SetActive(ActiveState.ACTIVE);
		PublishBoostState();
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		RecordSupportContact(other, contact);
	}

	void RecordSupportContact(IEntity support, Contact contact)
	{
		if (contact.Normal[1] <= 0.25) return;
		m_vSupportPointLS = GetOwner().CoordToLocal(contact.Position);
		m_SupportEntity = support;
		m_bHasSupportPoint = true;
	}

	float GetSupplyFraction()
	{
		return m_fSupply / m_fCapacity;
	}

	protected bool HasBoostRequest()
	{
		return m_bHeld && m_fSupply > 0 && !m_bWaitingForRecharge && m_Controller && !m_Controller.ArePilotControlsLocked();
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!CanSimulateBoost()) return;
		if (m_bHeld && FindForDriver(m_Driver) != this)
			SetHeld(m_Driver, false);
		if (!m_bRunning)
			m_fSupply = Math.Min(m_fSupply + timeSlice * m_fCapacity / m_fRechargeTime, m_fCapacity);
		if (m_fSupply >= m_fCapacity) m_bWaitingForRecharge = false;
		if (HasBoostRequest())
		{
			Physics body = owner.GetPhysics();
			PlayerController player = GetGame().GetPlayerController();
			if (player && player.GetControlledEntity() == m_Driver && m_iDriveDirection == 0 && body && !GetGame().GetMenuManager().IsAnyMenuOpen())
			{
				int direction = GetDriveDirection(body);
				if (direction != 0)
				{
					string action = "CarThrust";
					if (direction < 0 && BaseVehicleControllerComponent.GetDrivingAssistanceMode() == EVehicleDrivingAssistanceMode.FULL)
						action = "CarBrake";
					GetGame().GetInputManager().SetActionValue(action, 1);
				}
			}
			if (body && body.IsDynamic() && !body.IsActive()) body.SetActive(ActiveState.ACTIVE);
		}
		m_fSnapshotTime += timeSlice;
		if (m_fSnapshotTime >= 0.1)
		{
			m_fSnapshotTime = 0;
			PublishBoostState();
		}
	}

	protected bool CanSimulateBoost()
	{
		if (!Replication.IsClient()) return true;
		bool owns = !m_RplComponent || m_RplComponent.IsOwner();
		if (owns && !m_bWasOwner)
		{
			// Replace what this machine predicted before it owned the vehicle.
			m_bSeedJumps = true;
			m_bRunning = false;
			m_iPendingJumps = 0;
			OnBoostStateReplicated();
		}
		m_bWasOwner = owns;
		return owns;
	}

	protected void PublishBoostState()
	{
		if (Replication.IsClient()) return;
		bool jumpsChanged = !m_ServerJumpReadyAt.Equals(m_JumpReadyAt) || !m_ServerSecondJumpReadyAt.Equals(m_SecondJumpReadyAt);
		if (m_iBoostStateRevision > 0 && !jumpsChanged && m_fServerSupply == m_fSupply && m_bServerRunning == m_bRunning) return;
		m_fServerSupply = m_fSupply;
		m_bServerRunning = m_bRunning;
		m_ServerJumpReadyAt = m_JumpReadyAt;
		m_ServerSecondJumpReadyAt = m_SecondJumpReadyAt;
		ChimeraWorld world = GetOwner().GetWorld();
		m_SupplyTimestamp = world.GetServerTimestamp();
		m_iBoostStateRevision++;
		Replication.BumpMe();
	}

	protected void OnBoostStateReplicated()
	{
		if (!Replication.IsClient() || m_iBoostStateRevision == 0) return;
		ChimeraWorld world = GetOwner().GetWorld();
		float elapsed = Math.Max(0, world.GetServerTimestamp().DiffSeconds(m_SupplyTimestamp));
		float rate = m_fCapacity / m_fRechargeTime;
		if (m_bServerRunning) rate = -1;
		m_fSupply = Math.Clamp(m_fServerSupply + rate * elapsed, 0, m_fCapacity);
		if (m_bHeld && m_fSupply <= 0) m_bWaitingForRecharge = true;
		// Older snapshots cannot clear a cooldown already predicted locally.
		if (m_bSeedJumps || m_ServerJumpReadyAt.Greater(m_JumpReadyAt))
			m_JumpReadyAt = m_ServerJumpReadyAt;
		if (m_bSeedJumps || m_ServerSecondJumpReadyAt.Greater(m_SecondJumpReadyAt))
			m_SecondJumpReadyAt = m_ServerSecondJumpReadyAt;
		m_bSeedJumps = false;
	}

	// Spends charge while the boost runs and returns the seconds of this step it ran.
	protected float AdvanceBoost(float timeSlice, bool available)
	{
		bool wasRunning = m_bRunning;
		m_bRunning = available && HasBoostRequest() && FindForDriver(m_Driver) == this;
		float activeTime;
		if (m_bRunning)
		{
			activeTime = Math.Min(timeSlice, m_fSupply);
			m_fSupply = Math.Max(0, m_fSupply - activeTime);
			if (m_fSupply <= 0) m_bWaitingForRecharge = true;
		}
		if (wasRunning != m_bRunning) PublishBoostState();
		return activeTime;
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		if (!CanSimulateBoost()) return;
		LimitJumpHeight(owner);
		bool jump = m_iPendingJumps > 0;
		bool boostRequested = HasBoostRequest();
		if (!jump && !boostRequested && !m_bRunning) return;
		Physics physics = owner.GetPhysics();
		if (!physics || !physics.IsDynamic())
		{
			AdvanceBoost(timeSlice, false);
			return;
		}
		if (jump) m_iPendingJumps--;

		vector push;
		vector forward = owner.GetTransformAxis(2);
		forward[1] = 0;
		int direction;
		if (boostRequested) direction = GetDriveDirection(physics);
		bool reverse = direction < 0;
		float acceleration = m_fAcceleration;
		if (reverse) acceleration = m_fReverseAcceleration;
		float activeTime = AdvanceBoost(timeSlice, direction != 0 && forward.LengthSq() > 0.01 && acceleration > 0);
		if (!m_bRunning && !jump) return;
		if (m_bRunning)
		{
			forward.Normalize();
			float scale = activeTime;
			float pitch = m_fForwardPitch;
			if (m_Buoyancy && m_Buoyancy.IsInWater())
			{
				scale *= m_fWaterMultiplier;
				pitch = m_fWaterForwardPitch;
			}
			if (reverse)
			{
				push = forward * (-m_fReverseAcceleration * scale);
			}
			else
			{
				pitch *= Math.DEG2RAD;
				push = (forward * Math.Cos(pitch) + vector.Up * Math.Sin(pitch)) * (m_fAcceleration * scale);
			}
		}
		if (jump)
		{
			push[1] = push[1] + m_fJumpSpeed;
			if (m_fJumpHeight > 0)
			{
				float launchY = owner.GetOrigin()[1];
				float waterY;
				if (m_bJumpInFlight)
					launchY = Math.Max(launchY, m_fJumpApexY);
				else if (m_Buoyancy && m_Buoyancy.IsInWater() && TryGetWaterSurfaceY(owner.GetWorld(), owner.GetOrigin(), waterY))
					launchY = waterY;
				m_fJumpApexY = launchY + m_fJumpHeight;
				push[1] = Math.Min(push[1], GetJumpSpeedLimit(owner) - physics.GetVelocity()[1]);
				m_bJumpInFlight = true;
			}
		}
		if (!physics.IsActive())
			physics.SetActive(ActiveState.ACTIVE);
		physics.ApplyImpulse(push * physics.GetMass());
	}

	protected int GetDriveDirection(Physics physics)
	{
		if (m_bManualGears)
		{
			if (!m_Controller) return 0;
			int gear = m_Controller.GetCurrentGear();
			if (gear == EVehicleGearboxGear.NEUTRAL || gear < EVehicleGearboxGear.REVERSE) return 0;
			if (gear == EVehicleGearboxGear.REVERSE) return -1;
			return 1;
		}
		if (m_iDriveDirection != 0) return m_iDriveDirection;
		if (vector.Dot(physics.GetVelocity(), GetOwner().GetTransformAxis(2)) < -0.1) return -1;
		return 1;
	}

	protected void LimitJumpHeight(IEntity owner)
	{
		if (!m_bJumpInFlight || !owner.GetPhysics()) return;
		Physics physics = owner.GetPhysics();
		vector velocity = physics.GetVelocity();
		if (velocity[1] <= 0)
		{
			m_bJumpInFlight = false;
			return;
		}
		float maximumSpeed = GetJumpSpeedLimit(owner);
		if (velocity[1] <= maximumSpeed) return;
		velocity[1] = maximumSpeed;
		physics.SetVelocity(velocity);
	}

	protected float GetJumpSpeedLimit(IEntity owner)
	{
		float remaining = Math.Max(0, m_fJumpApexY - owner.GetOrigin()[1]);
		return Math.Sqrt(-2 * Physics.VGravity[1] * remaining);
	}

	protected bool TouchesGroundOrWater()
	{
		if ((m_Buoyancy && m_Buoyancy.IsInWater()) || (m_Controller && m_Controller.GetSimulation().HasAnyGroundContact()))
			return true;
		if (!m_bHasSupportPoint) return false;

		// Sleeping bodies stop reporting contacts. Recheck the support point when a jump is requested.
		IEntity owner = GetOwner();
		vector point = owner.CoordToParent(m_vSupportPointLS);
		TraceSphere trace = new TraceSphere();
		trace.Radius = 0.08;
		trace.Start = point + vector.Up * 0.12;
		trace.End = point - vector.Up * 0.12;
		trace.Flags = TraceFlags.WORLD;
		if (m_SupportEntity)
		{
			trace.Flags |= TraceFlags.ENTS;
			trace.Include = m_SupportEntity;
		}
		return owner.GetWorld().TraceMove(trace, null) < 1 && trace.TraceNorm[1] > 0;
	}

	protected static bool TryGetWaterSurfaceY(BaseWorld world, vector position, out float surfaceY)
	{
		float terrainY = world.GetSurfaceY(position[0], position[2]);
		vector surface;
		EWaterSurfaceType waterType;
		vector waterTransform[4];
		vector waterExtents;
		if (!ChimeraWorldUtils.TryGetWaterSurface(world, position, surface, waterType, waterTransform, waterExtents)
			&& !ChimeraWorldUtils.TryGetWaterSurface(world, Vector(position[0], terrainY, position[2]), surface, waterType, waterTransform, waterExtents))
			return false;
		surfaceY = surface[1];
		if (waterType == EWaterSurfaceType.WST_OCEAN)
			surfaceY = world.GetOceanHeight(position[0], position[2]);
		return surfaceY > terrainY;
	}
}

[ComponentEditorProps(category: "GameScripted/Jumping Duckmobile")]
class DKM_JumpShellContactComponentClass : ScriptComponentClass {}

class DKM_JumpShellContactComponent : ScriptComponent
{
	protected DKM_JumpBoostComponent m_Jump;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode())
			SetEventMask(owner, EntityEvent.CONTACT);
	}

	override void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		IEntity vehicle = owner.GetParent();
		if (!vehicle) return;
		if (!m_Jump || m_Jump.GetOwner() != vehicle)
			m_Jump = DKM_JumpBoostComponent.Cast(vehicle.FindComponent(DKM_JumpBoostComponent));
		if (m_Jump) m_Jump.RecordSupportContact(other, contact);
	}
}
