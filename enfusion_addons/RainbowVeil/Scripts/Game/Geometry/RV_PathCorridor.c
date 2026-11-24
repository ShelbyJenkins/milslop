// The closed outline of a path zone: an open line with a wall Half Width either
// side and a flat wall across each end. Outside a bend the wall is an arc around
// the line point; inside a tight bend it cuts the corner. Where two stretches of
// the line come close, each wall pulls in until it stands two gaps nearer its
// own stretch than the other, which leaves both the room their outer walls
// need. A bay adds a strip of ground beside the line.
class RV_PathCorridor
{
	// Metres each wall keeps beyond the minimum outer wall offset and half the
	// snap gap, for corner rounding and the straight wall between two stations.
	protected static const float GAP_MARGIN = 0.5;
	// Within one bend, a stretch narrows a wall only from within 45 degrees of
	// the wall's normal.
	protected static const float FACING_COSINE = 0.7071;
	// Within a bend, only a stretch within 15 degrees of square holds a gap open.
	protected static const float SQUARE_COSINE = 0.9659;
	protected static const float STATION_STEP = 10;
	// A line point is judged just before and just after itself.
	protected static const float VERTEX_NUDGE = 0.05;
	// Outside a bend the wall is an arc in steps no larger than this.
	protected static const float FAN_DEGREES = 15;
	// Two positions belong to one bend within this many minimum-plus-gap widths
	// along the line, or this many half widths when that is more.
	protected static const float BEND_GAP_FACTOR = 8;
	protected static const float BEND_WIDTH_FACTOR = 5;
	protected static const float COVER_SLACK = 0.1;
	protected static const float WELD = 0.5;
	// A bay's strip starts this far behind the line.
	protected static const float BAY_ROOT = 0.5;

	protected static const int FULL = 0;
	protected static const int MERGED = 1;
	protected static const int REFUSED = 2;

	protected ref array<vector> m_aPoints = {};
	protected ref array<vector> m_aDirections = {};
	protected ref array<float> m_aLengths = {};
	protected ref array<float> m_aStarts = {};
	protected float m_fHalfWidth;
	protected float m_fMinimum;
	protected float m_fGap;
	protected float m_fBendDistance;
	protected string m_sFailure;

	// The left wall forward, then the right wall back. minimumOuterOffset is the
	// least room each wall leaves for its outer wall. A stretch left narrower
	// than minimumHalfWidth fails with the line points either side of both
	// stretches and the place.
	static bool Build(notnull array<vector> line, float halfWidth, float minimumHalfWidth, float minimumOuterOffset,
		notnull array<vector> outline, out string failure)
	{
		outline.Clear();
		RV_PathCorridor corridor = new RV_PathCorridor();
		bool built = corridor.BuildOutline(line, halfWidth, minimumHalfWidth, minimumOuterOffset, outline, failure);
		if (!built)
			outline.Clear();
		return built;
	}

