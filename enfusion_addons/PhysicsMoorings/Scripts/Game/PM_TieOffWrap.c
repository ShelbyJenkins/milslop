//! Authored in the mooring prefab; the connected local rope owns the rendered wrap.

enum PM_ETieOffShape
{
	CLEAT_FIGURE_EIGHT,
	PAD_EYE_ROUND_TURN,
}

[BaseContainerProps()]
class PM_TieOffWrapSettings
{
	static const int CLEAT_TURN_SPANS = 24;
	static const int PAD_EYE_TURN_SPANS = 32;

	[Attribute("0", UIWidgets.CheckBox, "Show a static tie-off on this fitting while tied. Uses the connected cable's mesh, diameter and material.")]
	bool m_bEnabled;

	[Attribute("0", UIWidgets.ComboBox, "Figure Eight lays a round turn below a cleat's horns and crossing passes over them. Round Turn reeves twice through a pad eye's bail and locks the turns with a half hitch.", enums: ParamEnumArray.FromEnum(PM_ETieOffShape))]
	protected PM_ETieOffShape m_eShape;

	[Attribute("0 0 -0.034", UIWidgets.EditBox, "Wrap centre in this mooring point's local coordinates, in metres. Defaults fit PM_MooringAnchor_Cleat; the pad eye shape is authored in place and wants zero.")]
	protected vector m_vOffset;

	[Attribute("0 0 0", UIWidgets.EditBox, "Wrap yaw, pitch and roll in degrees. The horns run along local X and the mounting surface faces local Y.")]
	protected vector m_vAngles;

	[Attribute("1 1 1", UIWidgets.EditBox, "Scale the wrap layout along its local axes to fit another fitting. One fits the 30 cm cleat and the 19 cm pad eye; cable diameter stays unchanged.")]
	protected vector m_vScale;

	void BuildPath(array<vector> points)
	{
		if (m_eShape == PM_ETieOffShape.PAD_EYE_ROUND_TURN)
			BuildPadEyePath(points);
		else
			BuildCleatPath(points);

		vector transform[4];
		Math3D.AnglesToMatrix(m_vAngles, transform);
		transform[3] = m_vOffset;
		foreach (int index, vector point : points)
		{
			point = Vector(point[0] * Math.Max(0.01, m_vScale[0]), point[1] * Math.Max(0.01, m_vScale[1]), point[2] * Math.Max(0.01, m_vScale[2]));
			points[index] = point.Multiply4(transform);
		}
	}

	//! Spans at the head of the path that bear the load; the live cable leaves the nearest of them.
	int BearingSpans()
	{
		if (m_eShape == PM_ETieOffShape.PAD_EYE_ROUND_TURN)
			return PAD_EYE_TURN_SPANS;

		return CLEAT_TURN_SPANS;
	}

	protected void BuildCleatPath(array<vector> points)
	{
		// Round turn below the horns, followed by alternating passes over their centre.
		for (int turn = 0; turn <= CLEAT_TURN_SPANS; turn++)
		{
			float angle = Math.PI2 * turn / CLEAT_TURN_SPANS;
			points.Insert(Vector(0.088 * Math.Cos(angle), -0.015, 0.034 * Math.Sin(angle)));
		}
		points.Insert("0.11 -0.015 0");
		for (int cross = 1; cross <= 32; cross++)
		{
			float phase = Math.PI2 * cross / 32;
			float rise = Math.Sin(phase);
			points.Insert(Vector(0.11 * Math.Cos(phase), -0.015 + (0.055 + 0.007 * (1 - rise)) * rise * rise, 0.029 * Math.Sin(2 * phase)));
		}
		points.Insert("0.105 -0.008 0.022");
		points.Insert("0.09 0.014 0.031");
		points.Insert("0.075 0.035 0.025");
		points.Insert("0.055 0.043 0.012");
		points.Insert("0.035 0.036 -0.006");
	}

