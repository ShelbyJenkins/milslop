//! Wrench repair on a moving boat. At sea it heals native hitzones to the configured
//! health ceiling without a placed support station. A valid placed station can finish
//! the repair above that ceiling. CBM flooding observes the native health changes.
class CBM_RepairAtSeaAction : SCR_RepairAtSupportStationAction
{
	[Attribute("1", UIWidgets.EditBox, "Highest hitzone health fraction repairable with a held wrench and no placed station. A valid placed repair station can heal beyond this value.", params: "0.01 1 0.01", category: "CBM repair at sea")]
	protected float m_fAtSeaHealthCeiling;

	[Attribute("500", UIWidgets.EditBox, "Maximum native hitzone HP healed per completed wrench action at sea.", params: "1 inf 1", category: "CBM repair at sea")]
	protected float m_fAtSeaHealPerUse;

	[Attribute("At-sea repair limit reached; use a placed repair station.", UIWidgets.EditBox, "Reason shown when the held wrench cannot repair above the configured health ceiling.", category: "CBM repair at sea")]
	protected LocalizedString m_sAtSeaLimitReason;

	//! Subclasses may restrict the repairable pool without restricting the physical repair point.
	protected float GetAtSeaRepairableHealth()
	{
		return m_DamageManagerComponent.GetHitZonesDamage(m_fAtSeaHealthCeiling, m_aHitZonesToHeal);
	}

	protected void ApplyAtSeaRepair(float healthPoints)
	{
		m_DamageManagerComponent.HealHitZones(healthPoints, true, m_fAtSeaHealthCeiling, m_aHitZonesToHeal);
	}

	//------------------------------------------------------------------------------------------------
	protected override LocalizedString GetInvalidPerformReasonString(ESupportStationReasonInvalid reasonInvalid)
	{
		// Reforger's stock Field reason has no localized string in this version.
		if (reasonInvalid == ESupportStationReasonInvalid.HEAL_MAX_HEALABLE_HEALTH_REACHED_FIELD)
			return m_sAtSeaLimitReason;

		return super.GetInvalidPerformReasonString(reasonInvalid);
	}

	//------------------------------------------------------------------------------------------------
	override void Init(IEntity pOwnerEntity, GenericComponent pManagerComponent)
	{
		super.Init(pOwnerEntity, pManagerComponent);
		if (m_bIsMaster)
			GetGame().GetCallqueue().CallLater(DisableCoveredNativeRepairActions, 1000);
	}

