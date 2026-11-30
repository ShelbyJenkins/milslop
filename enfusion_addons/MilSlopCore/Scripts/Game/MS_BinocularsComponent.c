[ComponentEditorProps(category: "GameScripted/Mil Slop", description: "Binoculars hidden while stowed in an equipment slot.")]
class MS_BinocularsComponentClass : SCR_BinocularsComponentClass
{
}

class MS_BinocularsComponent : SCR_BinocularsComponent
{
	override bool IsVisibleEquipped()
	{
		return false;
	}
}
