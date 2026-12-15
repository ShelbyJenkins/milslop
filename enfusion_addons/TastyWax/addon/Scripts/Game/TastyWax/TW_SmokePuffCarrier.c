// Motion, launch rate and lifetime of physics puffs. These are set on the
// emitter component, never read from a member PTC, so every emitter of the
// member keeps its native Particle Editor meaning on the puff. Each field
// suffixed Random adds a uniform amount between zero and its value, sampled
// once per puff.
class TW_SmokePuffFlight
{
	bool RandomHuePerPuff;
	// Puffs launched per second by each member slot while emission is requested.
	float PuffsPerSecond;
	float PuffsPerSecondRandom;
	// Metres per second along the launch direction.
	float LaunchSpeed;
	float LaunchSpeedRandom;
	// Yaw, pitch and roll in degrees. Each axis turns the launch direction by a
	// random amount up to plus or minus its value.
	vector LaunchConeAngles;
	// Full extents in metres of the source-local box a puff starts in.
	vector SpawnBoxSize;
	// Multiplier on world gravity; negative values rise.
	float GravityScale;
	float GravityScaleRandom;
	// Exponential velocity decay rate per second.
	float AirResistance;
	float AirResistanceRandom;
	// Seconds a puff emits. Its particles then finish their own lifetime
	// before the puff is removed.
	float Lifetime;
	float LifetimeRandom;
}

// A client-local moving origin for one smoke puff. Sweeps query scenery and
// particle-containment geometry without adding a body that can push gameplay objects.
//
// The puff plays every emitter of its swatch. LocalTransform 1 emitters ride
// with the puff; LocalTransform 0 emitters leave their particles in world space
// as it flies, which draws a trail. The puff keeps its up axis, every emitter's
// launch axis, on its heading, and world-space emitters birth their particles
// at the puff's speed so a trail streams behind it like a comet's tail.
class TW_SmokePuffCarrierClass : GenericEntityClass {}

class TW_SmokePuffCarrier : GenericEntity
{
	protected ParticleEffectEntity m_Visual;
	protected ref TraceSphere m_Trace = new TraceSphere();
	protected ref TraceParam m_SurfaceTrace = new TraceParam();
	protected vector m_Velocity;
	protected vector m_Gravity;
	protected vector m_Start;
	protected float m_Drag;
	protected float m_Age;
	protected float m_Lifetime;
	protected bool m_EmissionStopped;
	protected float m_Bounce;
	protected bool m_CollisionsEnabled;
	protected float m_MaxDisplacement;
	protected int m_Slot;
	protected int m_ColorIndex;
	// First emitter of this color's copy inside the generated effect.
	protected int m_EmitterOffset;
	protected int m_Contacts;
	protected IEntity m_LastContact;
	protected vector m_LastContactNormal;
	protected string m_LastCollider;
	// Emitters compiled with LocalTransform 0 and their authored Velocity.
	protected ref array<int> m_aWorldSpaceEmitters = {};
	protected ref array<float> m_aWorldSpaceVelocities = {};
	// Longest life of a particle that rides with the puff; the light fades over it.
	protected float m_AttachedParticleLifetime;
	protected float m_StopAge;
	protected LightEntity m_Light;
	protected vector m_LightColor;
	protected float m_LightLV;

