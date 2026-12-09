// World-free tests for the shared membership scheduler and records.
// Loaded-world lifecycle checks remain in the per-world validation matrix.

class RV_ZoneMembershipTestState
{
	int Passed;
	int Failed;

	void Check(bool condition, string name)
	{
		if (condition)
		{
			Passed++;
			return;
		}

		Failed++;
		PrintFormat(
			"RV_MEMBERSHIP_TEST case=%1 result=failed",
			name,
			level: LogLevel.ERROR
		);
	}
}

class RV_ZoneMembershipTestSuite
{
	protected static void TestCadenceAndNoCatchup(RV_ZoneMembershipTestState state)
	{
		RV_ZoneMembershipSchedule schedule = new RV_ZoneMembershipSchedule();
		RV_ZoneMembershipRegistration registration50 =
			schedule.Add(null, 50, 0);
		RV_ZoneMembershipRegistration registration100 =
			schedule.Add(null, 100, 0);
		RV_ZoneMembershipRegistration registration250 =
			schedule.Add(null, 250, 0);

		state.Check(
			schedule.HasDue(0)
				&& RV_ZoneMembershipSchedule.IsDue(0, registration50.NextDueMs),
			"initial_due_50_100_250"
		);
		schedule.MarkDispatched(registration50, 0);
		schedule.MarkDispatched(registration100, 0);
		schedule.MarkDispatched(registration250, 0);
		state.Check(
			schedule.HasDue(50)
			&& !RV_ZoneMembershipSchedule.IsDue(50, registration100.NextDueMs)
			&& !RV_ZoneMembershipSchedule.IsDue(50, registration250.NextDueMs),
			"only_50ms_consumer_at_50"
		);
		schedule.MarkDispatched(registration50, 50);
		state.Check(
			schedule.HasDue(100)
			&& RV_ZoneMembershipSchedule.IsDue(100, registration100.NextDueMs)
			&& !RV_ZoneMembershipSchedule.IsDue(100, registration250.NextDueMs),
			"50_and_100ms_consumer_at_100"
		);

		// A delayed dispatch moves from now + interval. It never replays the
		// missed 50/100/250 ms deadlines as a burst.
		schedule.MarkDispatched(registration50, 500);
		schedule.MarkDispatched(registration100, 500);
		schedule.MarkDispatched(registration250, 500);
		state.Check(
			registration50.NextDueMs == 550
				&& registration100.NextDueMs == 600
				&& registration250.NextDueMs == 750,
			"no_catchup_burst"
		);
	}

	protected static void TestRegistrationAndUnregistrationDuringDispatch(
		RV_ZoneMembershipTestState state)
	{
		RV_ZoneMembershipSchedule schedule = new RV_ZoneMembershipSchedule();
		RV_ZoneMembershipRegistration originalRegistration =
			schedule.Add(null, 100, 0);
		array<ref RV_ZoneMembershipRegistration> dispatchList = {};
		schedule.CopyRegistrations(dispatchList);
		schedule.Add(null, 100, 0);
		schedule.RemoveRegistration(originalRegistration);
		state.Check(
			dispatchList.Count() == 1
				&& dispatchList[0] == originalRegistration
				&& !originalRegistration.Active
				&& schedule.Count() == 1,
			"registration_and_unregistration_during_dispatch"
		);
	}

	protected static void TestUnavailableAndDisconnectedRecords(
		RV_ZoneMembershipTestState state)
	{
		RV_LocalBoundaryObservation unavailable =
			new RV_LocalBoundaryObservation();
		unavailable.ConfigureUnavailable(
			RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE,
			8
		);
		RV_PlayerBoundaryObservation disconnected =
			new RV_PlayerBoundaryObservation();
		disconnected.ConfigureIdentity(
			17, null, null, ECharacterLifeState.DEAD, false
		);
		disconnected.ConfigureUnavailable(
			RV_EZoneMembershipStatus.RV_MEMBERSHIP_DISCONNECTED,
			8
		);
		state.Check(
			!unavailable.IsAvailable()
				&& unavailable.GetStatus()
					== RV_EZoneMembershipStatus.RV_MEMBERSHIP_BOUNDARY_UNAVAILABLE,
			"complete_unavailable_record"
		);
		state.Check(
			disconnected.GetPlayerId() == 17
				&& disconnected.GetStatus()
					== RV_EZoneMembershipStatus.RV_MEMBERSHIP_DISCONNECTED,
			"complete_disconnected_record"
		);
	}

	static void RunAll()
	{
		RV_ZoneMembershipTestState state = new RV_ZoneMembershipTestState();
		TestCadenceAndNoCatchup(state);
		TestRegistrationAndUnregistrationDuringDispatch(state);
		TestUnavailableAndDisconnectedRecords(state);
		LogLevel resultLevel = LogLevel.NORMAL;
		if (state.Failed > 0)
			resultLevel = LogLevel.ERROR;
		PrintFormat(
			"RV_MEMBERSHIP_TEST event=complete passed=%1 failed=%2",
			state.Passed,
			state.Failed,
			level: resultLevel
		);
	}
}
