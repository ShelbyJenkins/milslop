//! Raw body-contact estimate, sampled after physics. Values are deliberately
//! unclamped: impact forces can exceed weight, and noisy samples can be negative.
//! Deck support is gated by a supporting contact with the bound surface.
//! The raw residual still combines simultaneous contacts with other objects.
class CBM_DeckLoadReading
{
	static const float CONTACT_SEPARATION = 0.05;
	IEntity Entity;
	VehicleBaseSimulation Simulation;
	vector Normal;
	vector Acceleration;
	vector AppliedForce;
	float Mass;
	float LoadN;
	float WeightN;
	float WeightFraction;
	IEntity LastDeckSurface;
	float LastDeckContactMs = -1;
	float DeckContactAgeMs = -1;
	vector DeckContactLocal;
	vector VehicleContactLocal;
	float DeckContactSeparation = -1;
	bool HasDeckContact;
	float DeckLoadN;
	float DeckWeightFraction;
	float SampleTimeMs;
	bool InArea;
	bool LocallySimulated;
	bool NativeGroundContact;
	bool Valid;
	protected vector m_BeforePhysicsVelocity;
	protected float m_PhysicsDt;
	protected bool m_HasPhysicsStart;

	//! Ordinary rigid bodies have no VehicleBaseSimulation acceleration getter.
	//! Capture after the scripted correction so it is excluded from acceleration.
	void PreparePhysicsStep(float dt)
	{
		if (Simulation || !Entity || !Entity.GetPhysics() || dt <= 0) return;
		m_BeforePhysicsVelocity = Entity.GetPhysics().GetVelocity();
		m_PhysicsDt = dt;
		m_HasPhysicsStart = true;
	}

	vector ReadAcceleration()
	{
		if (Simulation) return Simulation.GetAcceleration();
		return Acceleration;
	}

	static float BodyContactLoad(Physics body, VehicleBaseSimulation simulation, vector normal)
	{
		return vector.Dot(simulation.GetAcceleration() * body.GetMass() - body.GetTotalForce(), normal);
	}

	void Sample(vector normal, float nowMs)
	{
		Valid = false;
		LocallySimulated = false;
		HasDeckContact = false;
		DeckLoadN = 0;
		DeckWeightFraction = 0;
		DeckContactAgeMs = -1;
		DeckContactSeparation = -1;
		if (!InArea || !Entity || Entity.IsDeleted()) return;
		Physics body = Entity.GetPhysics();
		if (!body) return;
		RplComponent replication = RplComponent.Cast(Entity.FindComponent(RplComponent));
		if (replication) LocallySimulated = !replication.IsProxy() || replication.IsOwnerProxy();
		else LocallySimulated = !Replication.IsClient();
		if (!LocallySimulated) return;
		Normal = normal;
		Mass = body.GetMass();
		if (Simulation) Acceleration = Simulation.GetAcceleration();
		else
		{
			if (!m_HasPhysicsStart) return;
			Acceleration = (body.GetVelocity() - m_BeforePhysicsVelocity) / m_PhysicsDt;
			m_HasPhysicsStart = false;
		}
		AppliedForce = body.GetTotalForce();
		NativeGroundContact = Simulation && Simulation.HasAnyGroundContact();
		LoadN = vector.Dot(Acceleration * Mass - AppliedForce, normal);
		WeightN = -Mass * vector.Dot(Physics.VGravity, normal);
		WeightFraction = 0;
		if (WeightN > 0) WeightFraction = LoadN / WeightN;
		SampleTimeMs = nowMs;
		// Native wheel/skid support is already included in GetTotalForce; its
		// near-zero residual must not be presented as an unloaded vehicle.
		Valid = !NativeGroundContact && WeightN > 0;
		if (LastDeckContactMs >= 0) DeckContactAgeMs = nowMs - LastDeckContactMs;
		// Quiet resting contacts need not emit another callback. Retain the
		// known contact while its two local anchors remain within 5 cm, then
		// require a new supporting contact to establish it again.
		if (LastDeckSurface && !LastDeckSurface.IsDeleted())
		{
			DeckContactSeparation = vector.Distance(LastDeckSurface.CoordToParent(DeckContactLocal), Entity.CoordToParent(VehicleContactLocal));
			HasDeckContact = DeckContactSeparation <= CONTACT_SEPARATION;
		}
		if (!HasDeckContact) LastDeckSurface = null;
		if (Valid && HasDeckContact)
		{
			DeckLoadN = LoadN;
			DeckWeightFraction = WeightFraction;
		}
	}

