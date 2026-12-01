[ComponentEditorProps(category: "GameScripted/Lift, Boost, Race", description: "Ground or water takeoff with one airborne follow-up.")]
class LBR_JumpComponentClass : ScriptComponentClass {}

class LBR_JumpComponent : ScriptComponent
{
	[Attribute("3.5", UIWidgets.EditBox, "Upward speed added per jump before the height limit.\n[m/s]", "0 100 0.1")]
	protected float m_fJumpSpeed;

	[Attribute("0", UIWidgets.EditBox, "Height added by each jump. A water launch starts from the surface. Zero leaves the impulse uncapped.\n[m]", "0 10 0.1")]
	protected float m_fJumpHeight;

	[Attribute("3", UIWidgets.EditBox, "Recharge time per jump.\n[s]", "0.1 30 0.1")]
	protected float m_fJumpCooldown;

	protected int m_iPendingJumps;
	protected bool m_bLimitingAscent;
	protected bool m_bAirJumpAvailable;
	protected float m_fJumpApexY;
	protected bool m_bHasSupportPoint;
	protected vector m_vSupportPointLS;
	protected IEntity m_SupportEntity;
	protected RplComponent m_RplComponent;
	protected VehicleWheeledSimulation m_Wheels;
	protected BuoyancyComponent m_Buoyancy;

	protected WorldTimestamp m_TakeoffReadyAt;
	protected WorldTimestamp m_FollowupReadyAt;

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
		if (!m_RplComponent || !m_RplComponent.IsProxy())
			SetEventMask(owner, EntityEvent.CONTACT);
	}

	void Jump()
	{
		if (m_RplComponent && m_RplComponent.IsProxy()) return;
		IEntity owner = GetOwner();
		Physics body = owner.GetPhysics();
		BaseVehicleControllerComponent controller = BaseVehicleControllerComponent.Cast(owner.FindComponent(BaseVehicleControllerComponent));
		if (!body || !body.IsDynamic() || (controller && controller.ArePilotControlsLocked())) return;
		ChimeraWorld world = owner.GetWorld();
		WorldTimestamp now = world.GetServerTimestamp();
		if (now.Less(m_TakeoffReadyAt) && now.Less(m_FollowupReadyAt)) return;
		bool supported = TouchesGroundOrWater();
		WorldTimestamp ready = now.PlusSeconds(m_fJumpCooldown);
		if (supported && now.GreaterEqual(m_TakeoffReadyAt))
		{
			m_TakeoffReadyAt = ready;
			m_bAirJumpAvailable = true;
		}
		else if ((supported || m_bAirJumpAvailable) && now.GreaterEqual(m_FollowupReadyAt))
		{
			m_FollowupReadyAt = ready;
			m_bAirJumpAvailable = false;
		}
		else
			return;

		float apexY;
		if (m_fJumpHeight > 0)
		{
			vector position = owner.GetOrigin();
			float launchY = position[1];
			float waterY;
			if (m_iPendingJumps > 0 || (m_bLimitingAscent && body.GetVelocity()[1] > 0))
				launchY = Math.Max(launchY, m_fJumpApexY);
			else if (m_Buoyancy && m_Buoyancy.IsInWater() && TryGetWaterSurfaceY(world, position, waterY))
				launchY = waterY;
			apexY = launchY + m_fJumpHeight;
		}
		QueueJump(apexY);
		if (m_RplComponent && !m_RplComponent.IsOwner()) Rpc(QueueJump, apexY);
	}

	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void QueueJump(float apexY)
	{
		IEntity owner = GetOwner();
		Physics body = owner.GetPhysics();
		if (!body || !body.IsDynamic()) return;
		m_fJumpApexY = apexY;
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
		IEntity owner = GetOwner();
		m_vSupportPointLS = owner.CoordToLocal(contact.Position);
		m_SupportEntity = support;
		m_bHasSupportPoint = true;
		if (m_bAirJumpAvailable && m_iPendingJumps == 0 && owner.GetPhysics().GetVelocity()[1] <= 0)
			m_bAirJumpAvailable = false;
	}

	override void EOnSimulate(IEntity owner, float timeSlice)
	{
		Physics body = owner.GetPhysics();
		if ((!m_RplComponent || !m_RplComponent.IsProxy() || m_RplComponent.IsOwner()) && body && body.IsDynamic())
		{
			LimitJumpHeight(owner, body);
			if (m_iPendingJumps > 0)
			{
				m_iPendingJumps--;
				float speed = m_fJumpSpeed;
				if (m_fJumpHeight > 0)
				{
					speed = Math.Min(speed, GetJumpSpeedLimit(owner) - body.GetVelocity()[1]);
					m_bLimitingAscent = true;
				}
				body.ApplyImpulse(vector.Up * (speed * body.GetMass()));
			}
			else if (m_bAirJumpAvailable && body.GetVelocity()[1] <= 0 && HasWheelOrWaterContact())
				m_bAirJumpAvailable = false;
		}
		else
		{
			m_iPendingJumps = 0;
			m_bLimitingAscent = false;
			m_bAirJumpAvailable = false;
		}
		if (!m_bAirJumpAvailable && !m_bLimitingAscent && m_iPendingJumps == 0) ClearEventMask(owner, EntityEvent.SIMULATE);
	}

	protected void LimitJumpHeight(IEntity owner, Physics physics)
	{
		if (!m_bLimitingAscent) return;
		vector velocity = physics.GetVelocity();
		if (velocity[1] <= 0)
		{
			m_bLimitingAscent = false;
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

	protected bool HasWheelOrWaterContact()
	{
		return (m_Buoyancy && m_Buoyancy.IsInWater()) || (m_Wheels && m_Wheels.HasAnyGroundContact());
	}

	protected bool TouchesGroundOrWater()
	{
		if (HasWheelOrWaterContact()) return true;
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