	bool Initialize(ResourceName resource, TW_SmokeProfileSnapshot profile,
		array<ref TW_SmokeEmitterOverride> overrides, int slot, int colorIndex,
		notnull TW_SmokePuffFlight flight, float radius, float bounce,
		bool collisionsEnabled, vector emissionAngles)
	{
		m_Slot = slot;
		m_ColorIndex = colorIndex;
		m_Bounce = Math.Clamp(bounce, 0.0, 1.0);
		m_CollisionsEnabled = collisionsEnabled;
		m_Trace.Radius = Math.Max(radius, 0.01);
		m_Trace.Flags = TraceFlags.WORLD | TraceFlags.ENTS;
		m_Trace.TargetLayers = EPhysicsLayerDefs.Static | EPhysicsLayerDefs.Foliage;
		m_Trace.Exclude = this;
		m_SurfaceTrace.Flags = m_Trace.Flags;
		m_SurfaceTrace.TargetLayers = m_Trace.TargetLayers;

		m_Drag = Math.Max(0.0, flight.AirResistance + Math.RandomFloat01() * flight.AirResistanceRandom);
		m_Gravity = PhysicsWorld.GetGravity(this)
			* (flight.GravityScale + Math.RandomFloat01() * flight.GravityScaleRandom);
		m_Lifetime = Math.Max(0.0, flight.Lifetime + Math.RandomFloat01() * flight.LifetimeRandom);
		float speed = flight.LaunchSpeed + Math.RandomFloat01() * flight.LaunchSpeedRandom;
		vector cone = flight.LaunchConeAngles;
		vector coneRotation[3];
		Math3D.AnglesToMatrix(Vector(Math.RandomFloat(-1.0, 1.0) * cone[0],
			Math.RandomFloat(-1.0, 1.0) * cone[1], Math.RandomFloat(-1.0, 1.0) * cone[2]),
			coneRotation);
		vector emissionRotation[3];
		Math3D.AnglesToMatrix(emissionAngles, emissionRotation);
		vector transform[4];
		GetWorldTransform(transform);
		vector direction = coneRotation[1];
		direction = emissionRotation[0] * direction[0]
			+ emissionRotation[1] * direction[1] + emissionRotation[2] * direction[2];
		m_Velocity = (transform[0] * direction[0] + transform[1] * direction[1]
			+ transform[2] * direction[2]) * speed;
		vector halfBox = flight.SpawnBoxSize * 0.5;
		vector offset = Vector(Math.RandomFloat(-1.0, 1.0) * halfBox[0],
			Math.RandomFloat(-1.0, 1.0) * halfBox[1], Math.RandomFloat(-1.0, 1.0) * halfBox[2]);
		// Place the puff before its effect exists, so no emitter sees a jump
		// from the source and velocity-driven trail births start clean.
		SetOrigin(CoordToParent(offset));
		m_Start = GetOrigin();
		Update();

		ParticleEffectEntitySpawnParams spawn = new ParticleEffectEntitySpawnParams();
		spawn.TargetWorld = GetWorld();
		spawn.Parent = this;
		spawn.TransformMode = ETransformMode.LOCAL;
		Math3D.MatrixIdentity4(spawn.Transform);
		spawn.AutoTransform = true;
		spawn.UseFrameEvent = true;
		spawn.PlayOnSpawn = true;
		spawn.DeleteWhenStopped = false;
		spawn.UseParentAsVelocitySource = false;
		m_Visual = ParticleEffectEntity.SpawnParticleEffect(resource, spawn);
		if (!m_Visual || !m_Visual.GetParticles())
			return false;
		Particles particles = m_Visual.GetParticles();
		int emitterCount = profile.GetEmitterCount();
		m_EmitterOffset = TW_ChromaticSmokeGeneratedResources.GetEmitterOffset(colorIndex, emitterCount);
		// Replay maps master emitter N onto this color's Nth emitter. A palette
		// baked from an older layout would leave emitters on engine defaults.
		if (emitterCount <= 0 || particles.GetNumEmitters() % emitterCount != 0
			|| particles.GetNumEmitters() < m_EmitterOffset + emitterCount)
		{
			PrintFormat(
				"TW_SMOKE event=carrier_failed reason=swatch_emitters_differ_from_master resource=%1 swatchEmitters=%2 masterEmitters=%3 action=run_workbench_plugin plugin=\"TastyWax > Generate Chromatic Smoke Palettes\"",
				resource,
				particles.GetNumEmitters(),
				emitterCount,
				level: LogLevel.ERROR
			);
			return false;
		}
		profile.Apply(particles, m_EmitterOffset);
		foreach (TW_SmokeEmitterOverride parameter : overrides)
			if (parameter.GetEmitterIndex() == slot)
				parameter.ApplyTo(particles, m_EmitterOffset);
		// Swatches bake BirthRate 0 on every emitter. Restoring each master
		// rate lets attached emitters re-emit and trail emitters fill in.
		// Repeat is forced on so the master's EmittingTime only sets the loop
		// period: the flight lifetime alone decides when a puff stops.
		// A world-space emitter leaves its particles behind, so it is noted
		// here and given the puff's speed on top of its authored Velocity every
		// tick: each birth starts moving with the puff and its own air
		// resistance slows it, which draws a comet tail. The engine's parent
		// velocity inheritance cannot do this: it needs a physics body.
		for (int emitterIndex = m_EmitterOffset; emitterIndex < m_EmitterOffset + emitterCount; emitterIndex++)
		{
			particles.SetParam(emitterIndex, EmitterParam.BIRTH_RATE, profile.GetEmitterBirthRate(emitterIndex - m_EmitterOffset));
			particles.SetParam(emitterIndex, EmitterParam.REPEAT, true);
			bool localTransform;
			particles.GetParam(emitterIndex, EmitterParam.LOCAL_TRANSFORM, localTransform);
			if (localTransform)
			{
				float lifetime;
				float lifetimeRandom;
				particles.GetParam(emitterIndex, EmitterParam.LIFETIME, lifetime);
				particles.GetParam(emitterIndex, EmitterParam.LIFETIME_RND, lifetimeRandom);
				m_AttachedParticleLifetime = Math.Max(m_AttachedParticleLifetime, lifetime + lifetimeRandom);
				continue;
			}
			float authoredVelocity;
			particles.GetParam(emitterIndex, EmitterParam.VELOCITY, authoredVelocity);
			m_aWorldSpaceEmitters.Insert(emitterIndex);
			m_aWorldSpaceVelocities.Insert(authoredVelocity);
		}
		FollowHeading();
		return true;
	}

