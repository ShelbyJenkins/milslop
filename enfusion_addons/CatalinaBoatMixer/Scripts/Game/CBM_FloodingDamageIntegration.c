//! Keep native damage, wrecks and crew handling intact while an opted-in boat controls its own
//! loss of buoyancy. The vanilla vehicle damage manager updates buoyancy health after invoking
//! its damage-state listeners, so this must run after super rather than inside that invoker.
modded class SCR_VehicleDamageManagerComponent
{
	//! Sample pending repair/direct-write changes before native handling applies the next hit.
	//! Preserve the inherited damage-pass rules and their decision to consume the context.
	override bool HijackDamageHandling(notnull BaseDamageContext damageContext)
	{
		IEntity owner = GetOwner();
		if (owner)
		{
			CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
			if (flooding)
				flooding.ReconcileHullHealth();
		}

		return super.HijackDamageHandling(damageContext);
	}

	override void OnDamageStateChanged(EDamageState newState, EDamageState previousDamageState, bool isJIP)
	{
		super.OnDamageStateChanged(newState, previousDamageState, isJIP);

		IEntity owner = GetOwner();
		if (!owner)
			return;

		CBM_FloodingComponent flooding = CBM_FloodingComponent.Cast(owner.FindComponent(CBM_FloodingComponent));
		if (flooding)
			flooding.RestoreNativeBuoyancy();
	}
}
