//! Engine-update regression for native PhysicsBlock handle lifetime and contact suppression.
class CBMC_PhysicsBlockCheck : CBMC_Check
{
	protected static ref CBMC_PhysicsBlockCheck s_Active;
	protected CBMC_PhysicsBlockBody m_A;
	protected CBMC_PhysicsBlockBody m_B;
	protected PhysicsBlock m_Saved;
	protected PhysicsBlock m_Second;
	protected IEntity m_NoiseA;
	protected IEntity m_NoiseB;
	protected ref array<IEntity> m_BulkBodies = {};
	protected ref array<PhysicsBlock> m_BulkBlocks = {};
	protected vector m_vPosition;
	protected int m_iStep;
	protected int m_iCycles;
	protected int m_iChurn;
	protected bool m_bChurning;
	protected bool m_bStress;
	protected bool m_bAwaitingShutdown;
	protected bool m_bWorldDeleting;

	override protected void Begin()
	{
		s_Active = this;
		m_vPosition = m_Boat.GetOrigin() + "100 100 0";
		ReplaceEntities(2);
		m_NoiseA = GetGame().SpawnEntity(GenericEntity, m_World);
		m_NoiseB = GetGame().SpawnEntity(GenericEntity, m_World);
		m_NoiseA.SetOrigin(m_vPosition + "100 100 0");
		m_NoiseB.SetOrigin(m_vPosition + "102 100 0");
		MakeBody(m_NoiseA);
		MakeBody(m_NoiseB);
		GetGame().GetCallqueue().CallLater(Pin, 16, true);
		GetGame().GetCallqueue().CallLater(Tick, 1000, true);
	}

	protected void MakeBody(IEntity entity)
	{
		int layers = EPhysicsLayerDefs.Dynamic | EPhysicsLayerDefs.VehicleComplex | EPhysicsLayerDefs.VehicleSimple;
		PhysicsGeomDef shapes[1];
		shapes[0] = new PhysicsGeomDef("BlockCheck", PhysicsGeom.CreateBox("1 1 1"), "{D745FD8FC67DB26A}Common/Materials/Game/stone.gamemat", layers);
		Physics body = Physics.CreateDynamicEx(entity, vector.Zero, 100, shapes);
		body.SetInteractionLayer(layers);
		body.ChangeSimulationState(SimulationState.SIMULATION);
		body.EnableGravity(false);
		body.SetResponseIndex(m_Boat.GetPhysics().GetResponseIndex());
		body.SetActive(ActiveState.ALWAYS_ACTIVE);
	}

	protected CBMC_PhysicsBlockBody SpawnBody()
	{
		CBMC_PhysicsBlockBody entity = CBMC_PhysicsBlockBody.Cast(GetGame().SpawnEntity(CBMC_PhysicsBlockBody, m_World));
		entity.SetOrigin(m_vPosition);
		entity.SetFlags(EntityFlags.TRACEABLE | EntityFlags.ACTIVE, false);
		MakeBody(entity);
		return entity;
	}

	protected void ReplaceEntities(int side)
	{
		if (side == 0 || side == 2)
		{
			if (m_A) SCR_EntityHelper.DeleteEntityAndChildren(m_A);
			m_A = SpawnBody();
		}
		if (side == 1 || side == 2)
		{
			if (m_B) SCR_EntityHelper.DeleteEntityAndChildren(m_B);
			m_B = SpawnBody();
		}
		m_A.Observe(m_B);
		m_B.Observe(m_A);
	}

	protected void Pin()
	{
		if (!m_A || !m_B) { Fail("block_fixture_deleted"); return; }
		m_A.SetOrigin(m_vPosition);
		m_A.GetPhysics().SetVelocity(vector.Zero);
		m_A.GetPhysics().SetAngularVelocity(vector.Zero);
		m_A.Update();
		m_B.SetOrigin(m_vPosition + "0.75 0 0");
		// Closing velocity produces real impact callbacks; stationary penetration is insufficient.
		m_B.GetPhysics().SetVelocity("-5 0 0");
		m_B.GetPhysics().SetAngularVelocity(vector.Zero);
		m_B.Update();
		if (!m_bChurning) return;
		for (int i = 0; i < 32; i++)
		{
			PhysicsBlock transient = PhysicsBlock.Create(m_NoiseA, m_NoiseB);
			if (!transient) { Fail("block_churn_create"); return; }
			transient.Remove(m_Boat);
			m_iChurn++;
		}
	}

	protected void BulkCreate()
	{
		for (int i = 0; i < 1024; i++)
		{
			IEntity entity = GetGame().SpawnEntity(GenericEntity, m_World);
			entity.SetOrigin(m_vPosition + Vector(200 + i * 2, 100, 0));
			MakeBody(entity);
			m_BulkBodies.Insert(entity);
			PhysicsBlock block = PhysicsBlock.Create(m_NoiseA, entity);
			m_BulkBlocks.Insert(block);
			if (!block) { Fail("block_bulk_create"); return; }
		}
	}

