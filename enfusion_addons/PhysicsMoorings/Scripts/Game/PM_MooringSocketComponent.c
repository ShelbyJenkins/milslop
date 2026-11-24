[ComponentEditorProps(category: "GameScripted/Physics Moorings", description: "Cable fitting with visual articulation. Its local +X axis points out of the cable mouth. The mooring component aims it at the live cable tangent, within its mount's clearance limits.")]
class PM_MooringSocketComponentClass : ScriptComponentClass
{
}

//! A kinematic fitting, with no simulated joint or independent rigid body. Capture the
//! authored pose once; all later poses are derived from it, never accumulated rotations.
class PM_MooringSocketComponent : ScriptComponent
{
	[Attribute("0", UIWidgets.CheckBox, "Visually swivel with the cable. Disable for a fixed fitting.", category: "Articulation")]
	protected bool m_bSwivel;

	[Attribute("180", UIWidgets.EditBox, "Maximum azimuth either side of outward while the fitting is below its raised clearance angle, in degrees.", params: "0 180", category: "Articulation")]
	protected float m_fDownYawLimit;

	[Attribute("-90", UIWidgets.EditBox, "Lowest allowed cable elevation relative to the mounting point, in degrees; negative is down.", params: "-90 90", category: "Articulation")]
	protected float m_fMinElevation;

	[Attribute("90", UIWidgets.EditBox, "Highest allowed cable elevation relative to the mounting point, in degrees.", params: "-90 90", category: "Articulation")]
	protected float m_fMaxElevation;

	[Attribute("180", UIWidgets.EditBox, "Azimuth limit for the raised fitting, in degrees either side of outward. Reduce for hardware that encounters its mounting structure.", params: "0 180", category: "Articulation")]
	protected float m_fRaisedYawLimit;

	[Attribute("0 0 0", UIWidgets.EditBox, "Pitch bearing in mounting-point coordinates, in metres: the bow's contact with the ring. Yaw remains about the mounting eye.", category: "Seating")]
	protected vector m_vPitchBearing;

	[Attribute(desc: "Seating path that translates the fitting as it pitches. Each row is elevation in degrees, outboard metres and vertical metres, ascending by elevation. Offsets interpolate between rows, are zero below the first row and hold the last row's above it. Empty means no lift.", category: "Seating")]
	protected ref array<vector> m_aLiftKeys;

	protected float m_fMouthDistance;
	protected vector m_vMouthInBody;
	protected bool m_bConfigured;
	protected float m_fNeutralElevation;
	protected vector m_PointInBody[4];
	protected vector m_ParentInPoint[4];
	protected vector m_NeutralSocket[4];
	protected vector m_CurrentSocket[4];
	protected float m_fCurrentYaw;
	protected float m_fCurrentElevation;

	static vector Yaw(vector value, float degrees)
	{
		float angle = degrees * Math.DEG2RAD;
		float c = Math.Cos(angle);
		float s = Math.Sin(angle);
		return Vector(c * value[0] - s * value[2], value[1], s * value[0] + c * value[2]);
	}

	static vector Pitch(vector value, float degrees)
	{
		float angle = degrees * Math.DEG2RAD;
		float c = Math.Cos(angle);
		float s = Math.Sin(angle);
		return Vector(c * value[0] - s * value[1], s * value[0] + c * value[1], value[2]);
	}

	vector Configure(IEntity body, IEntity point, float mouthDistance)
	{
		m_fMouthDistance = Math.Max(0, mouthDistance);
		vector socketInBody[4];
		PM_MooringComponent.TransformInBody(GetOwner(), body, socketInBody);
		m_vMouthInBody = Vector(m_fMouthDistance, 0, 0).Multiply4(socketInBody);
		if (!m_bSwivel)
		{
			m_bConfigured = true;
			return m_vMouthInBody;
		}
		PM_MooringComponent.TransformInBody(point, body, m_PointInBody);
		PM_MooringComponent.TransformInBody(GetOwner().GetParent(), point, m_ParentInPoint);
		if (m_bConfigured)
			return ApplyPose(true);
		PM_MooringComponent.TransformInBody(GetOwner(), point, m_NeutralSocket);
		vector axis = m_NeutralSocket[0].Normalized();
		// Canonical point frame: +X is outboard, +Y is the top of the mount.
		float authoredYaw = Math.Atan2(axis[2], axis[0]) * Math.RAD2DEG;
		for (int row = 0; row < 4; row++)
			m_NeutralSocket[row] = Yaw(m_NeutralSocket[row], -authoredYaw);
		m_fNeutralElevation = Math.Asin(Math.Clamp(axis[1], -1, 1)) * Math.RAD2DEG;
		m_fCurrentElevation = m_fNeutralElevation;
		m_fCurrentYaw = 0;
		Math3D.MatrixCopy(m_NeutralSocket, m_CurrentSocket);
		m_bConfigured = true;
		return ApplyPose(true);
	}

