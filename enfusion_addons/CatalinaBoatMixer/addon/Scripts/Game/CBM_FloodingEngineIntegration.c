//! CBM water sources own the native drowned flag on opted-in boats. These boats must not also
//! author native air-intake points: both CBM sources are combined here before changing the flag.
modded class VehicleControllerComponent
{
	//! Replicated source states also update observers so native engine UI sees the same condition.
	//! Clearing drowning permits a later restart; it never starts or repairs the engine.
	void CBM_UpdateEngineDrowning()
	{
		IEntity owner = GetOwner();
		if (!owner) return;
		CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
		CBM_EngineAirIntakeComponent intake = CBM_EngineAirIntakeComponent.Cast(owner.FindComponent(CBM_EngineAirIntakeComponent));
		if (!flooding && !intake) return;
		// Config and state can arrive separately on JIP. An unfinished source cannot clear
		// drowning already supplied by the other source or native replication.
		if ((flooding && !flooding.IsReady()) || (intake && !intake.IsReady())) return;
		bool drowned = (flooding && flooding.IsEngineFlooded()) || (intake && intake.IsAirStarved());
		if (GetEngineDrowned() != drowned)
			SetEngineDrowned(drowned);
	}
}
