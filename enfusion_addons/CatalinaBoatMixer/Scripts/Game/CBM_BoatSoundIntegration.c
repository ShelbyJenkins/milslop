// CBM boats inherit wheeled vehicle audio, but their damage model uses the hull
// and authored flooding compartments rather than native Engine_01/Gearbox_01
// hitzones. Keep the inherited audio without registering those missing zones.
modded class SCR_VehicleSoundComponent
{
	protected ref array<ref SCR_HitZoneStateSignalData> m_aCBMHitZoneStateSignalData;

	protected int m_iCBMHullIntactSignal = -1;
	protected AudioHandle m_CBMSequenceHorn = AudioHandle.Invalid;

	void CBM_PlaySequenceHornLocal(float duration)
	{
		if (System.IsConsoleApp()) return;
		GetGame().GetCallqueue().Remove(CBM_StopSequenceHorn);
		CBM_StopSequenceHorn();
		// Every event starts the recording again, including events that overlap.
		m_CBMSequenceHorn = SoundEvent("SOUND_VEHICLE_HORN_LP");
		GetGame().GetCallqueue().CallLater(CBM_StopSequenceHorn, duration * 1000, false);
	}

	protected void CBM_StopSequenceHorn()
	{
		if (m_CBMSequenceHorn != AudioHandle.Invalid) Terminate(m_CBMSequenceHorn);
		m_CBMSequenceHorn = AudioHandle.Invalid;
	}

	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(CBM_StopSequenceHorn);
		CBM_StopSequenceHorn();
		super.OnDelete(owner);
	}

	//! A boat's sound project can keep a loop running for as long as the hull is not wrecked by triggering
	//! it from the base game's Trigger.sig, whose input is the signal set here.
	protected override void OnInit(IEntity owner)
	{
		super.OnInit(owner);

		if (!m_SignalsManagerComponent || !owner.FindComponent(CBM_HelmComponent))
			return;

		m_iCBMHullIntactSignal = m_SignalsManagerComponent.AddOrFindSignal("Trigger");

		SCR_DamageManagerComponent damageManager = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));
		if (!damageManager)
		{
			m_SignalsManagerComponent.SetSignalValue(m_iCBMHullIntactSignal, 1);
			return;
		}

		damageManager.GetOnDamageStateChanged().Insert(CBM_OnHullDamageStateChanged);
		CBM_OnHullDamageStateChanged(damageManager.GetState());
	}

	protected void CBM_OnHullDamageStateChanged(EDamageState state)
	{
		float hullIntact = 1;
		if (state == EDamageState.DESTROYED)
			hullIntact = 0;

		m_SignalsManagerComponent.SetSignalValue(m_iCBMHullIntactSignal, hullIntact);
	}

	protected override array<ref SCR_HitZoneStateSignalData> GetHitZoneStateSignalData()
	{
		array<ref SCR_HitZoneStateSignalData> inheritedData = super.GetHitZoneStateSignalData();
		IEntity owner = GetOwner();
		if (!owner || !owner.FindComponent(CBM_HelmComponent) || !inheritedData)
			return inheritedData;

		SCR_DamageManagerComponent damageManager = SCR_DamageManagerComponent.Cast(owner.FindComponent(SCR_DamageManagerComponent));
		if (!damageManager)
			return inheritedData;

		m_aCBMHitZoneStateSignalData = {};
		foreach (SCR_HitZoneStateSignalData data : inheritedData)
		{
			bool inheritedWheeledBinding;
			if (data && data.m_aHitZoneNames && data.m_aHitZoneNames.Count() == 1)
			{
				string hitZoneName = data.m_aHitZoneNames[0];
				inheritedWheeledBinding = (data.m_sSignalName == "EngineDamageState" && hitZoneName == "Engine_01")
					|| (data.m_sSignalName == "GearboxDamageState" && hitZoneName == "Gearbox_01");
				if (inheritedWheeledBinding && !SCR_HitZone.Cast(damageManager.GetHitZoneByName(hitZoneName)))
					continue;
			}

			m_aCBMHitZoneStateSignalData.Insert(data);
		}

		return m_aCBMHitZoneStateSignalData;
	}
}
