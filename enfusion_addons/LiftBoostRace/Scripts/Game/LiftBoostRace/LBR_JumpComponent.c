[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Two independently recharging jumps from ground or water.")]
class LBR_JumpComponentClass : ScriptComponentClass {}

class LBR_JumpComponent : ScriptComponent
{
	[Attribute("3.5", UIWidgets.EditBox, "Upward launch speed before the jump height limit. The first jump needs ground or water; the second may be airborne.\n[m/s]", "0 100 0.1")]
	protected float m_fJumpSpeed;

	[Attribute("0", UIWidgets.EditBox, "Height added by each jump. A water launch starts from the surface. Zero leaves the impulse uncapped.\n[m]", "0 10 0.1")]
	protected float m_fJumpHeight;

	[Attribute("3", UIWidgets.EditBox, "Each of the two jumps recharges independently this many seconds after use. Landing does not bypass the wait.\n[s]", "0.1 30 0.1")]
	protected float m_fJumpCooldown;

	protected int m_iPendingJumps;
	protected bool m_bJumpInFlight;
	protected float m_fJumpApexY;
	protected bool m_bHasSupportPoint;
	protected vector m_vSupportPointLS;
	protected IEntity m_SupportEntity;
	protected RplComponent m_RplComponent;
	protected VehicleWheeledSimulation m_Wheels;
	protected BuoyancyComponent m_Buoyancy;

	[RplProp()] protected WorldTimestamp m_ServerJumpReadyAt;
	[RplProp()] protected WorldTimestamp m_ServerSecondJumpReadyAt;
	protected WorldTimestamp m_PredictedJumpReadyAt;
	protected WorldTimestamp m_PredictedSecondJumpReadyAt;

	static LBR_JumpComponent FindForDriver(IEntity driver)
	{
		IEntity vehicle = SCR_PlayerController.LBR_GetDrivenVehicle(driver);
		if (!vehicle) return null;
		return LBR_JumpComponent.Cast(vehicle.FindComponent(LBR_JumpComponent));
	}

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode()) return;
		m_fJumpCooldown = Math.Max(0.1, m_fJumpCooldown);
		m_RplComponent = RplComponent.Cast(owner.FindComponent(RplComponent));
		m_Wheels = VehicleWheeledSimulation.Cast(owner.FindComponent(VehicleWheeledSimulation));
		m_Buoyancy = BuoyancyComponent.Cast(owner.FindComponent(BuoyancyComponent));
		SetEventMask(owner, EntityEvent.CONTACT);
	}

	protected bool CanSimulateJump()
	{
		return !Replication.IsClient() || !m_RplComponent || m_RplComponent.IsOwner();
	}

	void Jump()
	{
		IEntity owner = GetOwner();
		Physics body = owner.GetPhysics();
		if (!CanSimulateJump() || !body || !body.IsDynamic()) return;
		ChimeraWorld world = owner.GetWorld();
		WorldTimestamp now = world.GetServerTimestamp();
		bool firstReady = now.GreaterEqual(m_ServerJumpReadyAt) && now.GreaterEqual(m_PredictedJumpReadyAt);
		bool secondReady = now.GreaterEqual(m_ServerSecondJumpReadyAt) && now.GreaterEqual(m_PredictedSecondJumpReadyAt);
		if (!firstReady && !secondReady) return;
		if (firstReady && secondReady && !TouchesGroundOrWater()) return;

		WorldTimestamp ready = now.PlusSeconds(m_fJumpCooldown);
		if (Replication.IsClient())
		{
			if (firstReady) m_PredictedJumpReadyAt = ready;
			else m_PredictedSecondJumpReadyAt = ready;
		}
		else
		{
			if (firstReady) m_ServerJumpReadyAt = ready;
			else m_ServerSecondJumpReadyAt = ready;
			Replication.BumpMe();
		}
		m_iPendingJumps++;
		SetEventMask(owner, EntityEvent.SIMULATE);
		if (!body.IsActive()) body.SetActive(ActiveState.ACTIVE);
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

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		Physics body = owner.GetPhysics();
		if (CanSimulateJump() && body && body.IsDynamic())
		{
			LimitJumpHeight(owner);
			if (m_iPendingJumps > 0)
			{
				m_iPendingJumps--;
				float speed = m_fJumpSpeed;
				if (m_fJumpHeight > 0)
				{
					float launchY = owner.GetOrigin()[1];
					float waterY;
					if (m_bJumpInFlight)
						launchY = Math.Max(launchY, m_fJumpApexY);
					else if (m_Buoyancy && m_Buoyancy.IsInWater() && TryGetWaterSurfaceY(owner.GetWorld(), owner.GetOrigin(), waterY))
						launchY = waterY;
					m_fJumpApexY = launchY + m_fJumpHeight;
					speed = Math.Min(speed, GetJumpSpeedLimit(owner) - body.GetVelocity()[1]);
					m_bJumpInFlight = true;
				}
				body.ApplyImpulse(vector.Up * (speed * body.GetMass()));
			}
		}
		else
		{
			m_iPendingJumps = 0;
			m_bJumpInFlight = false;
		}
		if (!m_bJumpInFlight && m_iPendingJumps == 0) ClearEventMask(owner, EntityEvent.SIMULATE);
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
		if ((m_Buoyancy && m_Buoyancy.IsInWater()) || (m_Wheels && m_Wheels.HasAnyGroundContact()))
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

[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Forwards support contacts from an attached part to its vehicle's jump component.")]
class LBR_JumpContactComponentClass : ScriptComponentClass {}

class LBR_JumpContactComponent : ScriptComponent
{
	protected LBR_JumpComponent m_Jump;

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
			m_Jump = LBR_JumpComponent.Cast(vehicle.FindComponent(LBR_JumpComponent));
		if (m_Jump) m_Jump.RecordSupportContact(other, contact);
	}
}
