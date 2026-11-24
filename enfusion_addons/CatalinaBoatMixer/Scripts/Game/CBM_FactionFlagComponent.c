[ComponentEditorProps(category: "GameScripted/Catalina Boat Mixer", description: "Flies the flag of the boat's authored Faction Affiliation on a CBM_FlagPole part in the boat's FlagPole slot. Hidden without a faction or a faction flag material.")]
class CBM_FactionFlagComponentClass : ScriptComponentClass {}

class CBM_FactionFlagComponent : ScriptComponent
{
	//! A client builds a placed boat from its prefab, so a faction set on the instance reaches it only from here.
	[RplProp(onRplName: "ApplyFlag")]
	protected string m_sFaction;

	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		if (!SCR_Global.IsEditMode())
			SetEventMask(owner, EntityEvent.INIT);
	}

	override void EOnInit(IEntity owner)
	{
		// The part's own flag material is a Workbench placeholder: hide it until the faction is known.
		ApplyFlag();
		// The world's faction manager may be created after this boat.
		GetGame().GetCallqueue().CallLater(RaiseFlag, 0, false);
	}

	protected void RaiseFlag()
	{
		IEntity owner = GetOwner();
		RplComponent rpl = RplComponent.Cast(owner.FindComponent(RplComponent));
		if (!rpl || !rpl.IsProxy())
		{
			FactionAffiliationComponent affiliation = FactionAffiliationComponent.Cast(owner.FindComponent(FactionAffiliationComponent));
			if (affiliation)
				m_sFaction = affiliation.GetDefaultFactionKey();
			Replication.BumpMe();
		}
		ApplyFlag();
	}

	//! Shows the flag as SCR_FlagComponent.ChangeMaterial does; that component follows military bases, not its vehicle.
	protected void ApplyFlag()
	{
		IEntity flag = SlotEntity(SlotEntity(GetOwner(), "FlagPole"), "Flag");
		if (!flag)
			return;

		ResourceName material;
		FactionManager factions = GetGame().GetFactionManager();
		if (factions)
		{
			SCR_Faction faction = SCR_Faction.Cast(factions.GetFactionByKey(m_sFaction));
			if (faction)
				material = faction.GetFactionFlagMaterial();
		}

		SignalsManagerComponent signals = SignalsManagerComponent.Cast(flag.FindComponent(SignalsManagerComponent));
		if (material.IsEmpty())
		{
			flag.ClearFlags(EntityFlags.VISIBLE);
			if (signals)
				signals.SetSignalValue(signals.AddOrFindSignal("Trigger"), 0);
			return;
		}

		flag.SetFlags(EntityFlags.VISIBLE);
		if (signals)
			signals.SetSignalValue(signals.AddOrFindSignal("Trigger"), 1);

		VObject mesh = flag.GetVObject();
		if (!mesh)
			return;
		string materials[256];
		int count = mesh.GetMaterials(materials);
		string remap;
		for (int index = 0; index < count; index++)
			remap += string.Format("$remap '%1' '%2';", materials[index], material);
		flag.SetObject(mesh, remap);
	}

	protected IEntity SlotEntity(IEntity parent, string slotName)
	{
		if (!parent)
			return null;
		SlotManagerComponent slots = SlotManagerComponent.Cast(parent.FindComponent(SlotManagerComponent));
		if (!slots)
			return null;
		EntitySlotInfo slot = slots.GetSlotByName(slotName);
		if (!slot)
			return null;
		return slot.GetAttachedEntity();
	}

	override void OnDelete(IEntity owner)
	{
		if (GetGame())
			GetGame().GetCallqueue().Remove(RaiseFlag);
		super.OnDelete(owner);
	}
}
