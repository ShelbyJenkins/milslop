[EntityEditorProps(category: "GameScripted/Mil Slop", description: "Walk bots onto a matching match-owned vehicle while it is stopped. Place this marker on the deck they should reach.", color: "255 155 70 255", style: "box")]
class MS_BotWalkAboardMarkerEntityClass : MS_BotConveneMarkerEntityClass {}
class MS_BotWalkAboardMarkerEntity : MS_BotConveneMarkerEntity
{
	[Attribute("", UIWidgets.ResourceNamePicker, "Walk aboard the vehicle inheriting this prefab that is nearest the marker. The vehicle must keep its deck in the navmesh, as CBM ships with a Deck Navmesh component do.", "et", category: "Walk Aboard")]
	ResourceName m_rVehiclePrefab;
	[Attribute("1", UIWidgets.EditBox, "Above this horizontal vehicle speed the vehicle is under way and bots stop walking aboard, in metres per second.", "0.1 5 0.1", category: "Walk Aboard")]
	float m_fMaximumSpeed;

	bool Validate(out string failureReason)
	{
		failureReason = "";
		if (m_rVehiclePrefab.IsEmpty() || m_fMaximumSpeed < 0.1 || m_fMaximumSpeed > 5)
			failureReason = "invalid_bot_walk_aboard_marker:" + GetName();
		return failureReason.IsEmpty();
	}
}