	// Joins a bay to the outline: a strip halfWidth either side of the way from
	// the nearest point of the line to position, reaching halfWidth past it. A
	// bay inside the corridor changes nothing.
	static bool AddBay(notnull array<vector> outline, notnull array<vector> line, vector position, float halfWidth,
		out string failure)
	{
		failure = "";
		float distance = -1;
		vector joint;
		float fraction;
		for (int segment = 0; segment < line.Count() - 1; segment++)
		{
			if (vector.DistanceXZ(line[segment], line[segment + 1]) <= 0.001)
				continue;
			vector nearest = Nearest(position, line[segment], line[segment + 1], fraction);
			float away = vector.DistanceXZ(position, nearest);
			if (distance < 0 || away < distance)
			{
				distance = away;
				joint = nearest;
			}
		}
		if (distance < 0.01)
			return true;

		// The strip starts behind the line, so that at an end of the line its
		// near edge is not the flat wall there.
		vector along = position - joint;
		along[1] = 0;
		along = along * (1 / distance);
		vector across = LeftOf(along);
		float reach = distance + halfWidth;
		vector ring[4];
		ring[0] = joint + across * halfWidth - along * BAY_ROOT;
		ring[1] = joint + across * halfWidth + along * reach;
		ring[2] = joint - across * halfWidth + along * reach;
		ring[3] = joint - across * halfWidth - along * BAY_ROOT;

		// Start the outline far from the bay, so the wall the bay replaces
		// does not run through its first point.
		int count = outline.Count();
		int farthest;
		float farthestDistance = -1;
		foreach (int index, vector point : outline)
		{
			float fromJoint = vector.DistanceXZ(point, joint);
			if (fromJoint > farthestDistance)
			{
				farthestDistance = fromJoint;
				farthest = index;
			}
		}
		array<vector> turned = {};
		for (int turn = 0; turn < count; turn++)
			turned.Insert(outline[(farthest + turn) % count]);

		// Where the strip's edges cross the walls.
		array<float> ringCrossings = {};
		array<float> wallCrossings = {};
		float ringFraction;
		float wallFraction;
		for (int side = 0; side < 4; side++)
		{
			int nextCorner = (side + 1) % 4;
			for (int edge = 0; edge < count; edge++)
			{
				if (!CrossSegments(ring[side], ring[nextCorner], turned[edge], turned[(edge + 1) % count], ringFraction, wallFraction))
					continue;
				ringCrossings.Insert(side + ringFraction);
				wallCrossings.Insert(edge + wallFraction);
			}
		}
		RV_LoopSegmentIndex walls = RV_LoopSegmentIndex.FromLoop(turned);
		if (ringCrossings.IsEmpty() && walls && walls.IsPointInside(ring[1]))
			return true;
		if (!walls || ringCrossings.Count() != 2)
		{
			failure = string.Format("path_bay_crosses_the_walls_%1_times", ringCrossings.Count());
			return false;
		}
		int leaving;
		if (ringCrossings[1] < ringCrossings[0])
			leaving = 1;
		int entering = 1 - leaving;

		// The crossings split the strip's edge in two. The part outside the
		// corridor joins the outline, from where it leaves to where it comes back.
		float from = ringCrossings[leaving];
		float to = ringCrossings[entering];
		bool outside = !walls.IsPointInside(RingPoint(ring, (from + to) * 0.5));
		if (outside == !walls.IsPointInside(RingPoint(ring, (from + to) * 0.5 + 2)))
		{
			failure = "path_bay_touches_the_walls";
			return false;
		}
		if (!outside)
		{
			leaving = entering;
			entering = 1 - leaving;
			from = to;
			to = ringCrossings[entering] + 4;
		}
		array<vector> jut = {};
		jut.Insert(RingPoint(ring, from));
		int corner = Math.Floor(from);
		corner++;
		// The fraction on the left: a whole number there would compare as whole numbers.
		while (to > corner)
		{
			int cornerIndex = corner % 4;
			jut.Insert(ring[cornerIndex]);
			corner++;
		}
		jut.Insert(RingPoint(ring, to));
		float first = wallCrossings[leaving];
		float last = wallCrossings[entering];
		if (first > last)
		{
			first = wallCrossings[entering];
			last = wallCrossings[leaving];
			array<vector> reversed = {};
			for (int back = jut.Count() - 1; back >= 0; back--)
				reversed.Insert(jut[back]);
			jut = reversed;
		}
		int firstEdge = Math.Floor(first);
		int lastEdge = Math.Floor(last);

		// The wall under a bay is about as long as the bay is wide. More means
		// the strip came back through another stretch's wall.
		float replaced;
		vector walked = jut[0];
		for (int under = firstEdge + 1; under <= lastEdge; under++)
		{
			replaced += vector.DistanceXZ(walked, turned[under]);
			walked = turned[under];
		}
		replaced += vector.DistanceXZ(walked, jut[jut.Count() - 1]);
		if (replaced > halfWidth * 6 + 10)
		{
			failure = "path_bay_reaches_another_stretch";
			return false;
		}

		outline.Clear();
		for (int before = 0; before <= firstEdge; before++)
			outline.Insert(turned[before]);
		foreach (vector jutPoint : jut)
		{
			jutPoint[1] = joint[1];
			outline.Insert(jutPoint);
		}
		for (int after = lastEdge + 1; after < count; after++)
			outline.Insert(turned[after]);
		return true;
	}

