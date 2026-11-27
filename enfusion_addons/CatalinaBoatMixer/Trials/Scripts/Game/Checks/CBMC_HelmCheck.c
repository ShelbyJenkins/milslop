//! Catalina Boat Mixer - Helm Check
//! ===========================
//!
//! Proves the captain's door on a boat afloat where its free-drive world places it. One character
//! at a time stands at the door's entry point and gets in through the door; after EXIT_AT seconds
//! it leaves the seat one way, and JUDGE_AFTER_EXIT seconds later it must stand at the door's exit
//! point on the deck. The ways out, one case each and in this order, are the get-out action, the
//! jump-out action, the Game Master eject, and the destruction of the boat, which ends the check.
//! Destruction empties the tanks and excludes the native minimum fuel blast to isolate ejection
//! onto clear deck. It knocks the character out, so that case asks only that it is not dead; the
//! rest that it lives. The get_in case counts the characters seated through the door.
class CBMC_HelmCheck : CBMC_Check
{
	static const float GET_IN_AT = 1;
	static const float EXIT_AT = 4;
	static const float JUDGE_AFTER_EXIT = 10;
	//! How far a character may end from the door's exit point along the deck and up or down.
	static const float AT_DOOR_ACROSS = 1.5;
	static const float AT_DOOR_UP = 1;
	static const float LOG_INTERVAL = 0.5;

	protected ref array<string> m_aExits = {"get_out", "jump_out", "eject", "destroy"};
	protected int m_iExit;
	protected int m_iStep;
	protected int m_iSeated;
	protected bool m_bSeatedThisCase;
	protected IEntity m_Character;
	protected float m_fCaseStart = -1;
	protected float m_fNext;
	protected float m_fNextLog;

	//------------------------------------------------------------------------------------------------
	override protected void Begin()
	{
		if (m_iHelmDoor < 0)
			Fail("no_helm_door");

		CarControllerComponent controller = CarControllerComponent.Cast(m_Boat.FindComponent(CarControllerComponent));
		FuelManagerComponent fuel;
		if (controller) fuel = controller.GetFuelManager();
		array<BaseFuelNode> tanks = {};
		if (fuel) fuel.GetFuelNodesList(tanks);
		foreach (BaseFuelNode tank : tanks) tank.SetFuel(0);
		if (fuel) Log(string.Format("event=helm_fuel tanks=%1 total=%2", tanks.Count(), fuel.GetTotalFuel()));
	}

	//------------------------------------------------------------------------------------------------
	override protected void Update(float t, float timeSlice)
	{
		if (m_fCaseStart < 0)
		{
			if (t < m_fNext)
				return;

			if (m_iExit >= m_aExits.Count())
			{
				Case("get_in", m_iSeated == m_aExits.Count(), string.Format("seated=%1/%2 door=%3", m_iSeated, m_aExits.Count(), m_iHelmDoor));
				Finish();
				return;
			}

			m_Character = SpawnCharacter(m_vHelmDoorEntry);
			m_fCaseStart = t;
			m_fNextLog = t;
			m_iStep = 0;
			Log(string.Format("event=helm_case case=%1 entry=%2", m_aExits[m_iExit], m_vHelmDoorEntry));
			return;
		}

		float since = t - m_fCaseStart;
		SCR_CompartmentAccessComponent access;
		if (m_Character)
			access = SCR_CompartmentAccessComponent.Cast(m_Character.FindComponent(SCR_CompartmentAccessComponent));

		if (m_iStep == 0 && since >= GET_IN_AT)
		{
			m_iStep = 1;
			bool requested = access && access.GetInVehicle(m_Boat, GetPilotSlot(), false, m_iHelmDoor, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
			Log(string.Format("event=helm_get_in case=%1 requested=%2 door_fake=%3", m_aExits[m_iExit], requested, SCR_BaseCompartmentManagerComponent.Cast(m_Boat.FindComponent(SCR_BaseCompartmentManagerComponent)).IsDoorFake(m_iHelmDoor)));
		}
		else if (m_iStep == 1 && since >= EXIT_AT)
		{
			m_iStep = 2;
			m_bSeatedThisCase = access && access.IsInCompartment();
			if (m_bSeatedThisCase)
				m_iSeated++;

			Log(string.Format("event=helm_exit case=%1 seated=%2 requested=%3", m_aExits[m_iExit], m_bSeatedThisCase, LeaveSeat(m_aExits[m_iExit], access)));
		}

		CBMC_CharacterState state = CBMC_CharacterState.Read(m_Character, m_Boat);
		if (t >= m_fNextLog)
		{
			m_fNextLog = t + LOG_INTERVAL;
			Log(string.Format("event=helm_character case=%1 t=%2 %3", m_aExits[m_iExit], since.ToString(-1, 2), state.Describe()));
		}

		if (m_iStep < 2 || since < EXIT_AT + JUDGE_AFTER_EXIT)
			return;

		string way = m_aExits[m_iExit];
		bool lifeHolds = state.IsAlive();
		if (way == "destroy")
			lifeHolds = !state.IsDead();

		bool pass = m_bSeatedThisCase && !state.m_bSeated && lifeHolds && state.IsNear(m_vHelmDoorExit, AT_DOOR_ACROSS, AT_DOOR_UP);
		Case(way, pass, string.Format("seated_after_get_in=%1 exit_point=%2 %3", m_bSeatedThisCase, m_vHelmDoorExit, state.Describe()));
		if (m_Character)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Character);

		m_Character = null;
		m_fCaseStart = -1;
		m_iExit++;
		m_fNext = t + 1;
	}

	//------------------------------------------------------------------------------------------------
	//! Takes the seated character out of the captain's seat one way. \return whether the way out was accepted
	protected bool LeaveSeat(string way, SCR_CompartmentAccessComponent access)
	{
		bool requested;
		bool allEjectedImmediately;
		SCR_BaseCompartmentManagerComponent compartments;
		SCR_DamageManagerComponent damage;
		switch (way)
		{
			case "get_out":
				requested = access && access.GetOutVehicle(EGetOutType.ANIMATED, m_iHelmDoor, ECloseDoorAfterActions.RETURN_TO_PREVIOUS_STATE, false);
				break;

			// The jump-out action names no door.
			case "jump_out":
				requested = access && access.GetOutVehicle(EGetOutType.ANIMATED, -1, ECloseDoorAfterActions.LEAVE_OPEN, false);
				break;

			// As Game Master's eject: every occupant.
			case "eject":
				compartments = SCR_BaseCompartmentManagerComponent.Cast(m_Boat.FindComponent(SCR_BaseCompartmentManagerComponent));
				requested = compartments && compartments.EjectRandomOccupants(1, true, allEjectedImmediately, false);
				break;

			case "destroy":
				damage = SCR_DamageManagerComponent.GetDamageManager(m_Boat);
				requested = damage && damage.GetDefaultHitZone() != null;
				if (requested)
					damage.CBMC_DestroyHullForEjection();

				break;
		}

		return requested;
	}
}

modded class SCR_DamageManagerComponent
{
	protected bool m_bCBMCEjectionOnly;

	void CBMC_DestroyHullForEjection()
	{
		m_bCBMCEjectionOnly = true;
		GetDefaultHitZone().SetHealth(0);
		m_bCBMCEjectionOnly = false;
	}

	override void FuelSecondaryExplosion(notnull Instigator instigator)
	{
		// Native fuel=0 still selects a small blast; this fixture tests the hull's ejection alone.
		if (!m_bCBMCEjectionOnly)
			super.FuelSecondaryExplosion(instigator);
	}
}
