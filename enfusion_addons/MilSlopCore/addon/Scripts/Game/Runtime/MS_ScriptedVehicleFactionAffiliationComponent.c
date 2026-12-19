[ComponentEditorProps(category: "GameScripted/Mil Slop/Vehicles", description: "AI perceives a scripted vehicle as its manually authored Faction Affiliation, whoever is aboard.")]
class MS_ScriptedVehicleFactionAffiliationComponentClass : SCR_VehicleFactionAffiliationComponentClass {}

class MS_ScriptedVehicleFactionAffiliationComponent : SCR_VehicleFactionAffiliationComponent
{
	override protected void MS_SetPerceivedFaction(Faction faction)
	{
		super.MS_SetPerceivedFaction(GetDefaultAffiliatedFaction());
	}
}