	protected bool BuildOutline(notnull array<vector> line, float halfWidth, float minimumHalfWidth, float minimumOuterOffset,
		notnull array<vector> outline, out string failure)
	{
		failure = "";
		foreach (vector point : line)
		{
			if (m_aPoints.IsEmpty() || vector.DistanceXZ(m_aPoints[m_aPoints.Count() - 1], point) > 0.001)
				m_aPoints.Insert(point);
		}
		if (m_aPoints.Count() < 2 || halfWidth <= 0)
		{
			failure = "path_needs_two_distinct_points_and_positive_half_width";
			return false;
		}

		m_fHalfWidth = halfWidth;
		m_fMinimum = Math.Min(minimumHalfWidth, halfWidth);
		m_fGap = minimumOuterOffset + RV_BoundaryCurtainGeometry.RV_SNAP_GAP * 0.5 + GAP_MARGIN;
		m_fBendDistance = Math.Max(BEND_GAP_FACTOR * (m_fMinimum + m_fGap), BEND_WIDTH_FACTOR * halfWidth);
		float travelled;
		for (int i = 0; i < m_aPoints.Count() - 1; i++)
		{
			vector direction = m_aPoints[i + 1] - m_aPoints[i];
			direction[1] = 0;
			float length = direction.Length();
			m_aStarts.Insert(travelled);
			m_aLengths.Insert(length);
			m_aDirections.Insert(direction * (1 / length));
			travelled += length;
		}
		m_aStarts.Insert(travelled);

		array<vector> left = {};
		array<vector> right = {};
		if (!BuildWall(1, left) || !BuildWall(-1, right))
		{
			failure = m_sFailure;
			return false;
		}
		outline.InsertAll(left);
		for (int back = right.Count() - 1; back >= 0; back--)
			outline.Insert(right[back]);
		return true;
	}

	// The half width allowed on one side of a position on the line: the full
	// half width, pulled in where another stretch leaves less room. MERGED marks
	// a position inside a bend too tight for a gap; REFUSED sets the failure.
	protected int SideWidth(vector position, float travel, vector normal, int segment, out float width)
	{
		width = m_fHalfWidth;
		int state = FULL;
		bool curving;
		float limit;
		float fraction;
		for (int other = 0; other < m_aDirections.Count(); other++)
		{
			vector from = m_aPoints[other];
			vector direction = m_aDirections[other];
			float span = m_aLengths[other];
			// The part of this segment within one bend of the position, as
			// lengths along it.
			float nearFrom = Math.Max(0, travel - m_fBendDistance - m_aStarts[other]);
			float nearTo = Math.Min(span, travel + m_fBendDistance - m_aStarts[other]);
			for (int part = 0; part < 2; part++)
			{
				float farFrom = 0;
				float farTo = Math.Min(span, nearFrom);
				if (part == 1)
				{
					farFrom = Math.Max(0, nearTo);
					farTo = span;
				}
				if (farTo - farFrom <= 0.001)
					continue;
				// Another stretch: the wall stays two gaps nearer its own
				// line than that one, whichever way it faces, so the two
				// walls stand two gaps apart.
				limit = FitWidth(position, normal, from + direction * farFrom, from + direction * farTo);
				if (limit < m_fMinimum)
				{
					m_sFailure = string.Format("path_stretches_too_close:points_%1_%2_and_%3_%4:world=%5", segment, segment + 1, other,
						other + 1, position);
					return REFUSED;
				}
				if (limit < width)
				{
					width = limit;
					curving = false;
				}
			}
			if (nearTo - nearFrom <= 0.001)
				continue;

			// The same bend: only what the wall faces counts, at its nearest point.
			vector nearStart = from + direction * nearFrom;
			vector nearEnd = from + direction * nearTo;
			vector toward = Nearest(position, nearStart, nearEnd, fraction) - position;
			toward[1] = 0;
			float distance = toward.Length();
			float facing = DotXZ(toward, normal);
			if (distance < 0.000001 || facing < FACING_COSINE * distance)
				continue;
			limit = FitWidth(position, normal, nearStart, nearEnd);
			if (limit < m_fMinimum)
				state = MERGED;
			else if (limit < width)
			{
				width = limit;
				// The curving part of a bend faces itself at a slant; it
				// merges rather than narrows.
				curving = facing < SQUARE_COSINE * distance;
			}
		}
		if (curving)
			state = MERGED;
		return state;
	}

	// The widest a wall may stand from position along normal and still be two
	// gaps nearer its own line than the stretch between from and to. Below zero
	// when the position itself is too near that stretch.
	protected float FitWidth(vector position, vector normal, vector from, vector to)
	{
		float fraction;
		if (vector.DistanceXZ(Nearest(position, from, to, fraction), position) - m_fHalfWidth * 2 - m_fGap * 2 >= 0
			|| SpareRoom(position, normal, from, to, m_fHalfWidth) >= 0)
			return m_fHalfWidth;
		if (SpareRoom(position, normal, from, to, 0) < 0)
			return -1;
		float low;
		float high = m_fHalfWidth;
		for (int step = 0; step < 20; step++)
		{
			float middle = (low + high) * 0.5;
			if (SpareRoom(position, normal, from, to, middle) >= 0)
				low = middle;
			else
				high = middle;
		}
		return low;
	}

