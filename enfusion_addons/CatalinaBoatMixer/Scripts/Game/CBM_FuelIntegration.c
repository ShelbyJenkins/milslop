//! Infinite-fuel boats retain a native fuel reserve so the normal engine starter can be used.
//! Consumption, leaks and transfer are disabled without changing damage or drowning behavior.
modded class SCR_FuelConsumptionComponent
{
	protected bool CBM_IsInfiniteFuelEnabled()
	{
		IEntity owner = GetOwner();
		if (!owner)
			return false;
		CBM_HelmComponent helm = CBM_HelmComponent.Cast(owner.FindComponent(CBM_HelmComponent));
		return helm && helm.IsInfiniteFuelEnabled();
	}

	override void SetEnabled(bool enabled)
	{
		if (CBM_IsInfiniteFuelEnabled())
		{
			m_fTimeDelta = 0;
			if (m_bConnectedToSystem)
				DisconnectFromFuelConsumptionSystem();
			return;
		}
		super.SetEnabled(enabled);
	}

	override void Update()
	{
		if (CBM_IsInfiniteFuelEnabled())
		{
			m_fTimeDelta = 0;
			return;
		}
		super.Update();
	}
}

modded class SCR_FuelNode
{
	protected bool m_bCBMInfiniteFuelEnabled;
	protected float m_fCBMSavedFuel;
	protected SCR_EFuelNodeTypeFlag m_eCBMSavedNodeType;
	protected bool m_bCBMSavedShouldSimulate;

	//! Called by this node's owning helm after initialization and whenever its fuel mode changes.
	//! Node flags apply on all peers; only authority changes the replicated native fuel amount.
	void CBM_SetInfiniteFuelEnabled(bool enabled)
	{
		if (!m_Owner)
			return;
		if (m_bCBMInfiniteFuelEnabled == enabled)
		{
			if (enabled)
				CBM_EnsureFuelReserve();
			return;
		}

		if (enabled)
		{
			m_fCBMSavedFuel = GetFuel();
			m_eCBMSavedNodeType = m_eFuelNodeType;
			m_bCBMSavedShouldSimulate = ShouldSimulate();
			m_bCBMInfiniteFuelEnabled = true;
			int transferFlags = SCR_EFuelNodeTypeFlag.CAN_RECEIVE_FUEL | SCR_EFuelNodeTypeFlag.CAN_PROVIDE_FUEL | SCR_EFuelNodeTypeFlag.CAN_BE_DRAINED;
			m_eFuelNodeType = m_eFuelNodeType & ~transferFlags;
			SetShouldSimulate(false);
			CBM_EnsureFuelReserve();
		}
		else
		{
			m_bCBMInfiniteFuelEnabled = false;
			m_eFuelNodeType = m_eCBMSavedNodeType;
			// Damage may have changed while infinite fuel was active; retain that damage.
			SetShouldSimulate(m_bCBMSavedShouldSimulate || GetHealth() < 1);
			m_fTimeSkip = 0;
			if (CBM_CanChangeFuel())
				SetFuel(m_fCBMSavedFuel);
		}
	}

	protected bool CBM_CanChangeFuel()
	{
		if (!m_Owner || Replication.IsClient())
			return false;
		RplComponent rpl = RplComponent.Cast(m_Owner.FindComponent(RplComponent));
		return !rpl || !rpl.IsProxy();
	}

	protected void CBM_EnsureFuelReserve()
	{
		if (CBM_CanChangeFuel() && GetFuel() < GetMaxFuel())
			SetFuel(GetMaxFuel());
	}

	//! Covers direct GM/script fuel writes without refilling tanks every frame.
	override protected void OnFuelChanged(float newFuel)
	{
		if (m_bCBMInfiniteFuelEnabled && CBM_CanChangeFuel() && newFuel < GetMaxFuel())
		{
			// SetFuel invokes this callback again with the final reserve. Only that final
			// amount is forwarded to native signals and scripted fuel-change subscribers.
			SetFuel(GetMaxFuel());
			return;
		}
		super.OnFuelChanged(newFuel);
	}

	override void OnFixedFrame(IEntity owner, float timeSlice)
	{
		if (m_bCBMInfiniteFuelEnabled)
		{
			// Native fuel damage can enable simulation again through SetHealth().
			SetShouldSimulate(false);
			m_fTimeSkip = 0;
			return;
		}
		super.OnFixedFrame(owner, timeSlice);
	}
}