	//! A round turn reeved through the bail, a half hitch taken back over it, then a
	//! tail down the near face of the near leg. Sized for the 12 mm default rope.
	protected void BuildPadEyePath(array<vector> points)
	{
		for (int turn = 0; turn <= PAD_EYE_TURN_SPANS; turn++)
		{
			float progress = turn * 1.0 / PAD_EYE_TURN_SPANS;
			points.Insert(BailPoint(-0.30 + 0.60 * progress, Math.PI2 * 2 * progress, 0.021));
		}
		for (int hitch = 1; hitch <= 14; hitch++)
		{
			float over = hitch / 14.0;
			points.Insert(BailPoint(0.30 - 0.42 * over, Math.PI * over, 0.033 - 0.012 * over));
		}
		for (int tuck = 1; tuck <= 6; tuck++)
		{
			float under = tuck / 6.0;
			points.Insert(BailPoint(-0.12 + 0.07 * under, Math.PI + Math.PI * 0.6 * under, 0.021));
		}
		points.Insert("-0.014 0.03 -0.024");
		points.Insert("-0.028 0.006 -0.026");
		points.Insert("-0.038 -0.02 -0.026");
		points.Insert("-0.042 -0.04 -0.024");
	}

	//! A point on a rope of this radius lying against the bail bar, `along` radians
	//! from the crown apex and `phase` around the bar.
	protected vector BailPoint(float along, float phase, float radius)
	{
		float reach = 0.040 + Math.Cos(phase) * radius;
		return Vector(reach * Math.Sin(along), -0.00484 + reach * Math.Cos(along), Math.Sin(phase) * radius);
	}
}

//! Cable pieces are drawn once and parented to the fitting. No rope simulation or replication.
class PM_TieOffWrap : PM_SinglePassRopeRenderer
{
	protected IEntity m_Owner;
	protected ref array<vector> m_aPath = {};
	protected ResourceName m_Prefab;
	protected bool m_bVisible;
	protected int m_iBearingSpans;

	void PM_TieOffWrap(IEntity owner, PM_TieOffWrapSettings settings, ResourceName prefab, float meshLength, float thickness, ResourceName material)
	{
		m_Owner = owner;
		settings.BuildPath(m_aPath);
		m_iBearingSpans = Math.Min(settings.BearingSpans(), m_aPath.Count() - 1);
		m_Prefab = prefab;
		SetMeshLength(meshLength);
		SetThicknessScale(thickness);
		SetCableMaterial(material);
		SetVisualSegmentLength(0.01);
		// Cover segment end caps at tight bends.
		m_fSegmentOverlap = 0.003;
	}

	//! Let the standing part leave the nearest side of the round turn, clear of the metal.
	vector ExitTowards(vector target)
	{
		if (!m_Owner || m_Owner.IsDeleted())
			return target;
		vector localTarget = m_Owner.CoordToLocal(target);
		vector nearest = m_aPath[0];
		float best = float.MAX;
		for (int index = 0; index < m_iBearingSpans; index++)
		{
			vector start = m_aPath[index];
			vector span = m_aPath[index + 1] - start;
			float t = Math.Clamp(vector.Dot(localTarget - start, span) / Math.Max(0.000001, span.LengthSq()), 0, 1);
			vector candidate = start + span * t;
			float distance = vector.DistanceSq(localTarget, candidate);
			if (distance < best)
			{
				best = distance;
				nearest = candidate;
			}
		}
		return m_Owner.CoordToParent(nearest);
	}

	void UpdateVisibility(vector camera)
	{
		bool visible = m_Owner && !m_Owner.IsDeleted() && vector.DistanceSq(camera, m_Owner.GetOrigin()) < 40 * 40;
		if (visible && m_aSegments.IsEmpty())
		{
			PhysicsRopeSimulation curve = new PhysicsRopeSimulation();
			curve.Init(vector.Zero, m_aPath.Count(), 1, 1);
			foreach (int index, vector point : m_aPath)
				curve.SetNodePosition(index, point);
			UpdateVisuals(curve, m_Prefab, null);
			// Keep authored local poses, independent of the boat's interpolated world pose.
			foreach (IEntity segment : m_aSegments)
			{
				vector transform[4];
				segment.GetTransform(transform);
				m_Owner.AddChild(segment, -1, EAddChildFlags.AUTO_TRANSFORM);
				segment.SetLocalTransform(transform);
			}
		}
		if (visible == m_bVisible)
			return;
		m_bVisible = visible;
		foreach (IEntity piece : m_aSegments)
		{
			if (!piece || piece.IsDeleted())
				continue;
			if (visible)
				piece.SetFlags(EntityFlags.VISIBLE, false);
			else
				piece.ClearFlags(EntityFlags.VISIBLE, false);
		}
	}

	void ~PM_TieOffWrap()
	{
		Destroy();
	}
}