	// How much nearer than two gaps a wall at width would stand to its own line
	// than to the stretch between from and to.
	protected float SpareRoom(vector position, vector normal, vector from, vector to, float width)
	{
		vector point = position + normal * width;
		float fraction;
		return vector.DistanceXZ(Nearest(point, from, to, fraction), point) - width - m_fGap * 2;
	}

	// True when a wall point lies inside the corridor beside some piece of the
	// line. Beyond a piece's end the corner built there decides, so only a
	// point square to the piece counts.
	protected bool Covered(vector point)
	{
		for (int other = 0; other < m_aDirections.Count(); other++)
		{
			float fraction;
			vector nearest = Nearest(point, m_aPoints[other], m_aPoints[other + 1], fraction);
			vector toward = point - nearest;
			toward[1] = 0;
			float distance = toward.Length();
			if (distance >= m_fHalfWidth - COVER_SLACK || fraction <= 0 || fraction >= 1)
				continue;
			vector normal = LeftOf(m_aDirections[other]);
			if (DotXZ(toward, normal) < 0)
				normal = normal * -1.0;
			float width;
			int state = SideWidth(nearest, m_aStarts[other] + fraction * m_aLengths[other], normal, other, width);
			if (state == REFUSED)
				return false;
			if (state != FULL)
				width = m_fHalfWidth;
			if (distance < width - COVER_SLACK)
				return true;
		}
		return false;
	}

