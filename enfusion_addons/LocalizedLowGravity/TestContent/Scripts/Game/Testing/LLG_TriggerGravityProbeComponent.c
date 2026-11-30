[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "One-shot velocity plus live gravity/membership observation. Leaves native gravity enabled.")]
class LLG_TriggerGravityProbeComponentClass : ScriptComponentClass {}

class LLG_TriggerGravityProbeComponent : ScriptComponent
{
	[Attribute("0 0 0", UIWidgets.EditBox)]
	protected vector m_Velocity;
	protected float m_Time;
	protected float m_LogTime;
	protected bool m_Prepared;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		Physics body = owner.GetPhysics();
		if (!body || !body.IsDynamic())
			return;
		if (!m_Prepared)
		{
			body.EnableGravity(true);
			body.SetVelocity(m_Velocity);
			body.SetActive(ActiveState.ACTIVE);
			m_Prepared = true;
		}
		m_Time += timeSlice;
		m_LogTime += timeSlice;
		if (m_Time > 16 || m_LogTime < 0.5)
			return;
		m_LogTime = 0;
		vector center = owner.CoordToParent(body.GetCenterOfMass());
		LLG_LowGravityVolumeComponent field = LLG_LowGravityVolumeComponent.FindVolume(owner, center);
		string name = "outside";
		if (field)
			name = field.GetOwner().GetName();
		Print(string.Format("[LLG-TRIGGER-PROBE] %1 t=%2 pos=%3 velocity=%4 winner=%5", owner.GetName(), m_Time, owner.GetOrigin(), body.GetVelocity(), name), LogLevel.NORMAL);
	}
}

[ComponentEditorProps(category: "GameScripted/Localized Low Gravity/Testing", description: "Explicit fixture lifecycle: spawn/delete inside, disable/resume a zone, delete zones. Never drives a player.")]
class LLG_TriggerLifecycleProbeComponentClass : ScriptComponentClass {}

class LLG_TriggerLifecycleProbeComponent : ScriptComponent
{
	protected float m_Time;
	protected int m_Phase;
	protected IEntity m_Crate;
	protected IEntity m_DeletedCrate;
	protected IEntity m_BodyZone;
	protected IEntity m_OverlapZone;
	protected IEntity m_Holder;
	protected bool m_Attached;
	protected bool m_Initialized;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		SetEventMask(owner, EntityEvent.FRAME);
		owner.SetFlags(EntityFlags.ACTIVE);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (SCR_Global.IsEditMode() || !LLG_PhysicsAuthority.CanSimulate(owner))
			return;
		m_Time += timeSlice;
		if (!m_Initialized)
		{
			m_BodyZone = owner.GetWorld().FindEntityByName("LLG_TriggerLifecycleZone");
			m_OverlapZone = owner.GetWorld().FindEntityByName("LLG_TriggerOverlapA");
			m_Holder = owner.GetWorld().FindEntityByName("LLG_TriggerAttachmentHolder");
			m_Initialized = true;
		}
		if (m_Phase == 0 && m_Time >= 2)
		{
			Resource resource = Resource.Load("{7C390ADF827D4CC5}Prefabs/Testing/LLG_DynamicCrate.et");
			if (resource && resource.IsValid())
			{
				EntitySpawnParams parameters = new EntitySpawnParams();
				parameters.TransformMode = ETransformMode.WORLD;
				Math3D.MatrixIdentity4(parameters.Transform);
				parameters.Transform[3] = Vector(64, 26, 68);
				m_Crate = GetGame().SpawnEntityPrefab(resource, owner.GetWorld(), parameters);
				if (m_Crate)
					m_Crate.SetName("LLG_TriggerRuntimeInside");
				parameters.Transform[3] = Vector(67, 26, 68);
				m_DeletedCrate = GetGame().SpawnEntityPrefab(resource, owner.GetWorld(), parameters);
				if (m_DeletedCrate)
					m_DeletedCrate.SetName("LLG_TriggerDeletedInside");
			}
			Print(string.Format("[LLG-LIFECYCLE] spawned inside t=%1 exists=%2", m_Time, m_Crate != null), LogLevel.NORMAL);
			m_Phase = 1;
		}
		if (m_Phase == 1 && !m_Attached && m_Time >= 3)
		{
			// Owned fixture only: attaching under a non-dynamic root must remove
			// a previously loose body without waiting for it to leave the sphere.
			if (m_Crate && m_Holder)
				m_Holder.AddChild(m_Crate, -1, EAddChildFlags.AUTO_TRANSFORM);
			Print(string.Format("[LLG-LIFECYCLE] attach occupant; delete winning overlap zone t=%1", m_Time), LogLevel.NORMAL);
			if (m_OverlapZone)
				SCR_EntityHelper.DeleteEntityAndChildren(m_OverlapZone);
			m_OverlapZone = null;
			m_Attached = true;
		}
		if (m_Phase == 1 && m_Time >= 4)
		{
			Print(string.Format("[LLG-LIFECYCLE] delete occupants t=%1", m_Time), LogLevel.NORMAL);
			if (m_Crate)
				SCR_EntityHelper.DeleteEntityAndChildren(m_Crate);
			m_Crate = null;
			if (m_DeletedCrate)
				SCR_EntityHelper.DeleteEntityAndChildren(m_DeletedCrate);
			m_DeletedCrate = null;
			m_Phase = 2;
		}
		LLG_LowGravityVolumeComponent field;
		if (m_BodyZone)
			field = LLG_LowGravityVolumeComponent.Cast(m_BodyZone.FindComponent(LLG_LowGravityVolumeComponent));
		if (m_Phase == 2 && m_Time >= 6)
		{
			if (field)
			{
				field.SetFieldEnabled(false);
				Print(string.Format("[LLG-LIFECYCLE] disabled t=%1 bodies=%2", m_Time, field.GetBodyCount()), LogLevel.NORMAL);
			}
			m_Phase = 3;
		}
		if (m_Phase == 3 && m_Time >= 6.5)
		{
			if (field)
				field.SetFieldEnabled(true);
			Print(string.Format("[LLG-LIFECYCLE] re-enabled t=%1", m_Time), LogLevel.NORMAL);
			m_Phase = 4;
		}
		if (m_Phase == 4 && m_Time >= 7)
		{
			Print(string.Format("[LLG-LIFECYCLE] delete body zone t=%1", m_Time), LogLevel.NORMAL);
			if (m_BodyZone)
				SCR_EntityHelper.DeleteEntityAndChildren(m_BodyZone);
			m_BodyZone = null;
			m_Phase = 5;
		}
	}
}