	void Invalidate()
	{
		InArea = false;
		Valid = false;
		HasDeckContact = false;
		LastDeckSurface = null;
		LastDeckContactMs = -1;
		DeckContactAgeMs = -1;
		DeckContactSeparation = -1;
		DeckLoadN = 0;
		DeckWeightFraction = 0;
	}
}

//! Passive, deck-relative measurement area. Origin-in-box membership is checked
//! at 10 Hz; only its occupants are sampled each physics step. No trigger entity,
//! transform writes, body activation, forces, or vehicle-specific registrations.
class CBM_DeckVehicleArea
{
	protected IEntity m_Frame;
	protected IEntity m_Ship;
	protected vector m_Center;
	protected vector m_HalfExtents;
	protected ref CBM_DeckVehicleRegistry m_Registry;
	protected ref array<IEntity> m_FallbackVehicles = {};
	protected ref array<ref CBM_DeckLoadReading> m_Readings = {};
	protected float m_fNextMembershipMs;
	protected float m_fNextSearchMs;
	protected int m_iMembershipPasses;
	protected int m_iAreaSearches;

	void Bind(IEntity frame, IEntity ship, vector center, vector halfExtents)
	{
		Stop();
		m_Frame = frame;
		m_Ship = ship;
		m_Center = center;
		m_HalfExtents = halfExtents;
		m_fNextMembershipMs = 0;
		m_fNextSearchMs = 0;
		m_Registry = CBM_DeckVehicleRegistry.Acquire();
	}

	void Stop()
	{
		foreach (CBM_DeckLoadReading reading : m_Readings)
		{
			reading.Invalidate();
		}
		m_Readings.Clear();
		m_FallbackVehicles.Clear();
		if (m_Registry) CBM_DeckVehicleRegistry.Release(m_Registry);
		m_Registry = null;
		m_Frame = null;
		m_Ship = null;
	}

	void ~CBM_DeckVehicleArea() { Stop(); }
	int Count() { return m_Readings.Count(); }
	int GetMembershipPasses() { return m_iMembershipPasses; }
	int GetAreaSearches() { return m_iAreaSearches; }
	bool HasRegistry() { return m_Registry && m_Registry.IsBound(); }
	bool IsRegistered(IEntity vehicle) { return m_Registry && m_Registry.Contains(vehicle); }
	CBM_DeckLoadReading Get(int index) { return m_Readings[index]; }

	//! Explicitly include a non-vehicle test body without changing vehicle discovery.
	void TrackBody(IEntity entity)
	{
		if (!Contains(entity) || Find(entity)) return;
		Physics body = entity.GetPhysics();
		if (!body || !body.IsDynamic() || body.GetMass() <= 0) return;
		CBM_DeckLoadReading reading = new CBM_DeckLoadReading();
		reading.Entity = entity;
		reading.Simulation = VehicleBaseSimulation.Cast(entity.FindComponent(VehicleBaseSimulation));
		reading.InArea = true;
		m_Readings.Insert(reading);
	}

	void PreparePhysicsStep(float dt)
	{
		foreach (CBM_DeckLoadReading reading : m_Readings) reading.PreparePhysicsStep(dt);
	}

	CBM_DeckLoadReading Find(IEntity vehicle)
	{
		if (!vehicle) return null;
		foreach (CBM_DeckLoadReading reading : m_Readings)
		{
			if (reading.Entity == vehicle) return reading;
		}
		return null;
	}

	bool Contains(IEntity vehicle)
	{
		if (!m_Frame || !vehicle || vehicle.IsDeleted() || vehicle == m_Ship || vehicle == m_Frame) return false;
		return ContainsPoint(vehicle.GetOrigin());
	}

	protected bool ContainsPoint(vector position)
	{
		vector local = m_Frame.CoordToLocal(position) - m_Center;
		return Math.AbsFloat(local[0]) <= m_HalfExtents[0] && Math.AbsFloat(local[1]) <= m_HalfExtents[1] && Math.AbsFloat(local[2]) <= m_HalfExtents[2];
	}