	// One wall, on the left of travel when side is 1 and on the right when -1.
	protected bool BuildWall(float side, notnull array<vector> wall)
	{
		int count = m_aPoints.Count();
		array<vector> rawPoints = {};
		array<vector> rawDirections = {};
		array<float> rawTravels = {};
		array<int> rawSegments = {};
		vector normal;
		vector inPoint;
		vector outPoint;
		vector corner;
		float inWidth;
		float outWidth;
		float width;
		int state;
		for (int i = 0; i < count; i++)
		{
			vector incoming = m_aDirections[Math.Max(i - 1, 0)];
			vector outgoing = m_aDirections[Math.Min(i, count - 2)];
			// The line point itself, judged on each of its two segments.
			bool hasIn = false;
			bool hasOut = false;
			if (i > 0)
			{
				normal = LeftOf(incoming) * side;
				state = SideWidth(m_aPoints[i] - incoming * VERTEX_NUDGE, m_aStarts[i] - VERTEX_NUDGE, normal, i - 1, inWidth);
				if (state == REFUSED)
					return false;
				hasIn = state == FULL;
				inPoint = m_aPoints[i] + normal * inWidth;
			}
			if (i < count - 1)
			{
				normal = LeftOf(outgoing) * side;
				state = SideWidth(m_aPoints[i] + outgoing * VERTEX_NUDGE, m_aStarts[i] + VERTEX_NUDGE, normal, i, outWidth);
				if (state == REFUSED)
					return false;
				hasOut = state == FULL;
				outPoint = m_aPoints[i] + normal * outWidth;
			}
			if (hasIn && hasOut && (incoming + outgoing).Length() <= 0.002)
			{
				m_sFailure = string.Format("path_reverses_at_point:%1:world=%2", i, m_aPoints[i]);
				return false;
			}

			if (side * CrossXZ(incoming, outgoing) < 0 && i > 0 && i < count - 1)
			{
				// Outside a bend the wall is an arc around the line point, so no
				// corner reaches past the width a facing stretch allowed for.
				// Each direction of the arc is judged on its own.
				if (hasIn)
				{
					rawPoints.Insert(inPoint);
					rawDirections.Insert(incoming);
					rawTravels.Insert(m_aStarts[i]);
					rawSegments.Insert(i - 1);
				}
				float turn = Math.Atan2(CrossXZ(incoming, outgoing), DotXZ(incoming, outgoing));
				float stepCount = Math.Ceil(Math.AbsFloat(turn) * Math.RAD2DEG / FAN_DEGREES);
				int steps = stepCount;
				vector base = LeftOf(incoming) * side;
				for (int step = 1; step < steps; step++)
				{
					float angle = turn * step / steps;
					float cosine = Math.Cos(angle);
					float sine = Math.Sin(angle);
					normal = Vector(base[0] * cosine - base[2] * sine, 0, base[0] * sine + base[2] * cosine);
					state = SideWidth(m_aPoints[i], m_aStarts[i], normal, i, width);
					if (state == REFUSED)
						return false;
					if (state != FULL)
						continue;
					rawPoints.Insert(m_aPoints[i] + normal * width);
					rawDirections.Insert(LeftOf(normal) * -side);
					rawTravels.Insert(m_aStarts[i]);
					rawSegments.Insert(i);
				}
				hasIn = false;
			}
			else if (hasIn && hasOut && Math.AbsFloat(inWidth - outWidth) < COVER_SLACK)
			{
				// Inside a bend with the same width either side of the point,
				// the two walls meet at their corner.
				if (Meet(inPoint, incoming, outPoint, outgoing, corner))
				{
					hasIn = false;
					outPoint = corner;
				}
				else
					hasOut = false;
			}
			else if (i > 0 && i < count - 1)
			{
				// Inside a bend whose two walls differ in width, the stations
				// either side decide the corner.
				hasIn = false;
				hasOut = false;
			}
			if (hasIn)
			{
				rawPoints.Insert(inPoint);
				rawDirections.Insert(incoming);
				rawTravels.Insert(m_aStarts[i]);
				rawSegments.Insert(i - 1);
			}
			if (hasOut)
			{
				rawPoints.Insert(outPoint);
				rawDirections.Insert(outgoing);
				rawTravels.Insert(m_aStarts[i]);
				rawSegments.Insert(i);
			}
			if (i == count - 1)
				break;

			// Stations along the segment that leaves this point.
			float pieceCount = Math.Ceil(m_aLengths[i] / STATION_STEP);
			int pieces = Math.Min(pieceCount, 100);
			normal = LeftOf(outgoing) * side;
			for (int piece = 1; piece < pieces; piece++)
			{
				float stationTravel = m_aLengths[i] * piece / pieces;
				vector station = m_aPoints[i] + outgoing * stationTravel;
				state = SideWidth(station, m_aStarts[i] + stationTravel, normal, i, width);
				if (state == REFUSED)
					return false;
				if (state != FULL)
					continue;
				rawPoints.Insert(station + normal * width);
				rawDirections.Insert(outgoing);
				rawTravels.Insert(m_aStarts[i] + stationTravel);
				rawSegments.Insert(i);
			}
		}

		// Keep the points on the corridor's edge.
		array<vector> kept = {};
		array<vector> keptDirections = {};
		array<int> gaps = {};
		int dropped;
		float fraction;
		vector nearest;
		foreach (int rawIndex, vector rawPoint : rawPoints)
		{
			// A wall point this close to a far stretch leaves no room for
			// what the two build between them.
			for (int other = 0; other < m_aDirections.Count(); other++)
			{
				nearest = Nearest(rawPoint, m_aPoints[other], m_aPoints[other + 1], fraction);
				if (vector.DistanceXZ(nearest, rawPoint) < m_fGap * 2 + m_fMinimum - COVER_SLACK
					&& Math.AbsFloat(m_aStarts[other] + fraction * m_aLengths[other] - rawTravels[rawIndex]) > m_fBendDistance)
				{
					m_sFailure = string.Format("path_stretches_too_close:points_%1_%2_and_%3_%4:world=%5",
						rawSegments[rawIndex], rawSegments[rawIndex] + 1, other, other + 1, rawPoint);
					return false;
				}
			}
			bool covered = Covered(rawPoint);
			if (!m_sFailure.IsEmpty())
				return false;
			if (covered)
			{
				dropped = 1;
				continue;
			}
			if (!kept.IsEmpty() && vector.DistanceXZ(rawPoint, kept[kept.Count() - 1]) < WELD)
				continue;
			kept.Insert(rawPoint);
			keptDirections.Insert(rawDirections[rawIndex]);
			gaps.Insert(dropped);
			dropped = 0;
		}
		if (kept.Count() < 2)
		{
			m_sFailure = "path_too_short_for_its_bends";
			return false;
		}

		// Where a run inside a bend dropped out, the walls either side of it
		// meet at their crossing. A true corner lies within a station or two
		// of both walls; the flanks of a gap cross far away.
		array<vector> joined = {};
		vector crossing;
		foreach (int keptIndex, vector keptPoint : kept)
		{
			if (gaps[keptIndex] == 1 && keptIndex > 0)
			{
				vector previous = kept[keptIndex - 1];
				vector before = keptDirections[keptIndex - 1];
				vector after = keptDirections[keptIndex];
				if (keptIndex > 1 && gaps[keptIndex - 1] == 0)
					before = previous - kept[keptIndex - 2];
				if (keptIndex + 1 < kept.Count() && gaps[keptIndex + 1] == 0)
					after = kept[keptIndex + 1] - keptPoint;
				if (Meet(previous, before, keptPoint, after, crossing)
					&& DotXZ(crossing - previous, before) >= 0 && DotXZ(keptPoint - crossing, after) >= 0)
				{
					float fromPrevious = vector.DistanceXZ(crossing, previous);
					float toPoint = vector.DistanceXZ(crossing, keptPoint);
					if (fromPrevious >= WELD && fromPrevious <= STATION_STEP * 2 && toPoint >= WELD && toPoint <= STATION_STEP * 2)
					{
						bool crossingCovered = Covered(crossing);
						if (!m_sFailure.IsEmpty())
							return false;
						if (!crossingCovered)
							joined.Insert(crossing);
					}
				}
			}
			joined.Insert(keptPoint);
		}

		// Drop the points that lie on the straight line between their neighbours.
		wall.Insert(joined[0]);
		for (int middle = 1; middle < joined.Count() - 1; middle++)
		{
			vector last = wall[wall.Count() - 1];
			vector offset = joined[middle] - last;
			vector span = joined[middle + 1] - last;
			offset[1] = 0;
			span[1] = 0;
			float spanLength = span.Length();
			if (offset.Length() < 0.01)
				continue;
			if (spanLength > 0.000001 && Math.AbsFloat(CrossXZ(offset, span)) / spanLength < 0.01
				&& DotXZ(offset, span) > 0 && DotXZ(joined[middle + 1] - joined[middle], span) > 0)
				continue;
			wall.Insert(joined[middle]);
		}
		if (vector.DistanceXZ(joined[joined.Count() - 1], wall[wall.Count() - 1]) >= 0.01)
			wall.Insert(joined[joined.Count() - 1]);
		return true;
	}