	protected void BulkRemove(bool partial)
	{
		for (int i = m_BulkBlocks.Count() - 1; i >= 0; i--)
		{
			if (partial && i % 2 == 0) continue;
			PhysicsBlock block = m_BulkBlocks[i];
			if (block) block.Remove(m_Boat);
			m_BulkBlocks[i] = null;
		}
		if (partial) return;
		m_BulkBlocks.Clear();
		if (!m_bWorldDeleting)
		{
			foreach (IEntity entity : m_BulkBodies)
				if (entity) SCR_EntityHelper.DeleteEntityAndChildren(entity);
		}
		m_BulkBodies.Clear();
	}

	protected bool CreateSaved()
	{
		m_Saved = PhysicsBlock.Create(m_A, m_B);
		if (m_Saved) return true;
		Fail("block_create");
		return false;
	}

	protected void RemoveSaved()
	{
		if (m_Saved) m_Saved.Remove(m_Boat);
		m_Saved = null;
	}

	protected void RemoveSecond()
	{
		if (m_Second) m_Second.Remove(m_Boat);
		m_Second = null;
	}

	protected void ReplaceBlockedEntities(int side)
	{
		ReplaceEntities(side);
		m_Second = PhysicsBlock.Create(m_A, m_B);
		bool distinct = m_Second && m_Second != m_Saved;
		Case("replacement_handle", distinct, "cycle=" + m_iCycles);
		if (m_Second == m_Saved) m_Saved = null;
		if (!distinct) Finish();
	}

	protected void ResetContacts()
	{
		m_A.Contacts = 0;
		m_B.Contacts = 0;
	}

	protected void CheckContacts(string phase, bool expected)
	{
		int contacts = m_A.Contacts + m_B.Contacts;
		Case(phase, (contacts > 0) == expected, string.Format("contacts=%1 cycle=%2 churn=%3", contacts, m_iCycles, m_iChurn));
		ResetContacts();
	}

	protected void Tick()
	{
		m_iStep++;
		if (m_bStress) { StressTick(); return; }
		switch (m_iStep)
		{
			case 2:
				CheckContacts("impact_baseline", true);
				if (m_iFailed > 0) { Finish(); return; }
				if (!CreateSaved()) return;
				m_bChurning = true;
				break;
			case 3: ResetContacts(); break;
			case 5: CheckContacts("retained_3s", false); BulkCreate(); break;
			case 12: CheckContacts("retained_10s", false); BulkRemove(true); break;
			case 17: CheckContacts("bulk_partially_removed", false); BulkRemove(false); break;
			case 22: CheckContacts("retained_20s", false); m_bChurning = false; RemoveSaved(); break;
			case 23: ResetContacts(); break;
			case 25:
				CheckContacts("removed_after_churn", true);
				Case("allocation_churn", m_iChurn >= 10000, "operations=" + m_iChurn);
				if (!CreateSaved()) return;
				m_Second = PhysicsBlock.Create(m_A, m_B);
				Case("duplicate_rejected", !m_Second, "second_handle_must_be_null");
				if (m_Second == m_Saved) m_Second = null;
				break;
			case 26: ResetContacts(); break;
			case 28: CheckContacts("duplicate_keeps_original", false); RemoveSaved(); break;
			case 29: ResetContacts(); break;
			case 31: CheckContacts("duplicate_has_no_ownership", true); RemoveSecond(); break;
			case 32: ResetContacts(); break;
			case 34:
				CheckContacts("duplicate_cleanup", true);
				if (!CreateSaved()) return;
				m_A.GetPhysics().ChangeSimulationState(SimulationState.NONE);
				break;
			case 35: m_A.GetPhysics().ChangeSimulationState(SimulationState.SIMULATION); break;
			case 36: ResetContacts(); break;
			case 38:
				CheckContacts("simulation_reinserted", false);
				RemoveSaved();
				if (!CreateSaved()) return;
				break;
			case 39: ResetContacts(); break;
			case 41: CheckContacts("reinsert_refreshed", false); m_A.GetPhysics().Destroy(); MakeBody(m_A); m_bChurning = true; break;
			case 42: ResetContacts(); break;
			case 45:
				CheckContacts("body_a_rebuild_invalidates", true);
				RemoveSaved();
				if (!CreateSaved()) return;
				break;
			case 46: ResetContacts(); break;
			case 48: CheckContacts("body_a_refreshed", false); m_B.GetPhysics().Destroy(); MakeBody(m_B); break;
			case 49: ResetContacts(); break;
			case 52:
				CheckContacts("body_b_rebuild_invalidates", true);
				RemoveSaved();
				if (!CreateSaved()) return;
				break;
			case 53: ResetContacts(); break;
			case 55: CheckContacts("body_b_refreshed", false); ReplaceBlockedEntities(0); break;
			case 56: ResetContacts(); break;
			case 59: CheckContacts("replacement_a_before_cleanup", false); RemoveSaved(); break;
			case 60: ResetContacts(); break;
			case 62: CheckContacts("replacement_a_after_cleanup", false); RemoveSecond(); break;
			case 63: ResetContacts(); break;
			case 65:
				CheckContacts("replacement_a_restored", true);
				if (!CreateSaved()) return;
				ReplaceBlockedEntities(1);
				break;
			case 66: ResetContacts(); break;
			case 69: CheckContacts("replacement_b_before_cleanup", false); RemoveSaved(); break;
			case 70: ResetContacts(); break;
			case 72: CheckContacts("replacement_b_after_cleanup", false); RemoveSecond(); break;
			case 73: ResetContacts(); break;
			case 75:
				CheckContacts("replacement_b_restored", true);
				if (!CreateSaved()) return;
				ReplaceBlockedEntities(2);
				break;
			case 76: ResetContacts(); break;
			case 79: CheckContacts("replacement_both_before_cleanup", false); RemoveSaved(); break;
			case 80: ResetContacts(); break;
			case 82: CheckContacts("replacement_both_after_cleanup", false); RemoveSecond(); break;
			case 83: ResetContacts(); break;
			case 85:
				CheckContacts("replacement_both_restored", true);
				if (m_iFailed > 0) { Finish(); return; }
				m_bStress = true;
				m_iStep = 0;
				GetGame().GetCallqueue().Remove(Tick);
				GetGame().GetCallqueue().CallLater(Tick, 200, true);
				break;
		}
	}

