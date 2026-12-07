// One interval between adjacent authored points. Speed curves are functions
// of time; integrate them so each change ends exactly at its world position.
class RV_StraightWallSegment
{
	float m_fStartDistance;
	float m_fStartTime;
	float m_fLength;
	float m_fStartSpeed;
	float m_fEndSpeed;
	float m_fDuration;
	RV_EStraightWallTransition m_eTransition;

	float GetSpeed(float seconds)
	{
		float fraction = Math.Clamp(seconds / m_fDuration, 0, 1);
		if (m_eTransition == RV_EStraightWallTransition.EASE_IN_RAMP) fraction *= fraction;
		return m_fStartSpeed + (m_fEndSpeed - m_fStartSpeed) * fraction;
	}

	float GetDistance(float seconds)
	{
		seconds = Math.Clamp(seconds, 0, m_fDuration);
		float fraction = seconds / m_fDuration;
		float ramp = fraction * 0.5;
		if (m_eTransition == RV_EStraightWallTransition.EASE_IN_RAMP) ramp = fraction * fraction / 3;
		return Math.Clamp(seconds * (m_fStartSpeed + (m_fEndSpeed - m_fStartSpeed) * ramp), 0, m_fLength);
	}

	float GetTime(float distance)
	{
		distance = Math.Clamp(distance, 0, m_fLength);
		if (distance <= 0) return 0;
		if (distance >= m_fLength) return m_fDuration;
		if (m_eTransition == RV_EStraightWallTransition.EASE_IN_RAMP)
		{
			float lower;
			float upper = m_fDuration;
			for (int i = 0; i < 24; i++)
			{
				float middle = (lower + upper) * 0.5;
				if (GetDistance(middle) < distance) lower = middle;
				else upper = middle;
			}
			return (lower + upper) * 0.5;
		}
		float acceleration = (m_fEndSpeed - m_fStartSpeed) / m_fDuration;
		float speed = Math.Sqrt(Math.Max(0, m_fStartSpeed * m_fStartSpeed + 2 * acceleration * distance));
		return 2 * distance / (m_fStartSpeed + speed);
	}
}

// Distance/time inversion keeps native collision motion on the same schedule
// after a bounded update, while collider-free peers evaluate the shared clock.
class RV_StraightWallSchedule
{
	float m_fLength;
	float m_fDuration;
	ref array<ref RV_StraightWallSegment> m_aSegments = {};

	float GetPeakSpeed()
	{
		float peak;
		foreach (RV_StraightWallSegment segment : m_aSegments)
			peak = Math.Max(peak, Math.Max(segment.m_fStartSpeed, segment.m_fEndSpeed));
		return peak;
	}

	float GetSpeedAtTime(float seconds)
	{
		foreach (RV_StraightWallSegment segment : m_aSegments)
		{
			if (seconds < segment.m_fStartTime + segment.m_fDuration)
				return segment.GetSpeed(seconds - segment.m_fStartTime);
		}
		return 0;
	}

	float GetDistanceAtTime(float seconds)
	{
		foreach (RV_StraightWallSegment segment : m_aSegments)
		{
			if (seconds < segment.m_fStartTime + segment.m_fDuration)
				return segment.m_fStartDistance + segment.GetDistance(seconds - segment.m_fStartTime);
		}
		return m_fLength;
	}

	float GetTimeAtDistance(float distance)
	{
		foreach (RV_StraightWallSegment segment : m_aSegments)
		{
			if (distance < segment.m_fStartDistance + segment.m_fLength)
				return segment.m_fStartTime + segment.GetTime(distance - segment.m_fStartDistance);
		}
		return m_fDuration;
	}
}

class RV_StraightWallPath
{
	static const float STEP_SECONDS = 0.05;
	static const float MAX_STEP_METRES = 0.3;
	// At 30 fps, a 50 ms timer fires every 66.7 ms. Keep its displacement bounded.
	static const float MAX_COLLIDER_SPEED_MPS = 4.5;
	static const float MAX_SPEED_MPS = 50;

	static float GetLength(RV_CompiledVeilDescriptor descriptor)
	{
		if (!descriptor || descriptor.m_aMovementPoints.Count() < 2) return 0;
		return descriptor.m_aMovementPoints[descriptor.m_aMovementPoints.Count() - 1].m_fDistance;
	}

	static bool ResolveSpeed(RV_CompiledVeilDescriptor descriptor, RV_VeilMotionParameters parameters,
		out float metresPerSecond, out string failure)
	{
		metresPerSecond = 0;
		RV_StraightWallSchedule schedule;
		if (!ResolveSchedule(descriptor, parameters, schedule, failure)) return false;
		metresPerSecond = schedule.GetPeakSpeed();
		return true;
	}

	static bool ResolveSchedule(RV_CompiledVeilDescriptor descriptor, RV_VeilMotionParameters parameters,
		out RV_StraightWallSchedule schedule, out string failure)
	{
		schedule = null;
		failure = "";
		float length = GetLength(descriptor);
		if (length <= 0.001 || !parameters || descriptor.m_aLinePoints.Count() != 2
			|| descriptor.m_aMovementPoints[0].m_fDistance > 0.001)
		{
			failure = "straight_wall_path_invalid";
			return false;
		}
		if (!parameters.IsValid(failure)) return false;
		RV_StraightWallSchedule result = new RV_StraightWallSchedule();
		result.m_fLength = length;
		for (int i = 0; i < descriptor.m_aMovementPoints.Count(); i++)
		{
			RV_StraightWallMovementPoint point = descriptor.m_aMovementPoints[i];
			float speed = point.m_fSpeedMetresPerSecond;
			if (speed < 0 || (i > 0 && speed <= 0) || speed > MAX_SPEED_MPS + 0.00001
				|| point.m_eTransition < RV_EStraightWallTransition.HOLD_SPEED || point.m_eTransition > RV_EStraightWallTransition.EASE_IN_RAMP)
			{
				failure = string.Format("straight_wall_point_invalid_speed_or_transition:index=%1", i);
				return false;
			}
			if (i == descriptor.m_aMovementPoints.Count() - 1) break;
			RV_StraightWallMovementPoint next = descriptor.m_aMovementPoints[i + 1];
			RV_StraightWallSegment segment = new RV_StraightWallSegment();
			segment.m_fStartDistance = point.m_fDistance;
			segment.m_fStartTime = result.m_fDuration;
			segment.m_fLength = next.m_fDistance - point.m_fDistance;
			segment.m_fStartSpeed = speed;
			segment.m_fEndSpeed = next.m_fSpeedMetresPerSecond;
			segment.m_eTransition = point.m_eTransition;
			if (point.m_eTransition == RV_EStraightWallTransition.HOLD_SPEED) segment.m_fEndSpeed = speed;
			float average = (segment.m_fStartSpeed + segment.m_fEndSpeed) * 0.5;
			if (point.m_eTransition == RV_EStraightWallTransition.EASE_IN_RAMP)
				average = (2 * segment.m_fStartSpeed + segment.m_fEndSpeed) / 3;
			if (segment.m_fLength <= 0.001 || average <= 0)
			{
				failure = string.Format("straight_wall_points_overlap_or_next_point_unreachable:index=%1", i);
				return false;
			}
			segment.m_fDuration = segment.m_fLength / average;
			result.m_fDuration += segment.m_fDuration;
			result.m_aSegments.Insert(segment);
		}
		schedule = result;
		return true;
	}
}
