//! A deterministic, downward-bowed visual path between a mooring mouth and anchor.
//! The owning mooring component applies force; this shape only positions a cable.
class PM_MooringCableShape
{
	static const int NEWTON_STEPS = 3;
	//! The belly sits nearer the mouth, so changing slack affects the cable
	//! close to its attachment. A half-span peak shifts more of that change away.
	static const float PEAK_FRACTION = 0.4;

	//! Arc height for a two-piece quadratic bow whose smooth arc has the requested length.
	//! This is cheap enough for socket aiming several times per frame. Zero means
	//! the endpoints have pulled the cable taut.
	static float SolveSag(vector mouth, vector anchor, float restLength, out vector sagDirection)
	{
		vector chord = anchor - mouth;
		float distance = chord.Length();
		sagDirection = SagDirection(chord, distance);
		if (restLength <= distance + 0.0001)
			return 0;
		if (distance < 0.0001)
			return 0.5 * restLength;

		// A shallow bow is longer than its chord by sag^2 / (1.5 distance peak (1 - peak)), which
		// inverts directly. That start is already close for ordinary slack; Newton steps on the
		// exact length finish it, and carry a deep bow the rest of the way.
		float sag = Math.Sqrt(1.5 * (restLength - distance) * distance * PEAK_FRACTION * (1 - PEAK_FRACTION));
		for (int step = 0; step < NEWTON_STEPS; step++)
		{
			float length;
			float slope;
			ArcLengthAndSlope(distance, sag, length, slope);
			float error = length - restLength;
			if (Math.AbsFloat(error) < 0.0001 || slope <= 0)
				break;
			sag = Math.Clamp(sag - error / slope, 0, restLength);
		}
		return sag;
	}

	//! Use the rope's actual node count here so its visible segments sum to the
	//! rest length, rather than an approximation of a smooth curve's arc length.
	static float SolveSagForSegments(vector mouth, vector anchor, float restLength, int segmentCount, out vector sagDirection)
	{
		float sag = SolveSag(mouth, anchor, restLength, sagDirection);
		if (sag <= 0 || segmentCount < 2)
			return 0;

		float distance = vector.Distance(mouth, anchor);
		// The displayed polyline is a little shorter than the smooth arc. Two
		// bounded Newton corrections remove that difference for this node count.
		for (int step = 0; step < 2; step++)
		{
			float length;
			float slope;
			PolylineLengthAndSlope(distance, sag, segmentCount, length, slope);
			if (slope < 0.0001)
				break;
			sag = Math.Clamp(sag + (restLength - length) / slope, 0, restLength);
		}
		return sag;
	}

	//! t=0 is the socket mouth and t=1 is the anchor. The bow vanishes at both
	//! endpoints, peaks nearer the mouth, and remains perpendicular to the chord.
	static vector Sample(vector mouth, vector anchor, vector sagDirection, float sag, float t)
	{
		t = Math.Clamp(t, 0, 1);
		return mouth + (anchor - mouth) * t + sagDirection * (sag * Bow(t));
	}

	//! Two parabolas meet with a horizontal tangent at the belly.
	protected static float Bow(float t)
	{
		if (t <= PEAK_FRACTION)
		{
			float u = t / PEAK_FRACTION;
			return u * (2 - u);
		}
		float u = (t - PEAK_FRACTION) / (1 - PEAK_FRACTION);
		return 1 - u * u;
	}

	//! Direction in which the cable leaves the socket. This is the derivative of
	//! Sample at the mouth, with the same gravity and vertical-span fallback.
	static vector MouthTangent(vector mouth, vector anchor, float restLength)
	{
		vector sagDirection;
		float sag = SolveSag(mouth, anchor, restLength, sagDirection);
		vector tangent = anchor - mouth + sagDirection * (2 * sag / PEAK_FRACTION);
		if (tangent.LengthSq() < 0.000001)
			return Vector(0, -1, 0);
		tangent.Normalize();
		return tangent;
	}

	//! Project gravity into the plane normal to the span. An exactly vertical
	//! span has no preferred hanging plane, so bow it toward a fixed world axis.
	protected static vector SagDirection(vector chord, float distance)
	{
		vector down = Vector(0, -1, 0);
		if (distance < 0.0001)
			return down;

		vector along = chord / distance;
		vector direction = down - along * vector.Dot(down, along);
		if (direction.LengthSq() < 0.000001)
			direction = Vector(1, 0, 0) - along * along[0];
		direction.Normalize();
		return direction;
	}

	//! Each half is a quadratic with a linearly changing slope. Integrating
	//! both halves gives the exact smooth length used by the socket aim, and
	//! its derivative with respect to sag for the Newton steps.
	protected static void ArcLengthAndSlope(float distance, float sag, out float length, out float slope)
	{
		float firstLength;
		float firstSlope;
		float secondLength;
		float secondSlope;
		ArcPieceAndSlope(distance, 2 * sag / PEAK_FRACTION, firstLength, firstSlope);
		ArcPieceAndSlope(distance, 2 * sag / (1 - PEAK_FRACTION), secondLength, secondSlope);
		length = PEAK_FRACTION * firstLength + (1 - PEAK_FRACTION) * secondLength;
		slope = 2 * (firstSlope + secondSlope);
	}

	//! Below a k of a twentieth of the span, the exact derivative is a small difference of two
	//! large terms and loses its float precision, so its series stands in.
	protected static void ArcPieceAndSlope(float distance, float k, out float length, out float slope)
	{
		if (k <= 0)
		{
			length = distance;
			slope = 0;
			return;
		}

		float ratio = k / distance;
		if (ratio < 0.05)
		{
			// The logarithmic expression loses the tiny excess of a near-vertical
			// slack cable. Evaluate both length and derivative with their series.
			float squared = ratio * ratio;
			length = distance * (1 + squared / 6 - squared * squared / 40 + squared * squared * squared / 112);
			slope = ratio * (1.0 / 3 - squared / 10 + 3 * squared * squared / 56);
			return;
		}
		float diagonal = Math.Sqrt(distance * distance + k * k);
		float asinh = Math.Log((k + diagonal) / distance);
		length = 0.5 * (diagonal + distance * distance * asinh / k);
		slope = 0.5 * (diagonal / k - distance * distance * asinh / (k * k));
	}

	//! Exact length and derivative of the displayed polyline for this bow.
	protected static void PolylineLengthAndSlope(float distance, float sag, int segmentCount, out float length, out float slope)
	{
		float excess;
		slope = 0;
		for (int index = 0; index < segmentCount; index++)
		{
			float deltaBow = Bow((index + 1.0) / segmentCount) - Bow(index / (segmentCount * 1.0));
			float rise = sag * deltaBow;
			float span = distance / segmentCount;
			float segment = Math.Sqrt(span * span + rise * rise);
			// Sum just the excess over the chord, avoiding repeated rounding of
			// the much larger straight span when slack is only a fraction of a mm.
			if (segment + span > 0)
				excess += rise * rise / (segment + span);
			if (segment > 0.000001)
				slope += rise * deltaBow / segment;
		}
		length = distance + excess;
	}
}
