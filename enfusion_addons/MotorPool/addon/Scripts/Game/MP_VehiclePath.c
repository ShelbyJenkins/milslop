[BaseContainerProps()]
class MP_VehiclePath
{
	[Attribute("0", UIWidgets.EditBox, "Delay in seconds after navigation starts: once the pilot is seated, or at spawn when uncrewed.", params: "0 inf 0.1")]
	float m_fStartTime;

	[Attribute("", UIWidgets.EditBox, "Name of the spline or polyline to follow, placed anywhere in the world. The vehicle runs an open path from its first point, and round a closed one (Is Closed) from its nearest point. The navigator's Stop At End controls arrival on an open path.")]
	string m_sPath;

	[Attribute("0", UIWidgets.EditBox, "Stop time in seconds after navigation starts. 0 disables the timer.", params: "0 inf 0.1")]
	float m_fStopTime;

	[Attribute("20", UIWidgets.EditBox, "Scripted speed along the path in km/h. Native AI chooses its own speed on ground waypoints.", params: "1 300 1")]
	float m_fSpeed;

	//! The path in world space and the distance along it to each point, measured level.
	ref array<vector> m_aPoints = {};
	ref array<float> m_aDistances = {};
	ref array<float> m_aSpeeds = {};
	ref array<float> m_aThrottles = {};
	bool m_bClosed;
	//! Whether the vehicle is stopping at the end of an open path, and whether it has stopped there.
	bool m_bBraking;
	bool m_bEnded;
	//! Metres the vehicle has come along the path, laps included; -1 until it joins the path.
	float m_fProgress = -1;
	//! Upcoming slower leg whose braking has already begun.
	int m_iSlowPoint = -1;
	float m_fSlowDistance;

	//! Reads the named spline or polyline: its points in world space, back to the first on a closed
	//! shape, and the distance along it to each, measured level.
	//! \return what keeps the path from being followed; empty when it can be
	string ReadPath(BaseWorld world)
	{
		m_iSlowPoint = -1;
		m_aPoints.Clear();
		m_aDistances.Clear();
		m_aSpeeds.Clear();
		m_aThrottles.Clear();
		ShapeEntity shape;
		if (!m_sPath.IsEmpty()) shape = ShapeEntity.Cast(world.FindEntityByName(m_sPath));
		if (!shape)
			return string.Format("no spline/polyline '%1' was found", m_sPath);

		shape.GenerateTesselatedShape(m_aPoints);
		m_bClosed = shape.IsClosed();
		// A closed spline already ends on its first point; a closed polyline does not.
		if (m_bClosed && !m_aPoints.IsEmpty() && !SplineShapeEntity.Cast(shape))
			m_aPoints.Insert(m_aPoints[0]);
		if (m_aPoints.Count() < 2)
			return string.Format("'%1' needs two points", m_sPath);

		vector transform[4];
		shape.GetWorldTransform(transform);
		m_aPoints[0] = m_aPoints[0].Multiply4(transform);
		m_aDistances.Insert(0);
		for (int index = 1; index < m_aPoints.Count(); index++)
		{
			m_aPoints[index] = m_aPoints[index].Multiply4(transform);
			m_aDistances.Insert(m_aDistances[index - 1] + vector.DistanceXZ(m_aPoints[index - 1], m_aPoints[index]));
		}
		if (GetLength() < 1)
			return string.Format("'%1' is shorter than a metre", m_sPath);

		return string.Empty;
	}

	//! Takes an open path of world points from a consumer, such as a race's remaining checkpoints,
	//! instead of reading the named shape.
	//! \return what keeps the path from being followed; empty when it can be
	string SetPoints(notnull array<vector> points)
	{
		m_iSlowPoint = -1;
		m_aPoints.Copy(points);
		m_aSpeeds.Clear();
		m_aThrottles.Clear();
		m_aDistances.Clear();
		m_bClosed = false;
		if (m_aPoints.Count() < 2)
			return "a supplied path needs two points";

		m_aDistances.Insert(0);
		for (int index = 1; index < m_aPoints.Count(); index++)
			m_aDistances.Insert(m_aDistances[index - 1] + vector.DistanceXZ(m_aPoints[index - 1], m_aPoints[index]));
		if (GetLength() < 1)
			return "a supplied path is shorter than a metre";

		return string.Empty;
	}

	float SpeedAtProgress()
	{
		if (m_aSpeeds.Count() != m_aPoints.Count()) return m_fSpeed;
		float distance = Math.Max(0, m_fProgress);
		if (m_bClosed) distance = Math.Repeat(distance, GetLength());
		return m_aSpeeds[SegmentAt(distance)];
	}

	float ThrottleAtProgress()
	{
		if (m_aThrottles.Count() != m_aPoints.Count()) return 0;
		float distance = Math.Max(0, m_fProgress);
		if (m_bClosed) distance = Math.Repeat(distance, GetLength());
		return m_aThrottles[SegmentAt(distance)];
	}

	bool HasPassed(float distance, vector position)
	{
		if (m_fProgress < distance) return false;
		// Joining an open path initializes progress to zero even while approaching its start.
		if (!m_bClosed && distance == 0 && m_fProgress == 0)
			return vector.DotXZ(position - m_aPoints[0], m_aPoints[1] - m_aPoints[0]) >= 0;
		return true;
	}

	float DistanceAtPosition(vector position)
	{
		float best;
		float nearest = float.MAX;
		for (int segment = 0; segment < m_aPoints.Count() - 1; segment++)
		{
			float distanceSq;
			float distance = Project(segment, position, distanceSq);
			if (distanceSq >= nearest) continue;
			nearest = distanceSq;
			best = distance;
		}
		return best;
	}