	// The named master emitters get no births for the rest of the puff's
	// life. Call it right after Initialize, before the effect's first
	// simulated frame. BirthRateVel adds nothing on a puff, so a zero rate
	// silences the emitter completely.
	void DisableEmitters(notnull array<string> emitterNames)
	{
		if (emitterNames.IsEmpty())
			return;
		Particles particles = m_Visual.GetParticles();
		array<string> swatchEmitterNames = {};
		particles.GetEmitterNames(swatchEmitterNames);
		foreach (int emitterIndex, string emitterName : swatchEmitterNames)
		{
			if (!emitterNames.Contains(TW_ChromaticSmokeGeneratedResources.GetMasterEmitterName(emitterName)))
				continue;
			particles.SetParam(emitterIndex, EmitterParam.BIRTH_RATE, 0.0);
			particles.SetParam(emitterIndex, EmitterParam.BIRTH_RATE_RND, 0.0);
		}
	}

	// Turns the puff's up axis, which is every emitter's launch axis, onto its
	// heading and hands world-space emitters the puff's speed. Attached
	// particles turn with the puff, which moves each by at most its offset
	// from the puff's origin.
	protected void FollowHeading()
	{
		float speed = m_Velocity.Length();
		if (speed > 0.01)
		{
			vector up = m_Velocity * (1.0 / speed);
			vector axisHint = "0 0 1";
			if (Math.AbsFloat(vector.Dot(up, axisHint)) > 0.99)
				axisHint = "1 0 0";
			vector transform[4];
			transform[1] = up;
			transform[2] = CrossProduct(up, axisHint).Normalized();
			transform[0] = CrossProduct(transform[1], transform[2]);
			transform[3] = GetOrigin();
			SetWorldTransform(transform);
			Update();
		}
		Particles particles = m_Visual.GetParticles();
		foreach (int index, int emitterIndex : m_aWorldSpaceEmitters)
			particles.SetParam(emitterIndex, EmitterParam.VELOCITY, m_aWorldSpaceVelocities[index] + speed);
	}