	//------------------------------------------------------------------------------------------------
	//! The stock Hull and Engine repair actions are inherited from Vehicle_Base.et.
	//! This action handles both field and station repair for its target group, so the
	//! stock copy would only add a misleading second interaction.
	protected void DisableCoveredNativeRepairActions()
	{
		ActionsManagerComponent manager = GetActionsManager();
		if (!manager)
			return;

		array<EVehicleHitZoneGroup> coveredGroups = {};
		GetHitZoneGroups(coveredGroups);
		array<BaseUserAction> actions = {};
		manager.GetActionsList(actions);
		foreach (BaseUserAction action : actions)
		{
			SCR_RepairAtSupportStationAction nativeRepair = SCR_RepairAtSupportStationAction.Cast(action);
			if (!nativeRepair || CBM_RepairAtSeaAction.Cast(action))
				continue;

			array<EVehicleHitZoneGroup> nativeGroups = {};
			nativeRepair.GetHitZoneGroups(nativeGroups);
			foreach (EVehicleHitZoneGroup group : coveredGroups)
			{
				if (!nativeGroups.Contains(group))
					continue;

				nativeRepair.SetActionEnabled_S(false);
				break;
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The held wrench is required for both paths. The placed station is only consulted
	//! after the configured at-sea ceiling has been reached.
	override bool CanBePerformedScript(IEntity user)
	{
		IEntity owner = GetOwner();
		if (!owner || !user || !m_DamageManagerComponent)
			return false;

		if (!CanHaveMultipleUsers() && m_ActionUser && m_ActionUser != user)
		{
			SetCanPerform(false, ESupportStationReasonInvalid.IN_USE);
			return false;
		}

		m_SupportStationGadget = SCR_SupportStationGadgetComponent.GetHeldSupportStationGadget(ESupportStationType.REPAIR, user);
		SCR_BaseSupportStationComponent heldRepairStation;
		if (m_SupportStationGadget)
			heldRepairStation = m_SupportStationGadget.GetSupportStation(ESupportStationType.REPAIR);
		if (!heldRepairStation || !heldRepairStation.IsEnabled())
		{
			SetCanPerform(false, ESupportStationReasonInvalid.NOT_IN_RANGE);
			return false;
		}

		if (m_OnFireCheckDamageManager && m_OnFireCheckDamageManager.IsDamagedOverTime(EDamageType.FIRE) && !m_OnFireCheckDamageManager.IsOnFire(m_aHitZonesToHeal))
		{
			SetCanPerform(false, ESupportStationReasonInvalid.HEAL_ENTITY_ONFIRE);
			m_SupportStationComponent = null;
			return false;
		}

		if (!m_DamageManagerComponent.CanBeHealed(false) || m_aHitZonesToHeal.IsEmpty())
		{
			SetCanPerform(false, ESupportStationReasonInvalid.HEAL_ENTITY_UNDAMAGED);
			m_SupportStationComponent = null;
			return false;
		}

		// Fire removal belongs to the native wrench component. Its fire check remains
		// usable even when the normal wrench health ceiling has already been reached.
		if (m_OnFireCheckDamageManager && m_OnFireCheckDamageManager.IsOnFire(m_aHitZonesToHeal))
		{
			ESupportStationReasonInvalid fireReason;
			if (!heldRepairStation.IsValid(owner, user, this, GetWorldPositionAction(), fireReason, m_iSuppliesOnUse))
			{
				SetCanPerform(false, fireReason);
				return false;
			}

			m_SupportStationComponent = heldRepairStation;
			m_iAvailableSupplies = heldRepairStation.GetMaxAvailableSupplies();
			SetCanPerform(true, -1);
			return true;
		}

		m_fAtSeaHealthCeiling = Math.Clamp(m_fAtSeaHealthCeiling, 0.01, 1);
		if (GetAtSeaRepairableHealth() > 0)
		{
			m_SupportStationComponent = null;
			m_iSuppliesOnUse = -1;
			m_iAvailableSupplies = 0;
			SetCanPerform(true, -1);
			return true;
		}

		// Full field repair never falls through to a paid station or bypasses a subclass's pool.
		if (m_fAtSeaHealthCeiling >= 1)
		{
			m_SupportStationComponent = null;
			m_iSuppliesOnUse = 0;
			m_iAvailableSupplies = 0;
			SetCanPerform(false, ESupportStationReasonInvalid.HEAL_ENTITY_UNDAMAGED);
			return false;
		}

		// A repair station can finish the same action beyond the at-sea ceiling.
		ESupportStationReasonInvalid reasonInvalid = ESupportStationReasonInvalid.NOT_IN_RANGE;
		SCR_SupportStationManagerComponent stationManager = SCR_SupportStationManagerComponent.GetInstance();
		m_SupportStationComponent = null;
		if (stationManager)
			m_SupportStationComponent = stationManager.GetClosestValidSupportStation(ESupportStationType.REPAIR, user, owner, this, GetWorldPositionAction(), reasonInvalid, m_iSuppliesOnUse);

		if (m_SupportStationComponent)
		{
			m_iAvailableSupplies = m_SupportStationComponent.GetMaxAvailableSupplies();
			SetCanPerform(true, -1);
			return true;
		}

		m_iAvailableSupplies = 0;
		if (m_DamageManagerComponent.GetHitZonesDamage(1, m_aHitZonesToHeal) <= 0)
			reasonInvalid = ESupportStationReasonInvalid.HEAL_ENTITY_UNDAMAGED;
		else if (reasonInvalid == ESupportStationReasonInvalid.NOT_IN_RANGE)
			reasonInvalid = ESupportStationReasonInvalid.HEAL_MAX_HEALABLE_HEALTH_REACHED_FIELD;
		SetCanPerform(false, reasonInvalid);
		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! The base action requires a support-station component to execute. The at-sea path
	//! heals the same native hitzones on the server after checking the held wrench.
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		if (!m_bIsMaster)
		{
			if (!m_bLoopAction)
				m_ActionUser = null;
			return;
		}

		if (!CanBeShownScript(pUserEntity) || !CanBePerformedScript(pUserEntity))
		{
			if (!m_bLoopAction)
				m_ActionUser = null;
			return;
		}

		if (m_SupportStationComponent)
		{
			m_SupportStationComponent.OnExecutedServer(pOwnerEntity, pUserEntity, this);
			m_iAvailableSupplies = m_SupportStationComponent.GetMaxAvailableSupplies();
		}
		else
		{
			float healable = GetAtSeaRepairableHealth();
			float healAmount = Math.Min(m_fAtSeaHealPerUse, healable);
			if (healAmount > 0)
				ApplyAtSeaRepair(healAmount);
		}

		if (!m_bLoopAction)
			m_ActionUser = null;
	}

	float GetAtSeaHealthCeiling()
	{
		return m_fAtSeaHealthCeiling;
	}
}
