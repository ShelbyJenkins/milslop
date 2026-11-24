[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "One azimuth pod of a ship steered by a pair of them: an outboard's turning push, a rudder's side force under way, and a pivot at rest.")]
class CBM_PodComponentClass : CBM_OutboardComponentClass
{
}

//! One azimuth pod of a ship that has a pod either side of its centre line and no rudder.
//!
//! It is an outboard, so under power the helm pushes the ship here along the pod's turned axis.
//! Every force a pod adds is applied here too, at the pod and only while it is under water, so the
//! ship's turn comes from where its pods are and nothing is added to the hull's yaw directly.
//!
//! Under way the turned pod is a rudder with or without power: the water passing it pushes it
//! sideways by the square of the ship's speed along its hull, toward port as the ship turns to
//! starboard, and the other way with sternway.
//!
//! With the engine running and no power ordered, the helm pivots the ship: the pod on the side the
//! ship turns away from pushes ahead and the other astern, each turned to its full lock so both
//! push the stern the same way. The stern swings, so the ship turns about a point forward of its
//! middle. Swinging its middle round that point takes a push ahead, and a pod may push harder one
//! way than the other, so as the ship gathers way along its hull the pod pushing with the way eases
//! off, by all of its push at PIVOT_HOLD_SPEED, and holds it at rest. A pod on the centre line does
//! not pivot.
class CBM_PodComponent : CBM_OutboardComponent
{
	//! Speed along the hull at which the pod pushing with a pivoting ship's way stops pushing, m/s.
	static const float PIVOT_HOLD_SPEED = 0.1;

	[Attribute("0", UIWidgets.EditBox, "Rudder: the ship's sideways acceleration from this pod at full helm, in m/s2 per (m/s)2 of speed along the hull.", params: "0 1 0.00001", precision: 5)]
	protected float m_fRudder;

	[Attribute("0", UIWidgets.Slider, "Pivot: the share of its full thrust this pod pushes with at full helm while the engine runs and no power is ordered. The pod pushing with any way the ship gathers along its hull eases off to hold it at rest.", params: "0 1 0.01")]
	protected float m_fPivotShare;

	protected float m_fEffectSteering;

	//! Whether this pod pivots the ship: it has a pivot share and stands off the centre line.
	bool Pivots()
	{
		vector local[4];
		GetOwner().GetLocalTransform(local);
		return m_fPivotShare > 0 && local[3][0] != 0;
	}

	//! The share of its pivot push a pod keeps while the ship has way along its hull: headway eases
	//! the pod pushing ahead, and sternway the pod pushing astern, by all of it at PIVOT_HOLD_SPEED.
	//! \param ahead whether the pod pushes ahead
	//! \param surge the ship's speed along its hull, m/s, negative astern
	protected static float PivotEase(bool ahead, float surge)
	{
		float hold = Math.Clamp(surge / PIVOT_HOLD_SPEED, -1, 1);
		if (ahead)
			return 1 - Math.Max(hold, 0);

		return 1 + Math.Min(hold, 0);
	}

	override vector EstimateSteering(float speed, float ahead, float astern, float power, bool pivot, float steering, float rudder)
	{
		vector local[4];
		GetOwner().GetLocalTransform(local);
		float push = ahead * power;
		if (power < 0) push = astern * power;
		float lock = steering;
		if (pivot && m_fPivotShare > 0 && local[3][0] != 0 && steering != 0)
		{
			lock = 1;
			if (steering < 0) lock = -1;
			float share = m_fPivotShare * Math.AbsFloat(steering);
			push = share * ahead * PivotEase(true, speed);
			if (local[3][0] * steering > 0)
			{
				push = -share * astern * PivotEase(false, speed);
				lock = -lock;
			}
		}
		float angle = lock * GetLockAngle() * Math.DEG2RAD;
		float forward = push * Math.Cos(angle);
		float side = -push * Math.Sin(angle) - steering * (rudder + m_fRudder) * speed * Math.AbsFloat(speed);
		return Vector(forward, local[3][2] * side - local[3][0] * forward, side);
	}

	override float GetEffectPower(float power, float steering, bool pivot, float surge)
	{
		m_fEffectSteering = steering;
		vector local[4];
		GetOwner().GetLocalTransform(local);
		float side = local[3][0];
		if (!pivot || m_fPivotShare <= 0 || steering == 0 || side == 0)
			return power;
		float lock = 1;
		if (steering < 0)
			lock = -1;
		float share = m_fPivotShare * Math.AbsFloat(steering);
		m_fEffectSteering = lock;
		if (side * steering < 0)
			return share * PivotEase(true, surge);
		m_fEffectSteering = -lock;
		return -share * PivotEase(false, surge);
	}

	override vector GetEffectDirection(float steering)
	{
		return super.GetEffectDirection(m_fEffectSteering);
	}

	//------------------------------------------------------------------------------------------------
	override void Rudder(IEntity boat, CBM_VesselStep step, float steering, float rudder)
	{
		super.Rudder(boat, step, steering, rudder + m_fRudder);
	}

	//------------------------------------------------------------------------------------------------
	//! Apply this pod's share of a differential-thrust pivot, eased while it pushes with the ship's
	//! way along its hull.
	//! \param ahead the ship's acceleration from this pod at full ahead, m/s2
	//! \param astern the ship's acceleration from this pod at full astern, m/s2
	//! \param steering the helm, from -1, hard to port, to 1, hard to starboard
	void Pivot(IEntity boat, CBM_VesselStep step, float ahead, float astern, float steering)
	{
		vector local[4];
		GetOwner().GetLocalTransform(local);
		float side = local[3][0];
		if (m_fPivotShare <= 0 || steering == 0 || side == 0)
			return;

		float lock = 1;
		if (steering < 0)
			lock = -1;

		float share = m_fPivotShare * Math.AbsFloat(steering);
		float surge = vector.Dot(step.Velocity, step.Pose[2]);
		if (side * steering < 0)
			Push(boat, step, share * ahead * PivotEase(true, surge), lock);
		else
			Push(boat, step, -share * astern * PivotEase(false, surge), -lock);
	}
}