	protected void StressTick()
	{
		switch (m_iStep)
		{
			case 1:
				CheckContacts("cycle_baseline", true);
				if (m_iFailed > 0) { Finish(); return; }
				if (!CreateSaved()) return;
				ReplaceBlockedEntities(2);
				break;
			case 2: ResetContacts(); RemoveSaved(); break;
			case 3: CheckContacts("cycle_new_block_survives_cleanup", false); RemoveSecond(); break;
			case 4: ResetContacts(); break;
			case 5:
				CheckContacts("cycle_collision_restored", true);
				m_iCycles++;
				m_iStep = 0;
				if (m_iFailed > 0) { Finish(); return; }
				if (m_iCycles < 100) return;
				if (!CreateSaved()) return;
				StopTimers();
				// Leave one live native handle for the owning component's world-cleanup callback.
				m_bAwaitingShutdown = true;
				super.End();
				Log("event=physics_block_shutdown check=physics-block");
				GetGame().RequestClose();
				break;
		}
	}

	static void OwnerDeleted(IEntity owner)
	{
		CBMC_PhysicsBlockCheck active = s_Active;
		if (!active || owner != active.m_Boat) return;
		active.m_bWorldDeleting = true;
		bool hadHandle = active.m_Saved != null;
		active.RemoveSaved();
		active.RemoveSecond();
		if (active.m_bAwaitingShutdown)
		{
			active.Case("world_cleanup", hadHandle, "retained_handle_removed");
			active.Finish();
		}
		else
			active.Fail("world_deleted_before_block_checks_finished");
	}

	protected void StopTimers()
	{
		GetGame().GetCallqueue().Remove(Pin);
		GetGame().GetCallqueue().Remove(Tick);
	}

	override protected void End()
	{
		StopTimers();
		RemoveSaved();
		RemoveSecond();
		BulkRemove(false);
		if (!m_bWorldDeleting)
		{
			if (m_A) SCR_EntityHelper.DeleteEntityAndChildren(m_A);
			if (m_B) SCR_EntityHelper.DeleteEntityAndChildren(m_B);
			if (m_NoiseA) SCR_EntityHelper.DeleteEntityAndChildren(m_NoiseA);
			if (m_NoiseB) SCR_EntityHelper.DeleteEntityAndChildren(m_NoiseB);
		}
		s_Active = null;
		super.End();
	}
}

class CBMC_PhysicsBlockBodyClass : GenericEntityClass {}
class CBMC_PhysicsBlockBody : GenericEntity
{
	protected IEntity m_Peer;
	int Contacts;
	void Observe(IEntity peer)
	{
		m_Peer = peer;
		SetEventMask(EntityEvent.CONTACT);
	}
	override protected void EOnContact(IEntity owner, IEntity other, Contact contact)
	{
		if (other == m_Peer || (m_Peer && (contact.Physics1 == m_Peer.GetPhysics() || contact.Physics2 == m_Peer.GetPhysics())))
			Contacts++;
	}
}

modded class CBM_HelmComponent
{
	override void OnDelete(IEntity owner)
	{
		CBMC_PhysicsBlockCheck.OwnerDeleted(owner);
		super.OnDelete(owner);
	}
}
