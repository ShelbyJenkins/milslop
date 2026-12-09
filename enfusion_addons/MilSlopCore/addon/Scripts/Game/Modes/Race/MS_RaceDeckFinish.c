[EntityEditorProps(category: "GameScripted/Mil Slop/Authoring", description: "Stop-and-exit race finish. Parent this volume to the moving deck. A racer must stop their assigned vehicle on that deck, then stand alive inside this volume.", color: "70 255 100 255")]
class MS_RaceDeckFinishEntityClass : MS_RaceFinishPointEntityClass {}

class MS_RaceDeckFinishEntity : MS_RaceFinishPointEntity
{
	[Attribute("8 4 80", UIWidgets.Coords, "Half-width, half-height and half-length of the finish volume in this entity's local space.")]
	vector m_vHalfExtents;
	[Attribute("1", UIWidgets.EditBox, "Maximum speed relative to the deck in metres per second before the racer may get out.", "0.1 3 0.1")]
	float m_fMaximumStopSpeed;
	[Attribute("1", UIWidgets.EditBox, "Seconds stopped on the deck before getting out can finish.", "0 5 0.1")]
	float m_fSettleSeconds;

	override bool Validate(out string reason)
	{
		reason = "";
		IEntity deck = GetRootParent();
		if (!deck || deck == this || !deck.GetPhysics())
			reason = "race deck finish must be parented to a physical deck";
		return reason.IsEmpty();
	}

	override vector GetFinishPosition() { return GetOrigin(); }
	override bool UsesProximityStandings() { return false; }

	bool Contains(vector position)
	{
		vector local = CoordToLocal(position);
		return Math.AbsFloat(local[0]) <= m_vHalfExtents[0]
			&& Math.AbsFloat(local[1]) <= m_vHalfExtents[1]
			&& Math.AbsFloat(local[2]) <= m_vHalfExtents[2];
	}

	bool WheelsOnDeck(IEntity vehicle)
	{
		return vehicle && Contains(vehicle.GetOrigin()) && MP_VehiclePlatform.HasWheelContact(vehicle, this);
	}

	bool VehicleStopped(IEntity vehicle)
	{
		return vehicle && Contains(vehicle.GetOrigin()) && MP_VehiclePlatform.IsStopped(vehicle, this, m_fMaximumStopSpeed);
	}

	bool OnFootOnDeck(IEntity character)
	{
		return character && Contains(character.GetOrigin()) && MP_VehiclePlatform.IsOnFoot(character, this);
	}
}
