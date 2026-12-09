//! Shared CBM native engine health and failure for one authored engine compartment.
//! Every engine requires FireGeo colliders for direct hits. Hull hits still route through
//! the authored compartment boxes, then mirror the compartment's damage here.
class CBM_CompartmentEngineHitZone : SCR_EngineHitZone
{
	[Attribute("0", UIWidgets.EditBox, "Slot of the ENGINE flooding compartment whose damage drives this native engine hit zone.", params: "0 63 1")]
	protected int m_iCompartmentSlot;

	int GetCompartmentSlot() { return m_iCompartmentSlot; }

	//! Boats can be children of an arena or group, so their root parent is not always a vehicle.
	protected Vehicle FindVehicle()
	{
		IEntity entity = GetOwner();
		while (entity)
		{
			Vehicle vehicle = Vehicle.Cast(entity);
			if (vehicle)
				return vehicle;

			entity = entity.GetParent();
		}
		return null;
	}

	override void OnInit(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.OnInit(pOwnerEntity, pManagerComponent);

		// This engine hitzone shares the hull's entity. Its failure must not change access to
		// every passenger compartment, which the inherited destructible-hit-zone callback does.
		m_CompartmentManager = null;

		Vehicle vehicle = FindVehicle();
		if (!vehicle)
			return;

		SCR_VehicleDamageManagerComponent damageManager = SCR_VehicleDamageManagerComponent.Cast(vehicle.FindComponent(SCR_VehicleDamageManagerComponent));
		if (damageManager)
			damageManager.RegisterVehicleHitZone(this);

		// The native initializer already subscribes when the vehicle is the hierarchy root.
		if (!m_Power)
		{
			m_Power = SCR_PowerComponent.Cast(vehicle.FindComponent(SCR_PowerComponent));
			if (m_Power)
				m_Power.GetEventBatteryStateChanged().Insert(UpdateEngineState);
		}
	}

	//! Re-evaluate native power, movement and starter state after binding or health reconciliation.
	void RefreshEngineState()
	{
		UpdateEngineState();
	}

	override void UpdateEngineState()
	{
		Vehicle vehicle = FindVehicle();
		if (!vehicle)
			return;

		SCR_VehicleDamageManagerComponent damageManager = SCR_VehicleDamageManagerComponent.Cast(vehicle.FindComponent(SCR_VehicleDamageManagerComponent));
		if (damageManager)
			damageManager.UpdateVehicleState();

		// Retain native damage-state thresholds and starter behavior while resolving the actual
		// owning vehicle instead of assuming GetRootParent() points to it.
		float startupChance;
		if (m_Power && !m_Power.HasPower())
			startupChance = 0;
		else
			startupChance = Math.Lerp(m_fMinimumEngineStartupChance, 100, GetDamageStateThreshold(GetDamageState()));

		VehicleControllerComponent controller = vehicle.GetVehicleController();
		if (controller)
			controller.SetEngineStartupChance(startupChance);
	}

	//! A burning hull hands its fire rate to the machinery hit zones each second and hits again with
	//! whatever a zone's Fire multiplier left, so a boat's lone engine takes the whole rate at any
	//! multiplier above zero. Refusing the repeats lets the multiplier set the engine's share.
	override float ComputeEffectiveDamage(notnull BaseDamageContext damageContext, bool isDOT)
	{
		if (!isDOT && damageContext.damageType == EDamageType.FIRE)
		{
			SCR_FlammableHitZone hull = SCR_FlammableHitZone.Cast(GetHitZoneContainer().GetDefaultHitZone());
			if (hull && damageContext.damageValue < hull.GetFireRate()) return 0;
		}
		return super.ComputeEffectiveDamage(damageContext, isDOT);
	}
}
