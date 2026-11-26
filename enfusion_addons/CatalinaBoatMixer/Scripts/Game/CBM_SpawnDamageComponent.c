// Saved worlds and generated arena snapshots still reference this prefab/component.
[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Applies starting compartment health and optional hull fire once on the parent CBM boat, after flooding initializes. Use one per boat.")]
class CBM_SpawnDamageComponentClass : ScriptComponentClass {}

class CBM_SpawnDamageComponent : ScriptComponent
{
	[Attribute("100", UIWidgets.Slider, "Remaining health percent in every hull compartment. 100 leaves it intact; 0 fully damages it. Damage causes normal flooding over time. Engine compartments use Engine Health Percent separately.", params: "0 100 1")]
	protected float m_fHullCompartmentsHealthPercent;

	[Attribute("100", UIWidgets.Slider, "Remaining health percent in every engine compartment. Keep 100 for normal engine power and startup. Native Hull HP includes the health shares of both hull and engine compartments.", params: "0 100 1")]
	protected float m_fEngineHealthPercent;

	[Attribute("0", UIWidgets.CheckBox, "Ignite the native hull fire at spawn. This is real fire: it continues damaging the ship and can destroy it before a planned collision.")]
	protected bool m_bStartOnFire;

	protected float m_fWaitSeconds;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode() && !Replication.IsClient())
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		if (IsActive())
			SetEventMask(owner, EntityEvent.FRAME);
	}

	override void EOnFrame(IEntity owner, float timeSlice)
	{
		if (!IsActive())
		{
			ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}
		CBM_HelmComponent helm = CBM_HelmComponent.Find(owner);
		CBM_FloodingComponent flooding;
		if (helm)
			flooding = CBM_FloodingComponent.Cast(helm.GetOwner().FindComponent(CBM_FloodingComponent));
		if (!flooding)
		{
			Print("CBM spawn damage: parent this prefab to a CBM boat with compartment flooding", LogLevel.ERROR);
			ClearEventMask(owner, EntityEvent.FRAME);
			return;
		}
		if (!flooding.IsReady())
		{
			m_fWaitSeconds += timeSlice;
			if (m_fWaitSeconds >= 5)
			{
				Print("CBM spawn damage: compartment initialization did not finish; starting damage was not applied", LogLevel.ERROR);
				ClearEventMask(owner, EntityEvent.FRAME);
			}
			return;
		}
		ClearEventMask(owner, EntityEvent.FRAME);
		if (!flooding.SetCompartmentHealth(m_fHullCompartmentsHealthPercent * 0.01, m_fEngineHealthPercent * 0.01, true))
			return;

		SCR_DamageManagerComponent damage = SCR_DamageManagerComponent.Cast(helm.GetOwner().FindComponent(SCR_DamageManagerComponent));
		SCR_FlammableHitZone hull = SCR_FlammableHitZone.Cast(damage.GetDefaultHitZone());
		if (m_bStartOnFire && hull)
			hull.SetFireState(SCR_EBurningState.BURNING);
		PrintFormat("CBM_SPAWN_DAMAGE boat=%1 hullCompartmentsPercent=%2 enginePercent=%3 hullHP=%4 maxHullHP=%5 startOnFire=%6", helm.GetOwner().GetName(), m_fHullCompartmentsHealthPercent, m_fEngineHealthPercent, damage.GetDefaultHitZone().GetHealth(), damage.GetDefaultHitZone().GetMaxHealth(), m_bStartOnFire, level: LogLevel.DEBUG);
	}
}