	// A point light at the puff's centre in its swatch color. Once the puff
	// stops emitting it fades out over the life of its attached particles.
	void AttachLight(vector color, float radius, float lv)
	{
		m_Light = LightEntity.CreateLight(LightType.POINT, 0, radius, Color.FromVector(color), lv, GetOrigin());
		if (!m_Light)
			return;
		m_Light.SetCastShadow(false);
		m_Light.SetLensFlareType(LightLensFlareType.Disabled);
		// Without RECALC_LOCAL_TRANSFORM the light's world position becomes its
		// offset from the puff, which throws it hundreds of metres away.
		AddChild(m_Light, -1, EAddChildFlags.AUTO_TRANSFORM | EAddChildFlags.RECALC_LOCAL_TRANSFORM);
		m_LightColor = color;
		m_LightLV = lv;
	}

	protected void FadeLight()
	{
		float remaining;
		if (m_AttachedParticleLifetime > 0.0)
			remaining = 1.0 - (m_Age - m_StopAge) / m_AttachedParticleLifetime;
		if (remaining <= 0.0)
		{
			m_Light.SetEnabled(false);
			return;
		}
		m_Light.SetColor(Color.FromVector(m_LightColor * remaining), m_LightLV);
	}

	protected static vector CrossProduct(vector left, vector right)
	{
		return Vector(left[1] * right[2] - left[2] * right[1],
			left[2] * right[0] - left[0] * right[2],
			left[0] * right[1] - left[1] * right[0]);
	}

	// Called by the owning emitter; false means the owner can reclaim the puff.
	bool Tick(float timeSlice)
	{
		if (!m_Visual || m_Visual.IsDeleted() || !m_Visual.GetParticles())
			return false;
		m_Age += timeSlice;
		if (!m_EmissionStopped && m_Age >= m_Lifetime)
			StopEmitting();
		// Attached particles keep riding the puff while they fade, and the
		// trail keeps fading in place, so the puff lasts until both are gone.
		if (m_EmissionStopped && m_Visual.GetParticles().GetNumParticles() == 0)
			return false;
		if (m_Light && m_EmissionStopped)
			FadeLight();
		// Bound integration steps without dropping elapsed time after a long frame.
		float remaining = timeSlice;
		while (remaining > 0.00001)
		{
			float step = Math.Min(remaining, 0.05);
			m_Velocity += m_Gravity * step;
			m_Velocity *= Math.Pow(2.718281828, -m_Drag * step);
			MoveWithCollisions(step);
			remaining -= step;
		}
		FollowHeading();
		m_MaxDisplacement = Math.Max(m_MaxDisplacement, vector.Distance(m_Start, GetOrigin()));
		return true;
	}

