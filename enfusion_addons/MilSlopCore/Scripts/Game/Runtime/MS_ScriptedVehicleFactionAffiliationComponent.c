[ComponentEditorProps(category: "GameScripted/Mil Slop/Vehicles", description: "Uses the manually authored Faction Affiliation for a scripted vehicle, including after its last occupant leaves. AI perception uses the same faction while the vehicle is empty.")]
class MS_ScriptedVehicleFactionAffiliationComponentClass : SCR_VehicleFactionAffiliationComponentClass {}

class MS_ScriptedVehicleFactionAffiliationComponent : SCR_VehicleFactionAffiliationComponent
{
	override event void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		PerceivableComponent perceivable = PerceivableComponent.Cast(owner.FindComponent(PerceivableComponent));
		if (perceivable) perceivable.SetPerceivedFactionOverride(GetDefaultAffiliatedFaction());
	}

	override void ClearAffiliatedFaction()
	{
		SetAffiliatedFaction(GetDefaultAffiliatedFaction());
	}
}