	// The point of the segment nearest a position, and how far along the segment it lies.
	protected static vector Nearest(vector position, vector from, vector to, out float fraction)
	{
		vector span = to - from;
		fraction = Math.Clamp(DotXZ(position - from, span) / DotXZ(span, span), 0, 1);
		return from + span * fraction;
	}

	// Where the line through first along firstDirection meets the line through second along secondDirection.
	protected static bool Meet(vector first, vector firstDirection, vector second, vector secondDirection, out vector meeting)
	{
		float denominator = CrossXZ(firstDirection, secondDirection);
		if (Math.AbsFloat(denominator) < 0.000001)
			return false;
		meeting = first + firstDirection * (CrossXZ(second - first, secondDirection) / denominator);
		return true;
	}

	// How far along each of two segments they cross, when they do.
	protected static bool CrossSegments(vector firstFrom, vector firstTo, vector secondFrom, vector secondTo,
		out float firstFraction, out float secondFraction)
	{
		vector first = firstTo - firstFrom;
		vector second = secondTo - secondFrom;
		float denominator = CrossXZ(first, second);
		if (Math.AbsFloat(denominator) < 0.000000001)
			return false;
		firstFraction = CrossXZ(secondFrom - firstFrom, second) / denominator;
		secondFraction = CrossXZ(secondFrom - firstFrom, first) / denominator;
		return firstFraction >= 0 && firstFraction <= 1 && secondFraction >= 0 && secondFraction < 1;
	}

	// The point a distance round a bay strip's four edges, one unit an edge.
	protected static vector RingPoint(vector ring[4], float distance)
	{
		while (distance >= 4)
			distance -= 4;
		int side = Math.Min(Math.Floor(distance), 3);
		int next = (side + 1) % 4;
		return ring[side] + (ring[next] - ring[side]) * (distance - side);
	}

	protected static vector LeftOf(vector direction)
	{
		return Vector(-direction[2], 0, direction[0]);
	}

	protected static float DotXZ(vector first, vector second)
	{
		return first[0] * second[0] + first[2] * second[2];
	}

	protected static float CrossXZ(vector first, vector second)
	{
		return first[0] * second[2] - first[2] * second[0];
	}
}