	//! Forward the supporting surface's EOnContact here. Vehicle parts resolve
	//! to the discovered root; unrelated surfaces and side/underside hits fail.
	bool ObserveContact(IEntity surface, IEntity other, Contact contact)
	{
		if (!m_Frame || !surface || !other || !contact) return false;
		IEntity ancestor = surface;
		while (ancestor && ancestor != m_Frame) ancestor = ancestor.GetParent();
		if (!ancestor) return false;
		IEntity vehicle = CBM_DeckVehicleRegistry.ResolveVehicle(other);
		CBM_DeckLoadReading reading = Find(vehicle);
		if (!reading && other)
		{
			reading = Find(other.GetRootParent());
			if (reading) vehicle = reading.Entity;
		}
		if (!reading || !Contains(vehicle) || !ContainsPoint(contact.Position)) return false;
		Physics surfaceBody = surface.GetPhysics();
		vector towardVehicle = contact.Normal;
		if (contact.Physics1 == surfaceBody) towardVehicle = -towardVehicle;
		else if (contact.Physics2 != surfaceBody) return false;
		vector normal = m_Frame.GetTransformAxis(1);
		normal.Normalize();
		if (vector.Dot(towardVehicle, normal) < 0.5) return false;
		reading.LastDeckSurface = surface;
		reading.LastDeckContactMs = m_Frame.GetWorld().GetWorldTime();
		reading.DeckContactLocal = surface.CoordToLocal(contact.Position);
		reading.VehicleContactLocal = vehicle.CoordToLocal(contact.Position);
		return true;
	}

	//! Call from the owning surface's POSTSIMULATE event.
	void Sample()
	{
		if (!m_Frame || m_Frame.IsDeleted() || !m_Registry) { Stop(); return; }
		float nowMs = m_Frame.GetWorld().GetWorldTime();
		if (nowMs >= m_fNextMembershipMs)
		{
			m_fNextMembershipMs = nowMs + 100;
			RefreshMembership(nowMs);
		}
		vector normal = m_Frame.GetTransformAxis(1);
		normal.Normalize();
		for (int i = m_Readings.Count() - 1; i >= 0; i--)
		{
			CBM_DeckLoadReading reading = m_Readings[i];
			if (!Contains(reading.Entity))
			{
				reading.Invalidate();
				m_Readings.Remove(i);
				continue;
			}
			reading.Sample(normal, nowMs);
		}
	}

	protected void RefreshMembership(float nowMs)
	{
		m_iMembershipPasses++;
		m_Registry.TryBind();
		// The registry is not universal: a mod can omit the editable component.
		// Search only this moving box once a second to cover those vehicles too.
		if (nowMs >= m_fNextSearchMs)
		{
			m_fNextSearchMs = nowMs + 1000;
			m_FallbackVehicles.Clear();
			vector center = m_Frame.CoordToParent(m_Center);
			vector extent;
			for (int axis = 0; axis < 3; axis++)
			{
				vector direction = m_Frame.GetTransformAxis(axis) * m_HalfExtents[axis];
				extent += Vector(Math.AbsFloat(direction[0]), Math.AbsFloat(direction[1]), Math.AbsFloat(direction[2]));
			}
			m_Frame.GetWorld().QueryEntitiesByAABB(center - extent, center + extent, CollectFallback, null, EQueryEntitiesFlags.ALL);
			m_iAreaSearches++;
		}
		foreach (IEntity vehicle, bool ignored : m_Registry.GetVehicles()) AddOccupant(vehicle);
		foreach (IEntity fallback : m_FallbackVehicles) AddOccupant(fallback);
	}

	protected bool CollectFallback(IEntity entity)
	{
		IEntity vehicle = CBM_DeckVehicleRegistry.ResolveVehicle(entity);
		if (vehicle && !m_Registry.Contains(vehicle) && Contains(vehicle) && m_FallbackVehicles.Find(vehicle) == -1)
			m_FallbackVehicles.Insert(vehicle);
		return true;
	}

	protected void AddOccupant(IEntity vehicle)
	{
		if (!Contains(vehicle) || Find(vehicle)) return;
		VehicleBaseSimulation simulation = VehicleBaseSimulation.Cast(vehicle.FindComponent(VehicleBaseSimulation));
		if (!simulation || !vehicle.GetPhysics()) return;
		CBM_DeckLoadReading reading = new CBM_DeckLoadReading();
		reading.Entity = vehicle;
		reading.Simulation = simulation;
		reading.InArea = true;
		m_Readings.Insert(reading);
	}
}