	protected void MoveWithCollisions(float timeSlice)
	{
		if (!m_CollisionsEnabled)
		{
			SetOrigin(GetOrigin() + m_Velocity * timeSlice);
			Update();
			return;
		}
		vector position = GetOrigin();
		float remaining = timeSlice;
		for (int contactIndex = 0; contactIndex < 8 && remaining > 0.00001; contactIndex++)
		{
			vector movement = m_Velocity * remaining;
			if (movement.LengthSq() < 0.0000001)
				break;
			m_Trace.Start = position;
			m_Trace.End = position + movement;
			float fraction = GetWorld().TraceMove(m_Trace, null);
			if (fraction >= 1.0)
			{
				position += movement;
				break;
			}
			vector normal = m_Trace.TraceNorm;
			IEntity contact = m_Trace.TraceEnt;
			string collider = m_Trace.ColliderName;
			float penetration = GetWorld().TracePosition(m_Trace, null);
			if (penetration < 0.0)
			{
				normal = m_Trace.TraceNorm;
				contact = m_Trace.TraceEnt;
				collider = m_Trace.ColliderName;
			}
			else
			{
				position += movement * fraction;
				remaining *= 1.0 - fraction;
				penetration = 0.0;
			}
			if (normal.LengthSq() < 0.5)
				break;
			normal.Normalize();
			float separation = 0.01 - penetration;

			// Sphere sweeps can report a triangle-edge normal on a flat wall.
			// Use the actual face when a short ray through that contact finds it.
			vector queryNormal = normal;
			vector queryOrigin = position;
			for (int faceAttempt = 0; faceAttempt < 2; faceAttempt++)
			{
				m_SurfaceTrace.Start = queryOrigin + queryNormal * (m_Trace.Radius + 0.01);
				m_SurfaceTrace.End = queryOrigin - queryNormal * (2.0 * m_Trace.Radius + 0.01);
				m_SurfaceTrace.Include = contact;
				float surfaceFraction = GetWorld().TraceMove(m_SurfaceTrace, null);
				vector surfaceNormal = m_SurfaceTrace.TraceNorm;
				if (surfaceFraction < 1.0 && m_SurfaceTrace.TraceEnt == contact
					&& surfaceNormal.LengthSq() > 0.5)
				{
					surfaceNormal.Normalize();
					if (vector.Dot(surfaceNormal, queryNormal) > 0.5)
					{
						vector surfacePosition = m_SurfaceTrace.Start
							+ (m_SurfaceTrace.End - m_SurfaceTrace.Start) * surfaceFraction;
						float clearance = vector.Dot(position - surfacePosition, surfaceNormal);
						// Do not resolve against the far side of a thin wall.
						if (clearance >= -0.001)
						{
							normal = surfaceNormal;
							separation = Math.Max(0.01, m_Trace.Radius + 0.01 - clearance);
							break;
						}
					}
				}
				// Move the retry off the shared edge where both ray tests can miss.
				queryOrigin = position + movement.Normalized() * 0.02;
				if (contact == m_LastContact && m_LastContactNormal.LengthSq() > 0.5)
					queryNormal = m_LastContactNormal;
			}
			// A contact turns the puff along the surface and keeps its speed:
			// the speed into the surface is dropped, a Puff Bounce share of it
			// is mirrored back, and the result is scaled to the incoming speed.
			// A square hit with nothing mirrored has no direction left and is
			// mirrored instead.
			float normalSpeed = vector.Dot(m_Velocity, normal);
			if (normalSpeed < 0.0)
			{
				float speed = m_Velocity.Length();
				vector deflected = m_Velocity - normal * ((1.0 + m_Bounce) * normalSpeed);
				float deflectedSpeed = deflected.Length();
				if (deflectedSpeed > 0.0001)
					m_Velocity = deflected * (speed / deflectedSpeed);
				else
					m_Velocity -= normal * (2.0 * normalSpeed);
			}
			position += normal * separation;
			m_Contacts++;
			m_LastContact = contact;
			m_LastContactNormal = normal;
			m_LastCollider = collider;
		}
		SetOrigin(position);
		Update();
	}

	int GetSlot() { return m_Slot; }
	// Ends births early; the puff keeps moving until its particles fade.
	void StopEmitting()
	{
		if (m_Visual && !m_Visual.IsDeleted())
			m_Visual.StopEmission();
		if (!m_EmissionStopped)
			m_StopAge = m_Age;
		m_EmissionStopped = true;
	}

	bool IsEmitting() { return !m_EmissionStopped; }
	int GetColorIndex() { return m_ColorIndex; }
	int GetContactCount() { return m_Contacts; }
	IEntity GetLastContact() { return m_LastContact; }
	string GetLastCollider() { return m_LastCollider; }
	float GetAge() { return m_Age; }
	float GetMaxDisplacement() { return m_MaxDisplacement; }
	vector GetVelocity() { return m_Velocity; }
	ParticleEffectEntity GetVisual() { return m_Visual; }
}