	protected void Pose(float yaw, float elevation)
	{
		float delta = elevation - m_fNeutralElevation;
		for (int row = 0; row < 3; row++)
			m_CurrentSocket[row] = Yaw(Pitch(m_NeutralSocket[row], delta), yaw);
		m_CurrentSocket[3] = Yaw(m_vPitchBearing + Pitch(m_NeutralSocket[3] - m_vPitchBearing, delta) + LiftOffset(elevation), yaw);
		m_fCurrentYaw = yaw;
		m_fCurrentElevation = elevation;
	}

	//! Seating translation at an elevation, as outboard and vertical offsets in the point frame,
	//! interpolated from the lift keys.
	protected vector LiftOffset(float elevation)
	{
		if (!m_aLiftKeys || m_aLiftKeys.IsEmpty() || elevation <= m_aLiftKeys[0][0])
			return vector.Zero;
		for (int index = 1; index < m_aLiftKeys.Count(); index++)
		{
			vector upper = m_aLiftKeys[index];
			if (elevation <= upper[0])
			{
				vector lower = m_aLiftKeys[index - 1];
				float fraction = (elevation - lower[0]) / (upper[0] - lower[0]);
				return Vector(lower[1] + (upper[1] - lower[1]) * fraction, lower[2] + (upper[2] - lower[2]) * fraction, 0);
			}
		}
		vector last = m_aLiftKeys[m_aLiftKeys.Count() - 1];
		return Vector(last[1], last[2], 0);
	}

	//! Moves the fitting to the solved pose when showPose is set. A machine that draws nothing, or
	//! a dock out of view, skips the transform. Returns the cable exit in body space either way.
	protected vector ApplyPose(bool showPose)
	{
		vector inBody[4];
		Math3D.MatrixMultiply4(m_PointInBody, m_CurrentSocket, inBody);
		if (showPose)
		{
			vector local[4];
			// Keep the visual parent-relative even when the spring uses a newer direct
			// physics transform than the entity's interpolated presentation transform.
			Math3D.MatrixInvMultiply4(m_ParentInPoint, m_CurrentSocket, local);
			GetOwner().SetLocalTransform(local);
		}
		return Vector(m_fMouthDistance, 0, 0).Multiply4(inBody);
	}

	//! A broken line no longer aims at its old anchor. Its fitting hangs in a fixed rest pose,
	//! which clients that join after the break take too. The pose is fixed to the body, so one
	//! call is enough. Returns the cable exit in body space.
	vector Release(bool showPose = true)
	{
		if (!m_bConfigured)
			return vector.Zero;
		if (!m_bSwivel)
			return m_vMouthInBody;

		Pose(0, m_fMinElevation);
		return ApplyPose(showPose);
	}

	//! Returns the actual transformed cable exit in body space for the load-bearing spring.
	//! Rendered ropes pin to this entity at the same model-space +X exit. With showPose off the
	//! swivel is solved without moving the fitting.
	vector UpdateForAnchor(vector bodyWorld[4], vector anchor, float restLength, bool showPose = true)
	{
		if (!m_bConfigured)
			return vector.Zero;
		if (!m_bSwivel)
			return m_vMouthInBody;

		vector pointWorld[4];
		Math3D.MatrixMultiply4(bodyWorld, m_PointInBody, pointWorld);
		// Iterate because swivelling moves the mouth and changes its target tangent.
		// Start from the last pose; the small mouth offset usually converges in one or two passes.
		for (int iteration = 0; iteration < 6; iteration++)
		{
			vector mouthInPoint = Vector(m_fMouthDistance, 0, 0).Multiply4(m_CurrentSocket);
			vector mouth = mouthInPoint.Multiply4(pointWorld);
			vector tangent = PM_MooringCableShape.MouthTangent(mouth, anchor, restLength);
			vector aim = Vector(vector.Dot(tangent, pointWorld[0].Normalized()), vector.Dot(tangent, pointWorld[1].Normalized()), vector.Dot(tangent, pointWorld[2].Normalized()));
			if (aim.LengthSq() < 0.000001)
				break;
			aim.Normalize();
			float elevation = Math.Asin(Math.Clamp(aim[1], -1, 1)) * Math.RAD2DEG;
			elevation = Math.Clamp(elevation, m_fMinElevation, m_fMaxElevation);
			float yaw = Math.Atan2(aim[2], aim[0]) * Math.RAD2DEG;
			float raised = Math.Clamp(elevation / 30, 0, 1);
			float downLimit = Math.Clamp(m_fDownYawLimit, 0, 180);
			float yawLimit = downLimit + (Math.Clamp(m_fRaisedYawLimit, 0, 180) - downLimit) * raised;
			yaw = Math.Clamp(yaw, -yawLimit, yawLimit);
			// A hundredth of a degree moves a 0.75 m mouth by about 0.1 mm.
			bool converged = Math.AbsFloat(yaw - m_fCurrentYaw) < 0.01 && Math.AbsFloat(elevation - m_fCurrentElevation) < 0.01;
			Pose(yaw, elevation);
			if (converged)
				break;
		}
		return ApplyPose(showPose);
	}
}
