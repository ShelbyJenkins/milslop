[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Plays the boat's thrust effect at this motor: the V and the swirl its CBM_HullWaterEffectsComponent sets. Opt in on propeller motor prefabs.")]
class CBM_PropWashComponentClass : ScriptGameComponentClass {}

//! One of a motor's two Vs: the forward V, behind the thruster while its prop turns ahead, or the
//! reverse V, the same file turned about ahead of it while the prop turns astern.
class CBM_ThrustEffectPair
{
	//! 1 for the forward V, -1 for the reverse V: the way its prop turns while it plays.
	int m_iDirection;
	//! Share of the file's birth rates the V plays at, 0 to 1.
	float m_fRamp;
	//! The share last written to the pair's emitters, or -1 before any.
	float m_fWritten = -1;
	//! The pair either side of the shaft, while the V plays.
	ref array<ParticleEffectEntity> m_aEffects = {};
	//! Each of the pair's frames in the hull's axes on level water, four vectors each.
	ref array<vector> m_aFrames = {};

	void CBM_ThrustEffectPair(int direction)
	{
		m_iDirection = direction;
	}
}

class CBM_PropWashComponent : ScriptGameComponent
{
	// Only the prop's own measurements live here; the boat's hull sets and tunes the thrust effect for every prop.
	[Attribute("0.5", UIWidgets.EditBox, "Propeller diameter in metres.", params: "0.01 inf")]
	protected float m_fDiameter;
	[Attribute("0", UIWidgets.EditBox, "Distance from a housing-centred motor anchor to its downstream prop face, in prop diameters. Signed jet direction selects the outlet in reverse. Leave zero for an anchor already at the prop.", params: "0 inf")]
	protected float m_fFlowOutletOffset;
	protected CBM_HullWaterEffectsComponent m_Hull;
	//! The forward V and the reverse V.
	protected ref array<ref CBM_ThrustEffectPair> m_aThrustEffects = {};
	//! The swirl's points round the shaft, while the prop turns.
	protected ref array<ParticleEffectEntity> m_aSwirlEffects = {};
	//! Radians the swirl's first point has turned about the shaft.
	protected float m_fSwirlPhase;
	//! The spin last written to the swirl's emitters, or -1 before any.
	protected float m_fSwirlWritten = -1;
	protected vector m_vJet;
	protected CBM_HelmComponent m_Helm;
	protected CBM_OutboardComponent m_Motor;
	protected CBM_PropellerComponent m_Propeller;
	protected bool m_bLocatedPropeller;
	protected float m_fSpin;

	vector GetHubPosition()
	{
		vector origin = GetOwner().GetOrigin();
		if (m_Propeller)
			origin = m_Propeller.GetOwner().GetOrigin();
		return origin + m_vJet * m_fDiameter * m_fFlowOutletOffset;
	}

	vector GetJetDirection() { return m_vJet; }
	float GetDiameter() { return m_fDiameter; }

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;
		m_Motor = CBM_OutboardComponent.Cast(owner.FindComponent(CBM_OutboardComponent));
		m_aThrustEffects.Insert(new CBM_ThrustEffectPair(1));
		m_aThrustEffects.Insert(new CBM_ThrustEffectPair(-1));
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override bool OnTicksOnRemoteProxy() { return true; }

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!m_Helm)
			m_Helm = CBM_HelmComponent.Find(owner.GetParent());
		if (!m_Helm || !m_Motor)
			return;
		IEntity boat = m_Helm.GetOwner();
		// The hull's thrust effect holds every prop effect's file, switch and tuning, one set for all motors.
		if (!m_Hull)
			m_Hull = CBM_HullWaterEffectsComponent.Cast(boat.FindComponent(CBM_HullWaterEffectsComponent));
		if (!m_bLocatedPropeller)
		{
			// A rendered prop swings with its steering motor while the thrust anchor holds still, so
			// play at the closest rendered prop hub when present; pods without separate prop
			// entities use their motor anchor.
			float nearest = float.MAX;
			IEntity child = boat.GetChildren();
			while (child)
			{
				CBM_PropellerComponent propeller = CBM_PropellerComponent.Cast(child.FindComponent(CBM_PropellerComponent));
				float distance = vector.DistanceSq(owner.GetOrigin(), child.GetOrigin());
				if (propeller && distance < nearest)
				{
					nearest = distance;
					m_Propeller = propeller;
				}
				child = child.GetSibling();
			}
			m_bLocatedPropeller = true;
		}
		VehicleWheeledSimulation simulation = VehicleWheeledSimulation.Cast(boat.FindComponent(VehicleWheeledSimulation));
		if (!simulation)
			return;
		float steering = simulation.GetSteering();
		bool pivot = simulation.EngineIsOn() && simulation.GetBrake() <= 0.04 && simulation.GetThrottle() <= 0;
		float surge;
		Physics physics = boat.GetPhysics();
		if (physics)
			surge = vector.Dot(physics.GetVelocity(), boat.GetTransformAxis(2));
		float power = m_Motor.GetEffectPower(m_Helm.GetPushShare(), steering, pivot, surge);
		m_fSpin = CBM_PropellerComponent.CloseSpin(m_fSpin, power, timeSlice, Math.Max(m_Helm.GetPropellerSpinUpSeconds(), 0.01), Math.Max(m_Helm.GetPropellerSpinDownSeconds(), 0.01));
		bool wet = m_Motor.IsPropInWater();
		float sign = 1;
		if (m_fSpin < 0)
			sign = -1;
		vector ahead = m_Motor.GetEffectDirection(steering);
		m_vJet = -ahead * sign;
		UpdateSwirl(boat, ahead, wet, timeSlice);
		UpdateThrustEffects(boat, power, wet, timeSlice);
	}

	//! The swirl plays the hull's Swirl Effect at Swirl Blades points spaced evenly round the shaft at
	//! the blade tips, turning about it while the prop turns: ahead clockwise seen from astern, as a
	//! right-hand propeller turns, and astern the other way. Like the corkscrew it replaced, the points
	//! turn about once for each diameter the jet advances rather than at shaft speed, so no boat needs
	//! an animated propeller for it and a frame never jumps far round. Each point is a hull child,
	//! taking its velocity from the hull, with x up the shaft against the wash and y out along its
	//! blade. The ring's centre is the hub moved by the swirl offset for the prop's direction, in the
	//! shaft's frame, and the shaft is held down so the hull's tilt never raises the jet above its rise
	//! on level water. Every emitter's BirthRate and BirthRateRND scale with the spin along the hull's
	//! Birth Weight curve, the file's at full spin. It stops when the prop stops or leaves the water,
	//! and what it birthed plays out.
	protected void UpdateSwirl(IEntity boat, vector ahead, bool wet, float timeSlice)
	{
		ResourceName file;
		if (m_Hull && m_Hull.IsSwirlEnabled())
			file = m_Hull.GetSwirlEffect();

		float share = Math.AbsFloat(m_fSpin);
		if (file.IsEmpty() || share < 0.01 || !wet)
		{
			StopEffects(m_aSwirlEffects);
			return;
		}

		float diameter = Math.Max(m_fDiameter, 0.01);
		float jetSpeed = Math.Sqrt(diameter / 0.5) * (1 + 2 * share);
		float turnRate = jetSpeed * 2 * Math.PI / diameter * Math.Clamp(share / 0.2, 0, 1);
		if (m_fSpin > 0)
			turnRate = -turnRate;

		m_fSwirlPhase += turnRate * timeSlice;
		m_fSwirlPhase -= Math.Floor(m_fSwirlPhase / (2 * Math.PI)) * 2 * Math.PI;

		// right and up span the disc; a point turns from right toward up as its angle grows, which is
		// anticlockwise seen from astern.
		vector levelJet = boat.VectorToLocal(m_vJet);
		ahead = HoldDown(ahead, m_vJet, levelJet[1]);
		vector axisHint = vector.Up;
		if (Math.AbsFloat(vector.Dot(ahead, axisHint)) > 0.95)
			axisHint = vector.Right;

		vector right = (axisHint * ahead).Normalized();
		vector up = (ahead * right).Normalized();
		vector upstream = ahead;
		if (m_fSpin < 0)
			upstream = -ahead;

		vector offset = m_Hull.GetForwardSwirlOffset();
		if (m_fSpin < 0)
			offset = m_Hull.GetReverseSwirlOffset();

		vector hub = GetHubPosition() + right * offset[0] + up * offset[1] + ahead * offset[2];
		float radius = diameter * 0.5 * Math.Max(m_Hull.GetSwirlRadiusScale(), 0.01);
		int blades = Math.Clamp(m_Hull.GetSwirlBlades(), 1, 9);
		bool spawning = m_aSwirlEffects.IsEmpty();
		for (int blade = 0; blade < blades; blade++)
		{
			float angle = m_fSwirlPhase + blade * 2 * Math.PI / blades;
			vector radial = right * Math.Cos(angle) + up * Math.Sin(angle);
			vector frame[4];
			frame[0] = boat.VectorToLocal(upstream);
			frame[1] = boat.VectorToLocal(radial);
			frame[2] = boat.VectorToLocal(upstream * radial);
			frame[3] = boat.CoordToLocal(hub + radial * radius);
			if (!spawning)
			{
				if (blade < m_aSwirlEffects.Count() && m_aSwirlEffects[blade])
					m_aSwirlEffects[blade].SetLocalTransform(frame);

				continue;
			}

			ParticleEffectEntitySpawnParams spawn = new ParticleEffectEntitySpawnParams();
			spawn.TargetWorld = boat.GetWorld();
			spawn.Parent = boat;
			spawn.TransformMode = ETransformMode.LOCAL;
			spawn.UseParentAsVelocitySource = true;
			spawn.UseFrameEvent = true;
			spawn.Transform[0] = frame[0];
			spawn.Transform[1] = frame[1];
			spawn.Transform[2] = frame[2];
			spawn.Transform[3] = frame[3];
			ParticleEffectEntity effect = ParticleEffectEntity.SpawnParticleEffect(file, spawn);
			if (effect)
				m_aSwirlEffects.Insert(effect);
		}

		if (spawning)
			m_fSwirlWritten = -1;

		if (m_fSwirlWritten != share && ScaleParams(m_aSwirlEffects, EmitterParam.BIRTH_RATE, EmitterParam.BIRTH_RATE_RND, WeightBirths(share, m_Hull.GetSwirlBirthFloor())))
			m_fSwirlWritten = share;
	}

	//! The forward V plays behind the thruster while its prop turns ahead under water, and the
	//! reverse V, the same file turned about, ahead of it while the prop turns astern. Each comes in
	//! over the helm's spin-up time, its emitters' BirthRate, BirthRateRND, Size and SizeRND rising
	//! from nothing to the file's along the hull's Birth Weight and Thrust Size Weight curves, and
	//! once its prop is ordered to stop or reverse goes out over the spin-down time, falling back to
	//! nothing; BirthRateVel only scales BirthRate, so it follows. A V stops at once when the prop leaves the water or the thrust
	//! effect is switched off, and what it birthed plays out.
	protected void UpdateThrustEffects(IEntity boat, float order, bool wet, float timeSlice)
	{
		ResourceName file;
		if (m_Hull && m_Hull.IsThrustEffectEnabled())
			file = m_Hull.GetThrustEffect();

		float spinUp = Math.Max(m_Helm.GetPropellerSpinUpSeconds(), 0.01);
		float spinDown = Math.Max(m_Helm.GetPropellerSpinDownSeconds(), 0.01);
		foreach (CBM_ThrustEffectPair pair : m_aThrustEffects)
		{
			if (m_fSpin * pair.m_iDirection > 0 && order * pair.m_iDirection > 0)
				pair.m_fRamp = Math.Min(pair.m_fRamp + timeSlice / spinUp, 1);
			else
				pair.m_fRamp = Math.Max(pair.m_fRamp - timeSlice / spinDown, 0);

			if (pair.m_fRamp <= 0 || !wet || file.IsEmpty())
			{
				StopEffects(pair.m_aEffects);
				continue;
			}

			if (pair.m_aEffects.IsEmpty())
				SpawnThrustEffect(boat, file, pair);

			HoldThrustEffect(boat, pair);
			if (pair.m_fWritten != pair.m_fRamp
				&& ScaleParams(pair.m_aEffects, EmitterParam.BIRTH_RATE, EmitterParam.BIRTH_RATE_RND, WeightBirths(pair.m_fRamp, m_Hull.GetThrustBirthFloor()))
				&& ScaleParams(pair.m_aEffects, EmitterParam.SIZE, EmitterParam.SIZE_RND, WeightSizes(pair.m_fRamp)))
				pair.m_fWritten = pair.m_fRamp;
		}
	}

	//! Spawns a V's pair either side of the shaft on the hull at the still waterline, moved by the
	//! thrust effect's offset for its direction and turned by its Thrust Angle. The pair are the
	//! hull's children.
	protected void SpawnThrustEffect(IEntity boat, ResourceName file, CBM_ThrustEffectPair pair)
	{
		pair.m_aFrames.Clear();
		vector offset = m_Hull.GetForwardThrustOffset();
		if (pair.m_iDirection < 0)
			offset = m_Hull.GetReverseThrustOffset();

		float spread = offset[0];
		if (spread <= 0)
			spread = m_fDiameter * 0.5;

		// Thrust Angle 90 runs the file's backward line straight along the boat, 180 turns it in at
		// the other side of the pair and 0 out away from it.
		float angle = (m_Hull.GetThrustAngle() - 90) * Math.DEG2RAD;

		vector mount = boat.CoordToLocal(GetOwner().GetOrigin());
		for (int side = -1; side <= 1; side += 2)
		{
			// z turns out by the angle, so the file's backward line turns in toward the shaft above
			// 90 and out below it; the reverse V is turned about, so that line runs ahead.
			vector forward = Vector(side * Math.Sin(angle), 0, pair.m_iDirection * Math.Cos(angle));
			ParticleEffectEntitySpawnParams spawn = new ParticleEffectEntitySpawnParams();
			spawn.TargetWorld = boat.GetWorld();
			spawn.Parent = boat;
			spawn.TransformMode = ETransformMode.LOCAL;
			spawn.UseParentAsVelocitySource = false;
			spawn.UseFrameEvent = true;
			spawn.Transform[0] = vector.Up * forward;
			spawn.Transform[1] = vector.Up;
			spawn.Transform[2] = forward;
			spawn.Transform[3] = Vector(mount[0] + side * spread, m_Hull.GetWaterlineHeight() + offset[1], mount[2] + offset[2]);
			ParticleEffectEntity effect = ParticleEffectEntity.SpawnParticleEffect(file, spawn);
			if (!effect)
				continue;

			pair.m_aEffects.Insert(effect);
			for (int axis = 0; axis < 4; axis++)
				pair.m_aFrames.Insert(spawn.Transform[axis]);
		}

		pair.m_fWritten = -1;
	}

	//! Turns each of a V's pair down as a whole about the level axis across its line, the frame's -z it
	//! launches along, while the hull's tilt would raise that line above level, and hands its particles
	//! the hull's velocity without its rise: the hull can tip a V's launch down but never up.
	protected void HoldThrustEffect(IEntity boat, CBM_ThrustEffectPair pair)
	{
		vector velocity;
		Physics physics = boat.GetPhysics();
		if (physics)
			velocity = physics.GetVelocity();

		velocity[1] = Math.Min(velocity[1], 0);
		foreach (int index, ParticleEffectEntity effect : pair.m_aEffects)
		{
			if (!effect)
				continue;

			vector frame[4];
			vector forward = boat.VectorToParent(pair.m_aFrames[index * 4 + 2]);
			for (int axis = 0; axis < 3; axis++)
				frame[axis] = boat.VectorToLocal(HoldDown(boat.VectorToParent(pair.m_aFrames[index * 4 + axis]), -forward, 0));

			frame[3] = pair.m_aFrames[index * 4 + 3];
			effect.SetLocalTransform(frame);
			Particles particles = effect.GetParticles();
			if (particles)
				particles.InvalidatePrevPos(velocity);
		}
	}

	//! Turns v about the level axis across line, a unit vector, by the angle that lowers line until it
	//! rises no more than limit, the sine of its elevation on level water; while it rises no more, or
	//! stands straight up with no level axis across it, v is unchanged.
	protected static vector HoldDown(vector v, vector line, float limit)
	{
		vector level = Vector(line[0], 0, line[2]);
		if (line[1] <= limit || level.LengthSq() < 0.000001)
			return v;

		vector axis = vector.Up * level.Normalized();
		float turn = Math.Asin(Math.Min(line[1], 1)) - Math.Asin(Math.Max(limit, -1));
		float cosine = Math.Cos(turn);
		float sine = Math.Sin(turn);
		return v * cosine + (axis * v) * sine + axis * (vector.Dot(axis, v) * (1 - cosine));
	}

	//! The share of its file's births a prop effect plays at for this share of its spin: the hull's
	//! Birth Weight bends the curve up, 1 - (1 - share)^weight, so low spin births more than its share,
	//! and the curve rises from the effect's floor, in percent, rather than from none.
	protected float WeightBirths(float share, float floorPercent)
	{
		float weight = 1;
		if (m_Hull)
			weight = Math.Max(m_Hull.GetBirthWeight(), 1);

		float floor = Math.Clamp(floorPercent / 100, 0, 1);
		return floor + (1 - floor) * (1 - Math.Pow(1 - Math.Clamp(share, 0, 1), weight));
	}

	//! The share of its file's particle size a V plays at for this share of its spin, bent by the
	//! hull's Thrust Size Weight the same way: above 1 low spin grows faster than its share, below it slower.
	protected float WeightSizes(float share)
	{
		float weight = 1;
		if (m_Hull)
			weight = Math.Max(m_Hull.GetThrustSizeWeight(), 0.1);

		return 1 - Math.Pow(1 - Math.Clamp(share, 0, 1), weight);
	}

	//! Scales a parameter and its random part on every emitter in these effects to a share of their file's.
	//! \return false while one has no particles yet, to try again on a later frame
	protected static bool ScaleParams(array<ParticleEffectEntity> effects, EmitterParam param, EmitterParam random, float share)
	{
		bool written = true;
		foreach (ParticleEffectEntity effect : effects)
		{
			if (!effect)
				continue;

			Particles particles = effect.GetParticles();
			if (!particles)
			{
				written = false;
				continue;
			}

			particles.MultParam(-1, param, share);
			particles.MultParam(-1, random, share);
		}

		return written;
	}

	//! Stops these effects' births and forgets them; what they birthed plays out.
	protected static void StopEffects(array<ParticleEffectEntity> effects)
	{
		foreach (ParticleEffectEntity effect : effects)
		{
			if (effect)
				effect.StopEmission();
		}

		effects.Clear();
	}

	//! Native particles alive in these effects.
	protected static int CountParticles(array<ParticleEffectEntity> effects)
	{
		int count;
		foreach (ParticleEffectEntity effect : effects)
		{
			if (!effect)
				continue;

			Particles particles = effect.GetParticles();
			if (particles)
				count += particles.GetNumParticles();
		}

		return count;
	}

	//! Native particles alive in the motor's swirl and Vs.
	int GetParticleCount()
	{
		int count = CountParticles(m_aSwirlEffects);
		foreach (CBM_ThrustEffectPair pair : m_aThrustEffects)
		{
			count += CountParticles(pair.m_aEffects);
		}

		return count;
	}

	string DescribeEffects()
	{
		int swirl = CountParticles(m_aSwirlEffects);
		return string.Format("spin=%1 hub=%2 swirl=%3 v=%4", m_fSpin, GetHubPosition(), swirl, GetParticleCount() - swirl);
	}

	override void OnDelete(IEntity owner)
	{
		StopEffects(m_aSwirlEffects);
		foreach (CBM_ThrustEffectPair pair : m_aThrustEffects)
		{
			StopEffects(pair.m_aEffects);
		}

		super.OnDelete(owner);
	}
}
