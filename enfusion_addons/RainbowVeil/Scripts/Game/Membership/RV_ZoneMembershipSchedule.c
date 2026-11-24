// Demand-driven scheduling primitives used by the membership lanes.

class RV_ZoneMembershipRegistration
{
	RV_RuntimeRuleComponent Consumer;
	int IntervalMs;
	float NextDueMs;
	bool Active = true;

	void RV_ZoneMembershipRegistration(RV_RuntimeRuleComponent consumer, int intervalMs, float nextDueMs)
	{
		Consumer = consumer;
		IntervalMs = Math.Max(intervalMs, 1);
		NextDueMs = nextDueMs;
	}
}

class RV_ZoneMembershipSchedule
{
	protected ref array<ref RV_ZoneMembershipRegistration> m_aRegistrations = {};

	static bool IsDue(float nowMs, float dueMs)
	{
		return nowMs >= dueMs;
	}

	RV_ZoneMembershipRegistration Add(RV_RuntimeRuleComponent consumer, int intervalMs, float nowMs)
	{
		Remove(consumer);
		RV_ZoneMembershipRegistration registration = new RV_ZoneMembershipRegistration(consumer, intervalMs, nowMs);
		m_aRegistrations.Insert(registration);
		return registration;
	}

	void Remove(RV_RuntimeRuleComponent consumer)
	{
		if (!consumer)
			return;

		for (int index = m_aRegistrations.Count() - 1; index >= 0; index--)
		{
			RV_ZoneMembershipRegistration registration = m_aRegistrations[index];
			if (registration.Consumer != consumer)
				continue;

			registration.Active = false;
			m_aRegistrations.Remove(index);
		}
	}

	void RemoveRegistration(RV_ZoneMembershipRegistration registration)
	{
		if (!registration)
			return;

		for (int index = m_aRegistrations.Count() - 1; index >= 0; index--)
		{
			if (m_aRegistrations[index] != registration)
				continue;

			registration.Active = false;
			m_aRegistrations.Remove(index);
			return;
		}
	}

	void RemoveAll()
	{
		foreach (RV_ZoneMembershipRegistration registration : m_aRegistrations)
			registration.Active = false;
		m_aRegistrations.Clear();
	}

	int Count() { return m_aRegistrations.Count(); }

	RV_ZoneMembershipRegistration Find(RV_RuntimeRuleComponent consumer)
	{
		foreach (RV_ZoneMembershipRegistration registration : m_aRegistrations)
		{
			if (registration.Consumer == consumer)
				return registration;
		}
		return null;
	}

	void CopyRegistrations(notnull array<ref RV_ZoneMembershipRegistration> outRegistrations)
	{
		outRegistrations.Clear();
		foreach (RV_ZoneMembershipRegistration registration : m_aRegistrations)
			outRegistrations.Insert(registration);
	}

	bool HasDue(float nowMs)
	{
		foreach (RV_ZoneMembershipRegistration registration : m_aRegistrations)
		{
			if (IsDue(nowMs, registration.NextDueMs))
				return true;
		}
		return false;
	}

	float GetNearestDeadline()
	{
		float nearest = float.MAX;
		foreach (RV_ZoneMembershipRegistration registration : m_aRegistrations)
			nearest = Math.Min(nearest, registration.NextDueMs);
		return nearest;
	}

	// Deliberately now + interval. Missed deadlines are not replayed as a
	// burst after a long frame or a blocked provider.
	void MarkDispatched(RV_ZoneMembershipRegistration registration, float nowMs)
	{
		if (registration && registration.Active)
			registration.NextDueMs = nowMs + registration.IntervalMs;
	}

	void MarkAllDue(float nowMs)
	{
		foreach (RV_ZoneMembershipRegistration registration : m_aRegistrations)
			registration.NextDueMs = nowMs;
	}
}
