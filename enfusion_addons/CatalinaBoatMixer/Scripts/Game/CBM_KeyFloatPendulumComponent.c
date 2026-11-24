[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Lets an ignition-key float swing and swivel freely from its ring.")]
class CBM_KeyFloatPendulumComponentClass : ScriptGameComponentClass
{
}

//! Visual motion for a small float hanging from a boat key. Its model origin is the fixed
//! attachment point at the top of the metal ring; the foam body hangs below it on local -Y.
//! The slot still owns the attachment. Only this child entity's local rotation changes, on every
//! machine which draws the boat, including remote vehicle proxies.
//!
//! The direction and tangential velocity of the centre of mass are integrated on a sphere about
//! the ring. Gravity and acceleration of the moving attachment point supply the forces. A second
//! rotational degree of freedom lets the oblong float swivel about its loop, so either face can
//! show. Damping models friction in the ring and air resistance. This is visual physics: a tiny
//! colliding rigid body would add a separate simulated vehicle part and disturb the boat's physics.
//! A configurable half-space keeps the bob clear of the cockpit. The Catalina defaults block
//! parent-local +Z, leaving the aft, driver-side half of its swing sphere available.
//! Its inward velocity loses energy at that boundary.
class CBM_KeyFloatPendulumComponent : ScriptGameComponent
{
	//! The soft float does not bounce hard when it touches its swing limit.
	static const float LIMIT_RESTITUTION = 0.15;

	//! Effective length for the foam body and metal loop together; body centre is 59 mm below pivot.
	[Attribute("0.071", UIWidgets.EditBox, "Physical pendulum length I/(total mass * pivot-to-assembly-centre distance), in metres. The foam body centre is 59 mm below the top of its ring; 71 mm estimates the assembly's effective length.", params: "0.02 0.3 0.001")]
	protected float m_fEffectiveLength;

	[Attribute("0.8", UIWidgets.EditBox, "Decay of swinging velocity per second, accounting for ring friction and air drag.", params: "0 10 0.05")]
	protected float m_fDamping;

	[Attribute("0.45", UIWidgets.EditBox, "Angular drag at the key ring per second. A low value lets the float turn its front and back before its spin settles.", params: "0.05 5 0.05")]
	protected float m_fSwivelDamping;

	[Attribute("1", UIWidgets.CheckBox, "Restrict the float to the 180-degree half-space opposite Blocked Swing Direction. Turn off when the float has clearance all around.", category: "Swing clearance")]
	protected bool m_bLimitSwingToHalfSpace;

	[Attribute("0 0 1", UIWidgets.EditBox, "Direction toward the dash or other obstruction in the attachment parent's local XZ plane. Catalina uses +Z; Y is ignored. The float stays on the opposite side.", category: "Swing clearance")]
	protected vector m_vBlockedDirection;

	protected IEntity m_Parent;
	//! The slot's untouched local transform. The last vector fixes the ring top at the key.
	protected vector m_vRest[4];
	//! Full world transform also works when the Catalina is itself attached to another entity.
	protected vector m_vParentWorld[4];
	protected vector m_vDirection;
	protected vector m_vTangentialVelocity;
	protected vector m_vLastAnchor;
	protected vector m_vLastAnchorVelocity;
	protected vector m_vAnchorAcceleration;
	protected bool m_bHaveAnchorVelocity;
	//! Boat reference heading projected into the float's swing plane, for angular inertia.
	protected vector m_vLastReferenceRight;
	protected bool m_bHaveReferenceRight;
	//! Angle relative to the slot, and spin rate in world space about the loop, in radians.
	protected float m_fSwivelAngle;
	protected float m_fWorldSwivelRate;

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (SCR_Global.IsEditMode() || System.IsConsoleApp())
			return;

		SetEventMask(owner, EntityEvent.FRAME);
	}

	//------------------------------------------------------------------------------------------------
	override bool OnTicksOnRemoteProxy()
	{
		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (timeSlice <= 0)
			return;

		if (!m_Parent)
		{
			// SlotManager attaches the float after the component first initialises.
			m_Parent = owner.GetParent();
			if (!m_Parent)
				return;

			m_Parent.GetWorldTransform(m_vParentWorld);
			owner.GetLocalTransform(m_vRest);
			m_vDirection = -LocalDirectionToWorld(m_vRest[1]).Normalized();
			// A loose ring is rarely perfectly at rest when a boat first appears.
			m_vTangentialVelocity = LocalDirectionToWorld(Vector(Math.RandomFloat(-0.05, 0.05), 0, Math.RandomFloat(-0.05, 0.05)));
			m_fSwivelAngle = Math.RandomFloat(-0.25, 0.25);
			m_fWorldSwivelRate = Math.RandomFloat(0.9, 1.4);
			if (Math.RandomFloat(0, 1) < 0.5)
				m_fWorldSwivelRate = -m_fWorldSwivelRate;
			m_vLastAnchor = AnchorWorld();
			ConstrainSwing();
			UpdateSwivel(0);
			Show(owner);
			return;
		}

		m_Parent.GetWorldTransform(m_vParentWorld);
		vector anchor = AnchorWorld();
		vector travel = anchor - m_vLastAnchor;
		m_vLastAnchor = anchor;

		// A spawn, teleport, network correction or suspended frame is not a physical
		// acceleration. Resume from the current attachment without a violent kick.
		if (timeSlice > 0.1 || travel.Length() > 50 * timeSlice + 0.25)
		{
			m_bHaveAnchorVelocity = false;
			m_vAnchorAcceleration = vector.Zero;
			m_vTangentialVelocity = vector.Zero;
			m_bHaveReferenceRight = false;
			m_fWorldSwivelRate = 0;
			ConstrainSwing();
			UpdateSwivel(0);
			Show(owner);
			return;
		}

		vector anchorVelocity = travel / timeSlice;
		if (m_bHaveAnchorVelocity)
		{
			vector rawAcceleration = (anchorVelocity - m_vLastAnchorVelocity) / timeSlice;
			// Interpolated remote transforms can jump slightly between updates. The
			// low-pass and bound retain wave/turn response without injecting spikes.
			float magnitude = rawAcceleration.Length();
			if (magnitude > 25)
				rawAcceleration = rawAcceleration * (25 / magnitude);

			float smoothing = timeSlice / (0.04 + timeSlice);
			m_vAnchorAcceleration = m_vAnchorAcceleration + (rawAcceleration - m_vAnchorAcceleration) * smoothing;
		}
		else
		{
			m_bHaveAnchorVelocity = true;
		}
		m_vLastAnchorVelocity = anchorVelocity;

		vector effectiveGravity = Vector(0, -9.81, 0) - m_vAnchorAcceleration;
		float remaining = timeSlice;
		while (remaining > 0)
		{
			float step = Math.Min(remaining, 0.0125);
			StepPendulum(effectiveGravity, step);
			ConstrainSwing();
			remaining -= step;
		}

		UpdateSwivel(timeSlice);
		Show(owner);
	}

	//------------------------------------------------------------------------------------------------
	protected void StepPendulum(vector effectiveGravity, float step)
	{
		// Remove the force along the rigid ring-to-centre line. The remaining
		// component is the torque that makes the float swing.
		vector tangentAcceleration = effectiveGravity - m_vDirection * vector.Dot(effectiveGravity, m_vDirection);
		m_vTangentialVelocity = m_vTangentialVelocity + tangentAcceleration * step;
		m_vTangentialVelocity = m_vTangentialVelocity * (1.0 / (1.0 + Math.Max(m_fDamping, 0) * step));

		float length = Math.Max(m_fEffectiveLength, 0.02);
		m_vDirection = (m_vDirection + m_vTangentialVelocity * (step / length)).Normalized();
		// Project the new velocity onto the sphere's tangent plane, enforcing the
		// fixed pivot-to-float distance without a physics body or force on the parent boat.
		m_vTangentialVelocity = m_vTangentialVelocity - m_vDirection * vector.Dot(m_vTangentialVelocity, m_vDirection);
	}

	//------------------------------------------------------------------------------------------------
	protected void ConstrainSwing()
	{
		if (!m_bLimitSwingToHalfSpace)
			return;

		// Keep the bob on the side opposite the obstruction. Ignore Y so the
		// boundary stays vertical even if the author enters a tilted direction.
		vector blockedLocal = Vector(m_vBlockedDirection[0], 0, m_vBlockedDirection[2]);
		if (blockedLocal.Length() < 0.001)
			return;

		vector towardBlocked = LocalDirectionToWorld(blockedLocal.Normalized()).Normalized();
		float blocked = vector.Dot(m_vDirection, towardBlocked);
		if (blocked <= 0)
			return;

		vector allowed = m_vDirection - towardBlocked * blocked;
		if (allowed.Length() < 0.001)
		{
			vector down = -m_vParentWorld[1];
			allowed = down - towardBlocked * vector.Dot(down, towardBlocked);
		}
		m_vDirection = allowed.Normalized();
		m_vTangentialVelocity = m_vTangentialVelocity - m_vDirection * vector.Dot(m_vTangentialVelocity, m_vDirection);

		float inwardSpeed = vector.Dot(m_vTangentialVelocity, towardBlocked);
		if (inwardSpeed > 0)
			m_vTangentialVelocity = m_vTangentialVelocity - towardBlocked * ((1 + LIMIT_RESTITUTION) * inwardSpeed);
	}

	//------------------------------------------------------------------------------------------------
	protected vector LocalDirectionToWorld(vector direction)
	{
		return m_vParentWorld[0] * direction[0] + m_vParentWorld[1] * direction[1] + m_vParentWorld[2] * direction[2];
	}

	//------------------------------------------------------------------------------------------------
	protected vector AnchorWorld()
	{
		return m_vParentWorld[3] + LocalDirectionToWorld(m_vRest[3]);
	}

	//------------------------------------------------------------------------------------------------
	protected static vector Cross(vector left, vector right)
	{
		return Vector(left[1] * right[2] - left[2] * right[1], left[2] * right[0] - left[0] * right[2], left[0] * right[1] - left[1] * right[0]);
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateSwivel(float timeSlice)
	{
		vector up = -m_vDirection;
		vector referenceRight = LocalDirectionToWorld(m_vRest[0]);
		referenceRight = referenceRight - up * vector.Dot(referenceRight, up);
		if (referenceRight.Length() < 0.01)
			referenceRight = Cross(up, LocalDirectionToWorld(m_vRest[2]));
		referenceRight.Normalize();

		if (!m_bHaveReferenceRight)
		{
			m_vLastReferenceRight = referenceRight;
			m_bHaveReferenceRight = true;
			return;
		}

		// The float's heading tends to remain fixed in world space when its loop
		// turns beneath it. Project the old heading into the new swing plane before
		// measuring the boat's change about the loop's pivot.
		vector previousRight = m_vLastReferenceRight - up * vector.Dot(m_vLastReferenceRight, up);
		m_vLastReferenceRight = referenceRight;
		if (previousRight.Length() < 0.01 || timeSlice <= 0)
			return;
		previousRight.Normalize();
		float referenceTurn = Math.Atan2(vector.Dot(up, Cross(previousRight, referenceRight)), vector.Dot(previousRight, referenceRight));
		if (Math.AbsFloat(referenceTurn) > 0.7)
		{
			// A large single-frame heading jump is a remote correction or teleport.
			m_fWorldSwivelRate = 0;
			return;
		}

		m_fSwivelAngle = m_fSwivelAngle - referenceTurn;
		float referenceRate = referenceTurn / timeSlice;
		// Friction transfers some of the ring's angular motion to the float. At
		// rest it removes the initial spin; no continuous random torque is added.
		float drag = Math.Max(m_fSwivelDamping, 0.05);
		m_fWorldSwivelRate = m_fWorldSwivelRate + (referenceRate - m_fWorldSwivelRate) * (drag * timeSlice / (1 + drag * timeSlice));
		m_fSwivelAngle = m_fSwivelAngle + m_fWorldSwivelRate * timeSlice;
		float fullTurn = 360 * Math.DEG2RAD;
		m_fSwivelAngle = m_fSwivelAngle - Math.Floor(m_fSwivelAngle / fullTurn) * fullTurn;
	}

	//------------------------------------------------------------------------------------------------
	protected void Show(IEntity owner)
	{
		// Bring the simulated world-space hanging direction back into the boat's
		// frame. Rotate the whole model about its origin, leaving its ring attached.
		vector down = Vector(vector.Dot(m_vDirection, m_vParentWorld[0]), vector.Dot(m_vDirection, m_vParentWorld[1]), vector.Dot(m_vDirection, m_vParentWorld[2]));
		vector up = -down.Normalized();
		vector right = m_vRest[0] - up * vector.Dot(m_vRest[0], up);
		if (right.Length() < 0.01)
			right = Cross(up, m_vRest[2]);
		right.Normalize();
		vector forward = Cross(right, up).Normalized();

		float cosine = Math.Cos(m_fSwivelAngle);
		float sine = Math.Sin(m_fSwivelAngle);
		vector shown[4];
		shown[0] = right * cosine - forward * sine;
		shown[1] = up;
		shown[2] = right * sine + forward * cosine;
		shown[3] = m_vRest[3];
		owner.SetLocalTransform(shown);
	}
}