	float GetLength()
	{
		return m_aDistances[m_aDistances.Count() - 1];
	}

	//! Join an open path at its first point, or a closed path at its nearest point.
	void Join(vector position)
	{
		m_fProgress = 0;
		if (!m_bClosed) return;

		float nearest = float.MAX;
		for (int segment = 0; segment < m_aPoints.Count() - 1; segment++)
		{
			float distanceSq;
			float along = Project(segment, position, distanceSq);
			if (distanceSq < nearest)
			{
				nearest = distanceSq;
				m_fProgress = along;
			}
		}
	}

	//! Moves the progress on to the vehicle's nearest point of the path within a search distance past
	//! it. Progress never goes back, so a path that crosses or doubles back is followed in order.
	void Advance(vector position, float search)
	{
		int last = m_aPoints.Count() - 2;
		float lap;
		if (m_bClosed)
			lap = m_fProgress - Math.Repeat(m_fProgress, GetLength());

		int segment = SegmentAt(m_fProgress - lap);
		float nearest = float.MAX;
		float best = m_fProgress;
		while (lap + m_aDistances[segment] <= m_fProgress + search)
		{
			float distanceSq;
			float along = lap + Project(segment, position, distanceSq);
			if (distanceSq < nearest)
			{
				nearest = distanceSq;
				best = along;
			}

			if (segment < last)
			{
				segment++;
			}
			else if (m_bClosed)
			{
				segment = 0;
				lap += GetLength();
			}
			else
			{
				break;
			}
		}
		m_fProgress = Math.Max(m_fProgress, best);
	}

	//! Continue along the final heading when an open route has no endpoint stop.
	vector TargetAhead(vector position, float lookAhead, bool stopAtEnd)
	{
		if (m_bClosed || stopAtEnd) return PointAt(m_fProgress + lookAhead);
		int last = m_aPoints.Count() - 1;
		int previous = last - 1;
		while (previous > 0 && vector.DistanceSqXZ(m_aPoints[last], m_aPoints[previous]) < 0.000001) previous--;
		vector direction = m_aPoints[last] - m_aPoints[previous];
		direction[1] = 0;
		direction.Normalize();
		if (m_fProgress >= m_aDistances[previous])
			m_fProgress = Math.Max(m_fProgress, GetLength() + vector.DotXZ(position - m_aPoints[last], direction));
		return PointAhead(m_fProgress + lookAhead, stopAtEnd);
	}

	vector PointAhead(float distance, bool stopAtEnd)
	{
		if (m_bClosed || stopAtEnd || distance <= GetLength()) return PointAt(distance);
		int last = m_aPoints.Count() - 1;
		int previous = last - 1;
		while (previous > 0 && vector.DistanceSqXZ(m_aPoints[last], m_aPoints[previous]) < 0.000001) previous--;
		return m_aPoints[last] + (m_aPoints[last] - m_aPoints[previous]).Normalized() * (distance - GetLength());
	}

	//! The point a distance along the path, round again on a closed path and held at the ends of an open one.
	vector PointAt(float distance)
	{
		if (m_bClosed)
			distance = Math.Repeat(distance, GetLength());
		else
			distance = Math.Clamp(distance, 0, GetLength());

		int segment = SegmentAt(distance);
		float span = m_aDistances[segment + 1] - m_aDistances[segment];
		float share;
		if (span > 0)
			share = (distance - m_aDistances[segment]) / span;

		return vector.Lerp(m_aPoints[segment], m_aPoints[segment + 1], share);
	}

	//! Signed heading change per metre along the sampled route.
	float CurvatureAt(float distance, float span)
	{
		vector incoming = PointAt(distance) - PointAt(distance - span);
		vector outgoing = PointAt(distance + span) - PointAt(distance);
		float length = (incoming.Length() + outgoing.Length()) * 0.5;
		if (incoming.LengthSq() < 0.001 || outgoing.LengthSq() < 0.001 || length < 0.1) return 0;
		return Math.Atan2(incoming[2] * outgoing[0] - incoming[0] * outgoing[2], vector.DotXZ(incoming, outgoing)) / length;
	}

	//! The distance along the path to the point of a segment nearest a position, seen from above.
	protected float Project(int segment, vector position, out float distanceSq)
	{
		vector start = m_aPoints[segment];
		vector end = m_aPoints[segment + 1];
		float x = end[0] - start[0];
		float z = end[2] - start[2];
		float share;
		if (x != 0 || z != 0)
			share = Math.Clamp(((position[0] - start[0]) * x + (position[2] - start[2]) * z) / (x * x + z * z), 0, 1);

		distanceSq = vector.DistanceSqXZ(position, start + (end - start) * share);
		return m_aDistances[segment] + share * (m_aDistances[segment + 1] - m_aDistances[segment]);
	}

	//! The segment that holds a distance along the path.
	int SegmentAt(float distance)
	{
		int first;
		int last = m_aDistances.Count() - 2;
		while (first < last)
		{
			int middle = first + (last - first) / 2;
			if (distance < m_aDistances[middle + 1]) last = middle;
			else first = middle + 1;
		}
		return last;
	}
}

//! Motion sampled by the live controller or integrated by the editor preview.
class MP_VehicleRouteState
{
	vector Position;
	float Heading;
	float Surge;
	float Sway;
	float Yaw;
	float Seconds;
	bool Pivoting;
	bool Manoeuvring;
	bool PoweringTurn;
}
