class ACS_CessnaCockpitSignalRelayComponentClass : C172_CockpitSignalRelayComponentClass
{
}

class ACS_CessnaCockpitSignalRelayComponent : C172_CockpitSignalRelayComponent
{
	// The cockpit graph uses 170 for a full sweep of the fuel needle.
	protected static const float FUEL_GAUGE_FULL = 170;
	protected int m_iFuelGaugeSignal = -1;

	protected override void RegisterRelay(string signalName)
	{
		if (signalName == "EngineRPM")
			signalName = "ACS_PropellerRPM";
		else if (signalName == "AirSpeed")
			signalName = "ACS_IndicatedAirspeed";
		// The aircraft's Altitude and ClimbRate are Flight Core's replicated altitude and climbRate.
		else if (signalName == "Altitude")
			signalName = "ACS_Altitude";
		else if (signalName == "ClimbRate")
			signalName = "ACS_ClimbRate";

		super.RegisterRelay(signalName);
	}

	override void EOnInit(IEntity owner)
	{
		super.EOnInit(owner);

		if (m_LocalSignals)
			m_iFuelGaugeSignal = m_LocalSignals.AddOrFindSignal("FuelGauge");
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		super.EOnFrame(owner, timeSlice);

		IEntity aircraft = owner.GetParent();
		if (!aircraft || m_iFuelGaugeSignal == -1)
			return;

		FuelManagerComponent fuel = FuelManagerComponent.Cast(aircraft.FindComponent(FuelManagerComponent));
		if (!fuel)
			return;

		float capacity = fuel.GetTotalMaxFuel();
		if (capacity > 0)
			m_LocalSignals.SetSignalValue(m_iFuelGaugeSignal, Math.Clamp(fuel.GetTotalFuel() / capacity, 0, 1) * FUEL_GAUGE_FULL);
	}
}
